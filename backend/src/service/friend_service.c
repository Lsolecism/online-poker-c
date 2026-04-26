//
// Created by yiyu on 2025/12/15.
//

#include "friend_service.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/thread_pool.h"
#include "../utils/log.h"
#include "../utils/wal.h"
#include "../storage/friend_store.h"
#include "../service/auth_service.h"
#include "../network/http_handler.h"
#include <time.h>
#include <cJSON.h>
#include "user_service.h"

extern ThreadPool *g_storage_thread_pool;

typedef struct {
    uint64_t uid1;
    uint64_t uid2;  // 修正拼写错误：uit2 -> uid2
    FriendInfo friend_info;  // 复制用户数据
} WriteFriendTaskArg;

// 用于添加或更新反向好友关系的任务参数
typedef struct {
    uint64_t uid1;
    uint64_t uid2;
} AddOrUpdateFriendTaskArg;

// 用于删除好友关系的任务参数
typedef struct {
    uint64_t uid1;
    uint64_t uid2;
} RemoveFriendTaskArg;

// 用于添加聊天记录的任务参数
typedef struct {
    uint64_t uid1;
    uint64_t uid2;
    uint64_t timestamp;
    char message[200];  // 消息内容，最大200字节（与PRIVATE_MSG_MESSAGE_SIZE一致）
    size_t msg_len;     // 消息实际长度
} SendMessageTaskArg;

//异步写入任务参数函数供线程池使用（用于更新已有好友）
static void write_friend_task(void *arg) {
    WriteFriendTaskArg *task_arg = (WriteFriendTaskArg *) arg;
    friend_store_update(task_arg->uid1, task_arg->uid2, &task_arg->friend_info);
    free(task_arg);
}

//异步添加好友任务函数（用于发送好友请求）
// 注意：当用户1向用户2发送好友请求时，应该在用户2的好友列表中添加用户1（状态为PENDING）
// 这样用户2才能看到待处理的好友请求
static void add_friend_task(void *arg) {
    WriteFriendTaskArg *task_arg = (WriteFriendTaskArg *) arg;
    // 在接收方（uid2）的好友列表中添加发送方（uid1），状态为PENDING
    // friend_store_add(uid2, uid1) 表示在uid2的好友列表中添加uid1
    friend_store_add(task_arg->uid2, task_arg->uid1);
    free(task_arg);
}

// 异步添加或更新反向好友关系的任务函数
static void add_or_update_reverse_friend_task(void *arg) {
    AddOrUpdateFriendTaskArg *task_arg = (AddOrUpdateFriendTaskArg *) arg;
    friend_store_add_or_update_accepted(task_arg->uid1, task_arg->uid2);
    free(task_arg);
}

// 异步删除好友关系的任务函数
static void remove_friend_task(void *arg) {
    RemoveFriendTaskArg *task_arg = (RemoveFriendTaskArg *) arg;
    friend_store_remove(task_arg->uid1, task_arg->uid2);
    friend_store_remove(task_arg->uid2, task_arg->uid1);
    free(task_arg);
}

// 异步写入聊天消息的任务函数
static void write_chat_message_task(void *arg) {
    SendMessageTaskArg *task_arg = (SendMessageTaskArg *) arg;
    chat_store_write_private_message(task_arg->uid1, task_arg->uid2,
                                     task_arg->timestamp,
                                     task_arg->message,
                                     task_arg->msg_len);
    free(task_arg);
}

//用户1向用户2发送好友请求
// 逻辑：在用户2的好友列表中添加用户1（状态为PENDING），这样用户2才能看到待处理的好友请求
int friend_service_send_request(uint64_t uid1, uint64_t uid2) {
    if (!uid1 || !uid2) {
        LOG_ERROR("无效的参数");
        return -1;
    }

    // 注意：friend_id应该是uid1（发送方），因为这是在uid2的好友列表中添加的记录
    FriendInfo friend_info = {
            .friend_id = uid1,  // 在uid2的列表中，friend_id是uid1
            .status = FRIEND_STATUS_PENDING,
            .remark = 0,
            .created_at = time(NULL),
            .updated_at = time(NULL),
    };
    //先写入wal之中（保证恢复）
    // WAL中记录的是在uid2的好友列表中添加uid1
    char json_data[1024];
    snprintf(json_data,sizeof(json_data), "{\"uid1\":%lu,\"uid2\":%lu,\"friend_id\":%lu,\"status\":%d,\"remark\":\"\",\"created_at\":%lu,\"updated_at\":%lu}",
             uid1, uid2, uid1, FRIEND_STATUS_PENDING, friend_info.created_at, friend_info.updated_at);
    uint64_t seq = wal_write(WAL_OP_ADD_FRIEND, json_data, strlen(json_data));
    if (seq==0) {
        LOG_ERROR("WAL写入失败，操作终止");
        return -1;
    }
    LOG_DEBUG("WAL写入成功，序列号为%llu", seq);
    WriteFriendTaskArg *task_arg = malloc(sizeof(WriteFriendTaskArg));
    if (!task_arg) {
        LOG_ERROR("分配任务参数内存失败");
        return -1;
    }
    // 设置所有必要的字段
    // uid1是发送方，uid2是接收方
    // 在uid2的好友列表中添加uid1
    task_arg->uid1 = uid1;  // 发送方
    task_arg->uid2 = uid2;  // 接收方
    task_arg->friend_info = friend_info;
    // 发送好友请求使用 add_friend_task（在接收方的好友列表中添加发送方）
    if (thread_pool_submit(g_storage_thread_pool, add_friend_task, task_arg) != 0) {
        LOG_WARN("提交异步任务失败，但是数据已经写入WAL，请检查线程池状态");
        free(task_arg);
    }
    return 0;
}

//用户1接受用户2的好友请求
int friend_service_accept_request(uint64_t uid1, uint64_t uid2) {
    if (!uid1 || !uid2) {
        LOG_ERROR("无效的参数");
        return -1;
    }
    
    // 获取用户1的好友列表，查找用户2
    FriendList *friend_list = NULL;
    if (friend_store_get_list(uid1, &friend_list) != 0) {
        LOG_ERROR("获取好友列表失败: uid=%lu", uid1);
        return -1;
    }
    
    // 查找用户2在好友列表中的信息
    FriendInfo friend_info = {0};
    bool found = false;
    for (uint32_t i = 0; i < friend_list->friend_count; i++) {
        if (friend_list->friends[i].friend_id == uid2) {
            friend_info = friend_list->friends[i];
            found = true;
            break;
        }
    }
    
    friend_store_list_free(friend_list);
    
    if (!found) {
        LOG_ERROR("好友请求不存在: uid1=%lu, uid2=%lu", uid1, uid2);
        return -1;
    }
    
    // 更新用户1的好友列表中用户2的状态为ACCEPTED
    friend_info.status = FRIEND_STATUS_ACCEPTED;
    friend_info.updated_at = time(NULL);
    
    char json_data[1024];
    snprintf(json_data, sizeof(json_data), "{\"uid1\":%lu,\"uid2\":%lu,\"friend_id\":%lu,\"status\":%d,\"remark\":\"\",\"created_at\":%lu,\"updated_at\":%lu}",
             uid1, uid2, uid2, FRIEND_STATUS_ACCEPTED, friend_info.created_at, friend_info.updated_at);
    uint64_t seq = wal_write(WAL_OP_UPDATE_FRIEND, json_data, strlen(json_data));

    if (seq == 0) {
        LOG_ERROR("WAL写入失败，操作终止");
        return -1;
    }
    LOG_DEBUG("WAL写入成功，序列号为%llu", seq);
    
    WriteFriendTaskArg *task_arg = malloc(sizeof(WriteFriendTaskArg));
    if (!task_arg) {
        LOG_ERROR("分配任务参数内存失败");
        return -1;
    }
    task_arg->uid1 = uid1;
    task_arg->uid2 = uid2;  // 修正拼写错误：uit2 -> uid2
    task_arg->friend_info = friend_info;
    if (thread_pool_submit(g_storage_thread_pool, write_friend_task, task_arg) != 0) {
        LOG_WARN("提交异步任务失败，但是数据已经写入WAL，请检查线程池状态");
        free(task_arg);
    }
    
    // 双向好友关系：在用户2的好友列表中添加或更新用户1为ACCEPTED状态
    char reverse_json_data[1024];
    snprintf(reverse_json_data, sizeof(reverse_json_data), "{\"uid1\":%lu,\"uid2\":%lu,\"friend_id\":%lu,\"status\":%d,\"remark\":\"\",\"created_at\":%lu,\"updated_at\":%lu}",
             uid1, uid2, uid1, FRIEND_STATUS_ACCEPTED, friend_info.created_at, friend_info.updated_at);
    uint64_t reverse_seq = wal_write(WAL_OP_ADD_FRIEND, reverse_json_data, strlen(reverse_json_data));
    
    if (reverse_seq == 0) {
        LOG_ERROR("反向好友关系WAL写入失败，操作终止");
        return -1;
    }
    LOG_DEBUG("反向好友关系WAL写入成功，序列号为%llu", reverse_seq);
    
    AddOrUpdateFriendTaskArg *reverse_task_arg = malloc(sizeof(AddOrUpdateFriendTaskArg));
    if (!reverse_task_arg) {
        LOG_ERROR("分配反向任务参数内存失败");
        return -1;
    }
    reverse_task_arg->uid1 = uid1;  // 要添加的好友ID（用户1）
    reverse_task_arg->uid2 = uid2;  // 目标用户（用户2）
    if (thread_pool_submit(g_storage_thread_pool, add_or_update_reverse_friend_task, reverse_task_arg) != 0) {
        LOG_WARN("提交反向异步任务失败，但是数据已经写入WAL，请检查线程池状态");
        free(reverse_task_arg);
    }
    
    return 0;
}

//用户1拒绝用户2的好友请求
int friend_service_reject_request(uint64_t uid1, uint64_t uid2) {
    if (!uid1 || !uid2) {
        LOG_ERROR("无效的参数");
        return -1;
    }
    
    // 写入WAL
    char json_data[1024];
    snprintf(json_data, sizeof(json_data), "{\"uid1\":%lu,\"uid2\":%lu,\"friend_id\":%lu}", uid1, uid2, uid2);
    uint64_t seq = wal_write(WAL_OP_REMOVE_FRIEND, json_data, strlen(json_data));
    
    if (seq == 0) {
        LOG_ERROR("WAL写入失败，操作终止");
        return -1;
    }
    LOG_DEBUG("WAL写入成功，序列号为%llu", seq);
    
    // 提交异步任务删除好友关系
    RemoveFriendTaskArg *task_arg = malloc(sizeof(RemoveFriendTaskArg));
    if (!task_arg) {
        LOG_ERROR("分配任务参数内存失败");
        return -1;
    }
    task_arg->uid1 = uid1;
    task_arg->uid2 = uid2;
    
    if (thread_pool_submit(g_storage_thread_pool, remove_friend_task, task_arg) != 0) {
        LOG_WARN("提交异步任务失败，但是数据已经写入WAL，请检查线程池状态");
        free(task_arg);
    }
    
    return 0;
}

int friend_service_search_user(uint64_t uid,User *user) {
    return user_service_get(uid, user);
}

//用户1删除用户2为好友（双向删除）
int friend_service_remove_friend(uint64_t uid1, uint64_t uid2) {
    if (!uid1 || !uid2) {
        LOG_ERROR("无效的参数");
        return -1;
    }
    
    // 写入WAL：删除用户1的好友列表中的用户2
    char json_data[1024];
    snprintf(json_data, sizeof(json_data), "{\"uid1\":%lu,\"uid2\":%lu,\"friend_id\":%lu}", uid1, uid2, uid2);
    uint64_t seq = wal_write(WAL_OP_REMOVE_FRIEND, json_data, strlen(json_data));
    
    if (seq == 0) {
        LOG_ERROR("WAL写入失败，操作终止");
        return -1;
    }
    LOG_DEBUG("WAL写入成功，序列号为%llu", seq);
    
    // 写入WAL：删除用户2的好友列表中的用户1
    char reverse_json_data[1024];
    snprintf(reverse_json_data, sizeof(reverse_json_data), "{\"uid1\":%lu,\"uid2\":%lu,\"friend_id\":%lu}", uid2, uid1, uid1);
    uint64_t reverse_seq = wal_write(WAL_OP_REMOVE_FRIEND, reverse_json_data, strlen(reverse_json_data));
    
    if (reverse_seq == 0) {
        LOG_ERROR("反向删除WAL写入失败，操作终止");
        return -1;
    }
    LOG_DEBUG("反向删除WAL写入成功，序列号为%llu", reverse_seq);
    
    // 提交异步任务执行双向删除
    RemoveFriendTaskArg *task_arg = malloc(sizeof(RemoveFriendTaskArg));
    if (!task_arg) {
        LOG_ERROR("分配任务参数内存失败");
        return -1;
    }
    task_arg->uid1 = uid1;
    task_arg->uid2 = uid2;
    
    if (thread_pool_submit(g_storage_thread_pool, remove_friend_task, task_arg) != 0) {
        LOG_WARN("提交异步任务失败，但是数据已经写入WAL，请检查线程池状态");
        free(task_arg);
    }
    
    return 0;
}

//获取用户好友列表
int friend_service_get_list(uint64_t uid, FriendList **list) {
    if (!uid || !list) {
        LOG_ERROR("无效的参数");
        return -1;
    }
    
    return friend_store_get_list(uid, list);
}

// 将 FriendList 转换为 JSON 字符串
// 为每个好友查询并添加用户名称
char* friend_list_to_json(FriendList *list) {
    if (!list) {
        return NULL;
    }
    
    cJSON *json = cJSON_CreateObject();
    if (!json) {
        return NULL;
    }
    
    // 添加用户ID
    cJSON_AddNumberToObject(json, "user_id", (double)list->user_id);
    
    // 添加好友数量
    cJSON_AddNumberToObject(json, "friend_count", list->friend_count);
    
    // 创建好友数组
    cJSON *friends_array = cJSON_CreateArray();
    if (!friends_array) {
        cJSON_Delete(json);
        return NULL;
    }
    
    // 添加每个好友信息
    for (uint32_t i = 0; i < list->friend_count; i++) {
        cJSON *friend_obj = cJSON_CreateObject();
        if (!friend_obj) {
            cJSON_Delete(friends_array);
            cJSON_Delete(json);
            return NULL;
        }
        
        cJSON_AddNumberToObject(friend_obj, "friend_id", (double)list->friends[i].friend_id);
        cJSON_AddNumberToObject(friend_obj, "status", list->friends[i].status);
        // 确保备注字符串正确终止，避免乱码
        // 如果备注为空或未初始化，使用空字符串
        if (list->friends[i].remark[0] != '\0') {
            // 确保字符串正确终止（防御性编程）
            char safe_remark[64];
            strncpy(safe_remark, list->friends[i].remark, sizeof(safe_remark) - 1);
            safe_remark[sizeof(safe_remark) - 1] = '\0';
            cJSON_AddStringToObject(friend_obj, "remark", safe_remark);
        } else {
            cJSON_AddStringToObject(friend_obj, "remark", "");
        }
        cJSON_AddNumberToObject(friend_obj, "created_at", (double)list->friends[i].created_at);
        cJSON_AddNumberToObject(friend_obj, "updated_at", (double)list->friends[i].updated_at);
        
        // 查询好友的用户信息，获取用户名称
        User friend_user = {0};
        const char *friend_name = NULL;
        if (user_service_get(list->friends[i].friend_id, &friend_user) == 0) {
            // 如果用户存在且未被删除，使用用户名称
            if (!friend_user.is_deleted && friend_user.name[0] != '\0') {
                friend_name = friend_user.name;
            }
        }
        
        // 添加用户名称（如果有备注则优先显示备注，否则显示用户名称，最后才显示"用户ID"）
        if (friend_name && friend_name[0] != '\0') {
            cJSON_AddStringToObject(friend_obj, "name", friend_name);
        } else {
            // 如果无法获取用户名称，使用默认值
            char default_name[64];
            snprintf(default_name, sizeof(default_name), "用户%lu", list->friends[i].friend_id);
            cJSON_AddStringToObject(friend_obj, "name", default_name);
        }
        
        cJSON_AddItemToArray(friends_array, friend_obj);
    }
    
    cJSON_AddItemToObject(json, "friends", friends_array);
    
    // 转换为字符串
    char *json_string = cJSON_Print(json);
    cJSON_Delete(json);
    
    return json_string;
}

//更新好友备注
int friend_service_update_remark(uint64_t uid, uint64_t friend_id, const char *remark) {
    if (!uid || !friend_id) {
        LOG_ERROR("无效的参数");
        return -1;
    }
    LOG_WARN("这个的备注是这个样子%s", remark);
    // 验证备注长度
    if (remark && strlen(remark) >= 64) {
        LOG_ERROR("备注过长");
        return -1;
    }
    
    // 获取好友列表，查找好友信息
    FriendList *friend_list = NULL;
    if (friend_store_get_list(uid, &friend_list) != 0) {
        LOG_ERROR("获取好友列表失败: uid=%lu", uid);
        return -1;
    }
    
    // 查找好友信息
    FriendInfo friend_info = {0};
    bool found = false;
    for (uint32_t i = 0; i < friend_list->friend_count; i++) {
        if (friend_list->friends[i].friend_id == friend_id) {
            friend_info = friend_list->friends[i];
            found = true;
            break;
        }
    }
    
    friend_store_list_free(friend_list);
    
    if (!found) {
        LOG_ERROR("好友不存在: uid=%lu, friend_id=%lu", uid, friend_id);
        return -1;
    }
    
    // 更新备注
    if (remark) {
        strncpy(friend_info.remark, remark, 63);
        friend_info.remark[63] = '\0';
    } else {
        friend_info.remark[0] = '\0';
    }
    friend_info.updated_at = time(NULL);
    
    // 写入WAL
    char json_data[1024];
    snprintf(json_data, sizeof(json_data), "{\"uid1\":%lu,\"uid2\":%lu,\"friend_id\":%lu,\"status\":%d,\"remark\":\"%s\",\"created_at\":%lu,\"updated_at\":%lu}",
             uid, friend_id, friend_id, friend_info.status, friend_info.remark, friend_info.created_at, friend_info.updated_at);
    uint64_t seq = wal_write(WAL_OP_UPDATE_FRIEND, json_data, strlen(json_data));
    
    if (seq == 0) {
        LOG_ERROR("WAL写入失败，操作终止");
        return -1;
    }
    LOG_DEBUG("WAL写入成功，序列号为%llu", seq);
    
    // 提交异步任务更新好友备注
    WriteFriendTaskArg *task_arg = malloc(sizeof(WriteFriendTaskArg));
    if (!task_arg) {
        LOG_ERROR("分配任务参数内存失败");
        return -1;
    }
    task_arg->uid1 = uid;
    task_arg->friend_info = friend_info;
    task_arg->uid2 = friend_id;
    
    if (thread_pool_submit(g_storage_thread_pool, write_friend_task, task_arg) != 0) {
        LOG_WARN("提交异步任务失败，但是数据已经写入WAL，请检查线程池状态");
        free(task_arg);
    }
    
    return 0;
}

//发送好友消息
int friend_service_send_message(uint64_t uid1, uint64_t uid2, const char *message) {
    if (!uid1 || !uid2 || !message) {
        LOG_ERROR("无效的参数");
        return -1;
    }
    
    size_t msg_len = strlen(message);
    if (msg_len == 0) {
        LOG_ERROR("消息内容为空");
        return -1;
    }
    
    // 获取当前时间戳
    uint64_t timestamp = time(NULL);
    
    // 写入WAL
    char json_data[1024];
    snprintf(json_data, sizeof(json_data), "{\"from_uid\":%lu,\"to_uid\":%lu,\"timestamp\":%lu,\"message\":\"%s\"}",
             uid1, uid2, timestamp, message);
    uint64_t seq = wal_write(WAL_OP_SEND_CHAT_PRIVATE, json_data, strlen(json_data));
    
    if (seq == 0) {
        LOG_ERROR("WAL写入失败，操作终止");
        return -1;
    }
    LOG_DEBUG("WAL写入成功，序列号为%llu", seq);
    
    // 分配任务参数并复制消息内容
    SendMessageTaskArg *task_arg = malloc(sizeof(SendMessageTaskArg));
    if (!task_arg) {
        LOG_ERROR("分配任务参数内存失败");
        return -1;
    }
    
    task_arg->uid1 = uid1;
    task_arg->uid2 = uid2;
    task_arg->timestamp = timestamp;
    task_arg->msg_len = msg_len;
    // 复制消息内容，确保不超过200字节
    if (msg_len >= sizeof(task_arg->message)) {
        memcpy(task_arg->message, message, sizeof(task_arg->message) - 1);
        task_arg->message[sizeof(task_arg->message) - 1] = '\0';
        task_arg->msg_len = sizeof(task_arg->message) - 1;
    } else {
        memcpy(task_arg->message, message, msg_len);
        task_arg->message[msg_len] = '\0';
    }
    
    if (thread_pool_submit(g_storage_thread_pool, write_chat_message_task, task_arg) != 0) {
        LOG_WARN("提交异步任务失败，但是数据已经写入WAL，请检查线程池状态");
        free(task_arg);
    }
    
    return 0;
}

// 获取消息历史
int friend_service_get_message_history(uint64_t uid1, uint64_t uid2,
                                      PrivateChatMessageList **list,
                                      uint64_t *start_index) {
    if (!uid1 || !uid2 || !list || !start_index) {
        LOG_ERROR("无效的参数: uid1=%lu, uid2=%lu, list=%p, start_index=%p", 
                  uid1, uid2, (void*)list, (void*)start_index);
        return -1;
    }
    
    // 固定20条消息
    const int limit = 20;
    // 如果 start_index 指向的值为 0，表示获取最新消息
    if (*start_index == 0) {
        LOG_INFO("获取最新最近的20条消息");
        return chat_store_get_private_history_recent(uid1, uid2, limit, list, start_index);
    }

    // 否则获取指定索引的消息
    return chat_store_get_private_history_by_index(uid1, uid2, *start_index, limit, list);
}


void handle_friend_get_list(HttpRequest *req, HttpResponse *res) {
    //获取用户好友列表
    LOG_INFO("handle_friend_get_list: 开始处理获取好友列表请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        // 未认证
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取好友列表
    FriendList *list = NULL;
    int ret = friend_service_get_list(uid, &list);
    if (ret != 0) {
        // 获取好友列表失败
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"获取好友列表失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 转换为 JSON
    char *json_body = friend_list_to_json(list);
    if (!json_body) {
        friend_store_list_free(list);
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"生成好友列表JSON失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 设置响应
    res->status_code = 200;
    res->status_message = "OK";
    res->body = json_body;
    res->content_length = (int)strlen(json_body);
    add_response_header(res, "Content-Type", "application/json");
    
    // TODO 存疑释放好友列表内存
    friend_store_list_free(list);
    
    LOG_INFO("handle_friend_get_list: 获取好友列表成功, uid=%lu", uid);
}

void handle_friend_send_request(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_friend_send_request: 开始处理发送好友请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        // 未认证
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_friend_send_request: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 uid2 字段
    cJSON *uid2_json = cJSON_GetObjectItemCaseSensitive(json, "uid2");
    if (!uid2_json || !cJSON_IsNumber(uid2_json)) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 uid2 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    uint64_t uid2 = (uint64_t)uid2_json->valuedouble;
    
    // 检查 uid2 是否有效
    if (uid2 == 0) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"uid2 不能为0\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查不能向自己发送好友请求
    if (uid == uid2) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"不能向自己发送好友请求\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 释放 JSON 对象
    cJSON_Delete(json);
    
    // 发送好友请求
    int result = friend_service_send_request(uid, uid2);
    if (result != 0) {
        // 发送失败
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"发送好友请求失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 成功
    res->status_code = 200;
    res->status_message = "OK";
    char *success_body = "{\"code\":200,\"message\":\"好友请求发送成功\"}";
    res->body = strdup(success_body);
    res->content_length = (int)strlen(success_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_friend_send_request: 发送好友请求成功, uid=%lu, uid2=%lu", uid, uid2);
}

void handle_friend_accept_request(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_friend_accept_request: 开始处理接受好友请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        // 未认证
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_friend_accept_request: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 uid2 字段
    cJSON *uid2_json = cJSON_GetObjectItemCaseSensitive(json, "uid2");
    if (!uid2_json || !cJSON_IsNumber(uid2_json)) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 uid2 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    uint64_t uid2 = (uint64_t)uid2_json->valuedouble;
    
    // 检查 uid2 是否有效
    if (uid2 == 0 || uid == uid2) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"uid2 无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 释放 JSON 对象
    cJSON_Delete(json);
    
    // 接受好友请求
    int result = friend_service_accept_request(uid, uid2);
    if (result != 0) {
        // 接受失败
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"接受好友请求失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 成功
    res->status_code = 200;
    res->status_message = "OK";
    char *success_body = "{\"code\":200,\"message\":\"好友请求接受成功\"}";
    res->body = strdup(success_body);
    res->content_length = (int)strlen(success_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_friend_accept_request: 接受好友请求成功, uid=%lu, uid2=%lu", uid, uid2);
}

void handle_friend_reject_request(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_friend_reject_request: 开始处理拒绝好友请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        // 未认证
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_friend_reject_request: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 uid2 字段
    cJSON *uid2_json = cJSON_GetObjectItemCaseSensitive(json, "uid2");
    if (!uid2_json || !cJSON_IsNumber(uid2_json)) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 uid2 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    uint64_t uid2 = (uint64_t)uid2_json->valuedouble;
    
    // 检查 uid2 是否有效
    if (uid2 == 0 || uid == uid2) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"uid2 无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 释放 JSON 对象
    cJSON_Delete(json);
    
    // 拒绝好友请求
    int result = friend_service_reject_request(uid, uid2);
    if (result != 0) {
        // 拒绝失败
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"拒绝好友请求失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 成功
    res->status_code = 200;
    res->status_message = "OK";
    char *success_body = "{\"code\":200,\"message\":\"好友请求拒绝成功\"}";
    res->body = strdup(success_body);
    res->content_length = (int)strlen(success_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_friend_reject_request: 拒绝好友请求成功, uid=%lu, uid2=%lu", uid, uid2);
}

void handle_friend_remove(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_friend_remove: 开始处理删除好友");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        // 未认证
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_friend_remove: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 uid2 字段
    cJSON *uid2_json = cJSON_GetObjectItemCaseSensitive(json, "uid2");
    if (!uid2_json || !cJSON_IsNumber(uid2_json)) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 uid2 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    uint64_t uid2 = (uint64_t)uid2_json->valuedouble;
    
    // 检查 uid2 是否有效
    if (uid2 == 0 || uid == uid2) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"uid2 无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 释放 JSON 对象
    cJSON_Delete(json);
    
    // 删除好友
    int result = friend_service_remove_friend(uid, uid2);
    if (result != 0) {
        // 删除失败
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"删除好友失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 成功
    res->status_code = 200;
    res->status_message = "OK";
    char *success_body = "{\"code\":200,\"message\":\"删除好友成功\"}";
    res->body = strdup(success_body);
    res->content_length = (int)strlen(success_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_friend_remove: 删除好友成功, uid=%lu, uid2=%lu", uid, uid2);
}

// 将用户基本信息转换为 JSON（只包含 id, 年龄, 金币, 用户名, 性别）
static cJSON* user_basic_info_to_json(User *user) {
    cJSON *json = cJSON_CreateObject();
    if (!json) {
        return NULL;
    }
    
    // 添加用户ID
    cJSON_AddNumberToObject(json, "uid", (double)user->uid);
    
    // 添加用户名
    if (user->name[0] != '\0') {
        cJSON_AddStringToObject(json, "name", user->name);
    } else {
        cJSON_AddStringToObject(json, "name", "");
    }
    
    // 添加年龄
    cJSON_AddNumberToObject(json, "age", user->age);
    
    // 添加性别：0-未知，1-男，2-女
    cJSON_AddNumberToObject(json, "sex", user->sex);
    
    // 添加金币（使用字符串表示，避免精度丢失）
    char money_str[32];
    snprintf(money_str, sizeof(money_str), "%lld", (long long)user->money);
    cJSON_AddStringToObject(json, "money", money_str);
    
    return json;
}

void handle_friend_search(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_friend_search: 开始处理搜索用户请求");
    
    // 从请求中获取用户ID（认证）
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        // 未认证
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_friend_search: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取要搜索的 uid 字段
    cJSON *search_uid_json = cJSON_GetObjectItemCaseSensitive(json, "uid");
    if (!search_uid_json || !cJSON_IsNumber(search_uid_json)) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 uid 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    uint64_t search_uid = (uint64_t)search_uid_json->valuedouble;
    
    // 检查 search_uid 是否有效
    if (search_uid == 0) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"uid 不能为0\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 释放 JSON 对象
    cJSON_Delete(json);
    
    // 搜索用户
    User user = {0};
    int result = friend_service_search_user(search_uid, &user);
    if (result != 0) {
        // 搜索失败（用户不存在或其他错误）
        res->status_code = 404;
        res->status_message = "Not Found";
        char *error_body = "{\"code\":404,\"message\":\"用户不存在\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查用户是否被删除
    if (user.is_deleted) {
        res->status_code = 404;
        res->status_message = "Not Found";
        char *error_body = "{\"code\":404,\"message\":\"用户不存在\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 转换为基本信息 JSON
    cJSON *user_json = user_basic_info_to_json(&user);
    if (!user_json) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"生成用户信息失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 将 JSON 对象转换为字符串
    char *json_body = cJSON_Print(user_json);
    if (!json_body) {
        cJSON_Delete(user_json);
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"序列化用户信息失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 设置响应
    res->status_code = 200;
    res->status_message = "OK";
    res->body = json_body;
    res->content_length = (int)strlen(json_body);
    add_response_header(res, "Content-Type", "application/json");
    
    // 释放 JSON 对象（但保留字符串，因为 res->body 需要它）
    cJSON_Delete(user_json);
    
    LOG_INFO("handle_friend_search: 搜索用户成功, uid=%lu, search_uid=%lu", uid, search_uid);
}

void handle_friend_update_remark(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_friend_update_remark: 开始处理更新好友备注");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        // 未认证
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_friend_update_remark: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 friend_id 字段
    cJSON *friend_id_json = cJSON_GetObjectItemCaseSensitive(json, "friend_id");
    if (!friend_id_json || !cJSON_IsNumber(friend_id_json)) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 friend_id 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    uint64_t friend_id = (uint64_t)friend_id_json->valuedouble;
    
    // 检查 friend_id 是否有效
    if (friend_id == 0 || uid == friend_id) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"friend_id 无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 remark 字段（可选，可以为空字符串）
    cJSON *remark_json = cJSON_GetObjectItemCaseSensitive(json, "remark");
    char *remark_copy = NULL;  // 用于保存复制的备注字符串
    const char *remark = NULL;
    
    if (remark_json && cJSON_IsString(remark_json)) {
        remark = remark_json->valuestring;
        // 在删除JSON之前复制字符串，因为cJSON_Delete会释放所有内存
        if (remark && strlen(remark) > 0) {
            remark_copy = strdup(remark);
            if (!remark_copy) {
                cJSON_Delete(json);
                res->status_code = 500;
                res->status_message = "Internal Server Error";
                char *error_body = "{\"code\":500,\"message\":\"内存分配失败\"}";
                res->body = strdup(error_body);
                res->content_length = (int)strlen(error_body);
                add_response_header(res, "Content-Type", "application/json");
                return;
            }
            remark = remark_copy;  // 使用复制的字符串
        } else {
            remark = "";  // 空字符串
        }
    } else if (remark_json) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"remark 字段格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    } else {
        // 如果没有提供 remark，使用空字符串
        remark = "";
    }
    
    // 释放 JSON 对象（注意：remark_copy 已经保存了字符串的副本）
    cJSON_Delete(json);
    
    LOG_DEBUG("handle_friend_update_remark: 准备更新备注, uid=%lu, friend_id=%lu, remark=%s", uid, friend_id, remark ? remark : "(NULL)");
    
    // 更新好友备注
    int result = friend_service_update_remark(uid, friend_id, remark);
    
    // 释放复制的字符串
    if (remark_copy) {
        free(remark_copy);
    }
    if (result != 0) {
        // 更新失败
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"更新好友备注失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 成功
    res->status_code = 200;
    res->status_message = "OK";
    char *success_body = "{\"code\":200,\"message\":\"更新好友备注成功\"}";
    res->body = strdup(success_body);
    res->content_length = (int)strlen(success_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_friend_update_remark: 更新好友备注成功, uid=%lu, friend_id=%lu", uid, friend_id);
}

void handle_friend_send_message(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_friend_send_message: 开始处理发送消息");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        // 未认证
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_friend_send_message: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 uid2 字段
    cJSON *uid2_json = cJSON_GetObjectItemCaseSensitive(json, "uid2");
    if (!uid2_json || !cJSON_IsNumber(uid2_json)) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 uid2 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    uint64_t uid2 = (uint64_t)uid2_json->valuedouble;
    
    // 检查 uid2 是否有效
    if (uid2 == 0 || uid == uid2) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"uid2 无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 message 字段
    cJSON *message_json = cJSON_GetObjectItemCaseSensitive(json, "message");
    if (!message_json || !cJSON_IsString(message_json) || !message_json->valuestring) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 message 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 在删除JSON之前复制字符串，因为cJSON_Delete会释放所有内存
    const char *message_ptr = message_json->valuestring;
    char *message = strdup(message_ptr);
    if (!message) {
        cJSON_Delete(json);
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"内存分配失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 释放 JSON 对象（注意：message 已经保存了字符串的副本）
    cJSON_Delete(json);
    
    LOG_DEBUG("handle_friend_send_message: 准备发送消息, uid=%lu, uid2=%lu, message=%s", uid, uid2, message);
    
    // 发送消息
    int result = friend_service_send_message(uid, uid2, message);
    
    // 释放复制的字符串
    free(message);
    if (result != 0) {
        // 发送失败
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"发送消息失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 成功
    res->status_code = 200;
    res->status_message = "OK";
    char *success_body = "{\"code\":200,\"message\":\"消息发送成功\"}";
    res->body = strdup(success_body);
    res->content_length = (int)strlen(success_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_friend_send_message: 发送消息成功, uid=%lu, uid2=%lu", uid, uid2);
}

void handle_friend_get_message_history(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_friend_get_message_history: 开始处理获取消息历史");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        // 未认证
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_friend_get_message_history: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 uid2 字段
    cJSON *uid2_json = cJSON_GetObjectItemCaseSensitive(json, "uid2");
    if (!uid2_json || !cJSON_IsNumber(uid2_json)) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 uid2 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    uint64_t uid2 = (uint64_t)uid2_json->valuedouble;
    
    // 检查 uid2 是否有效
    if (uid2 == 0 || uid == uid2) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"uid2 无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 start_index 字段（可选）
    uint64_t start_index = 0;
    cJSON *start_index_json = cJSON_GetObjectItemCaseSensitive(json, "start_index");
    if (start_index_json && cJSON_IsNumber(start_index_json)) {
        start_index = (uint64_t)start_index_json->valuedouble;
    }
    
    // 释放 JSON 对象
    cJSON_Delete(json);
    
    // 获取消息历史
    PrivateChatMessageList *message_list = NULL;
    // 如果 start_index 为 0，表示获取最新消息；否则获取指定索引的消息
    // 注意：即使 start_index 为 0，也需要传入有效指针，因为函数需要返回实际的 start_index
    uint64_t actual_start_index = start_index;
    uint64_t *start_index_ptr = (start_index == 0) ? &actual_start_index : &start_index;
    int result = friend_service_get_message_history(uid, uid2, &message_list, start_index_ptr);
    
    if (result != 0) {
        // 获取失败
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"获取消息历史失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 将消息列表转换为 JSON
    cJSON *response_json = cJSON_CreateObject();
    if (!response_json) {
        if (message_list) {
            chat_store_free_message_list(message_list);
        }
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"生成响应JSON失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    cJSON_AddNumberToObject(response_json, "code", 200);
    cJSON_AddStringToObject(response_json, "message", "获取消息历史成功");
    cJSON_AddNumberToObject(response_json, "count", message_list ? (int)message_list->message_count : 0);
    // 添加 start_index 字段，用于分页加载更早的消息
    cJSON_AddNumberToObject(response_json, "start_index", (double)*start_index_ptr);
    
    // 创建消息数组
    cJSON *messages_array = cJSON_CreateArray();
    if (!messages_array) {
        cJSON_Delete(response_json);
        if (message_list) {
            chat_store_free_message_list(message_list);
        }
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"创建消息数组失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 添加每条消息
    if (message_list && message_list->messages) {
        for (uint32_t i = 0; i < message_list->message_count; i++) {
            cJSON *msg_obj = cJSON_CreateObject();
            if (!msg_obj) {
                cJSON_Delete(messages_array);
                cJSON_Delete(response_json);
                if (message_list) {
                    chat_store_free_message_list(message_list);
                }
                res->status_code = 500;
                res->status_message = "Internal Server Error";
                char *error_body = "{\"code\":500,\"message\":\"创建消息对象失败\"}";
                res->body = strdup(error_body);
                res->content_length = (int)strlen(error_body);
                add_response_header(res, "Content-Type", "application/json");
                return;
            }
            
            cJSON_AddStringToObject(msg_obj, "message", message_list->messages[i].message);
            cJSON_AddNumberToObject(msg_obj, "timestamp", (double)message_list->messages[i].timestamp);
            cJSON_AddNumberToObject(msg_obj, "from_uid", (double)message_list->messages[i].from_uid);
            cJSON_AddNumberToObject(msg_obj, "to_uid", (double)message_list->messages[i].to_uid);
            
            cJSON_AddItemToArray(messages_array, msg_obj);
        }
    }
    
    cJSON_AddItemToObject(response_json, "messages", messages_array);
    
    // 将 JSON 对象转换为字符串
    char *json_body = cJSON_Print(response_json);
    if (!json_body) {
        cJSON_Delete(response_json);
        if (message_list) {
            chat_store_free_message_list(message_list);
        }
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"序列化响应失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 设置响应
    res->status_code = 200;
    res->status_message = "OK";
    res->body = json_body;
    res->content_length = (int)strlen(json_body);
    add_response_header(res, "Content-Type", "application/json");
    
    // 释放 JSON 对象和消息列表（但保留字符串，因为 res->body 需要它）
    cJSON_Delete(response_json);
    if (message_list) {
        uint32_t count = message_list->message_count;
        chat_store_free_message_list(message_list);
        LOG_INFO("handle_friend_get_message_history: 获取消息历史成功, uid=%lu, uid2=%lu, count=%u", uid, uid2, count);
    } else {
        LOG_INFO("handle_friend_get_message_history: 获取消息历史成功, uid=%lu, uid2=%lu, count=0", uid, uid2);
    }
}
