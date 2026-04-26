//
// Created by yiyu on 2025/12/15.
//

#include "user_service.h"

#include <cJSON.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <openssl/evp.h>

#include "auth_service.h"
#include "../core/thread_pool.h"
#include "../utils/log.h"
#include "../utils/wal.h"
#include "../utils/encrypt.h"
#include "../storage/user_store.h"

// 全局线程池（在main中初始化，通过extern声明）
extern ThreadPool *g_storage_thread_pool;

// 异步写入任务参数
typedef struct {
    User user;  // 复制用户数据
} WriteUserTaskArg;


// 将 User 结构体转换为 JSON 对象（排除敏感信息）
cJSON* user_to_json(User *user) {
    if (!user) {
        return NULL;
    }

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

    // 添加邮箱
    if (user->email[0] != '\0') {
        cJSON_AddStringToObject(json, "email", user->email);
    } else {
        cJSON_AddStringToObject(json, "email", "");
    }

    // 添加年龄
    cJSON_AddNumberToObject(json, "age", user->age);

    // 添加手机号
    if (user->phone[0] != '\0') {
        cJSON_AddStringToObject(json, "phone", user->phone);
    } else {
        cJSON_AddStringToObject(json, "phone", "");
    }

    // 添加性别：0-未知，1-男，2-女
    cJSON_AddNumberToObject(json, "sex", user->sex);

    // 添加金币（使用字符串表示，避免精度丢失）
    char money_str[32];
    snprintf(money_str, sizeof(money_str), "%lld", (long long)user->money);
    cJSON_AddStringToObject(json, "money", money_str);

    // 添加创建时间（Unix时间戳）
    cJSON_AddNumberToObject(json, "created_at", (double)user->created_at);

    // 添加是否删除标志
    cJSON_AddBoolToObject(json, "is_deleted", user->is_deleted);

    // 添加是否在线标志
    cJSON_AddBoolToObject(json, "is_online", user->is_online);

    // 注意：不包含以下字段
    // - passwd_hash (密码哈希，敏感信息)
    // - updated_at (更新时间)
    // - last_login_at (最后登录时间)

    return json;
}

// 异步写入任务函数（由线程池调用）
static void write_user_task(void *arg) {
    WriteUserTaskArg *task_arg = (WriteUserTaskArg*)arg;
    LOG_DEBUG("write_user_task: 开始写入用户数据, uid=%lu, phone=%s", 
              task_arg->user.uid, task_arg->user.phone);
    user_store_write(&task_arg->user);
    LOG_DEBUG("write_user_task: 用户数据写入完成, uid=%lu", task_arg->user.uid);
    free(task_arg);
}

int user_service_create(const char *name,const char *password,const char *email) {
    if (!name || !password || !email) {
        LOG_ERROR("function:user_service_create  reason:无效的新建用户数据");
        return -1;
    }
    
    // 检查邮箱是否已经注册
    uint64_t existing_uid = 0;
    if (user_store_get_by_email(email, &existing_uid) == 0) {
        // 邮箱已注册，检查用户是否有效
        User existing_user = {0};
        if (user_store_get(existing_uid, &existing_user) == 0 && !existing_user.is_deleted) {
            LOG_WARN("function:user_service_create reason:邮箱已注册, email=%s, uid=%lu", email, existing_uid);
            return -2;  // 邮箱已注册
        }
    }
    
    char password_hash[65];  // SHA256哈希需要64字节十六进制字符串 + '\0'
    if (encrypt_password(password, password_hash) != 0) {
        LOG_ERROR("function:user_service_create  reason:密码加密失败");
        return -1;
    }
    uint64_t newUid = user_store_get_next_uid();
    uint64_t create_at = time(NULL);
    int64_t money = 1000;
    //先写入wal（必须成功的）
    char json_data[1024];
    snprintf(json_data, sizeof(json_data), "{\"uid\":%lu,\"name\":\"%s\",\"email\":\"%s\",\"passwd_hash\":\"%s\",\"money\":%ld,\"created_at\":%lu,\"updated_at\":%lu,\"is_deleted\":%s}",
             newUid, name, email, password_hash, money, create_at, create_at,"false");
    uint64_t seq = wal_write(WAL_OP_CREATE_USER,json_data,strlen(json_data));
    if (seq == 0) {
        LOG_ERROR("function:user_service_create reason:WAL写入失败,操作终止：uid=%lu",newUid);
        return -1;
    }
    //写入成功之后写入任务提交到线程池
    LOG_DEBUG("function:user_service_create WAL写入成功,uid=%lu,seq=%lu",newUid,seq);
    
    // 添加 email->uid 索引（在 WAL 写入成功后立即添加，确保一致性）
    if (user_store_index_add(email, newUid) != 0) {
        LOG_WARN("function:user_service_create reason:添加email索引失败, email=%s, uid=%lu", email, newUid);
        // 索引添加失败不影响主流程，因为可以通过 WAL 恢复
    }
    
    User user = {0};
    user.uid = newUid;
    user.is_deleted = false;
    strncpy(user.name,name,sizeof(user.name)-1);
    user.name[sizeof(user.name)-1] = '\0';
    strncpy(user.email,email,sizeof(user.email)-1);
    user.email[sizeof(user.email)-1] = '\0';
    // 密码哈希是64个十六进制字符，需要完整复制
    strncpy(user.passwd_hash, password_hash, sizeof(user.passwd_hash) - 1);
    user.passwd_hash[sizeof(user.passwd_hash) - 1] = '\0';
    LOG_DEBUG("user_service_create: 密码哈希已保存, hash_len=%zu, hash=%s", 
              strlen(user.passwd_hash), user.passwd_hash);
    user.money = money;
    user.created_at = create_at;
    user.updated_at = create_at;

    WriteUserTaskArg *task_arg = malloc(sizeof(WriteUserTaskArg));
    if (!task_arg) {
        LOG_ERROR("function:user_service_create reason:分配任务参数内存失败");
        return -1;
    }
    task_arg->user = user;
    if (thread_pool_submit(g_storage_thread_pool, write_user_task, task_arg)!=0) {
        LOG_WARN("function:user_service_create reason:提交异步任务失败，但是数据已经写入WAL，请检查线程池状态");
        free(task_arg);
    }
    // 注意：用户缓存会由 write_user_task -> user_store_write 自动添加到缓存中
    return 0;
}

int user_service_update_money(uint64_t uid, int64_t delta) {
    // 问题1修复：只检查 uid，delta 可以为负数
    if (uid == 0) {
        LOG_ERROR("function: user_service_update_money reason:无效的uid参数");
        return -1;
    }

    User user = {0};
    if (user_store_get(uid, &user) != 0) {
        LOG_ERROR("function:user_service_update_money reason:无法获取用户数据");
        return -1;
    }

    // 问题4：如果扣费，检查余额是否足够
    if (delta < 0 && user.money + delta < 0) {
        LOG_ERROR("function:user_service_update_money reason:余额不足, uid=%lu, current=%ld, delta=%ld",
                  uid, user.money, delta);
        return -1;
    }

    // 问题2修复：使用 += 而不是 =
    int64_t old_money = user.money;
    user.money += delta;

    // 问题3修复：WAL 记录最终的金币值（或者同时记录 old_money 和 delta）
    char json_data[1024];
    snprintf(json_data, sizeof(json_data),
             "{\"uid\":%lu,\"old_money\":%ld,\"delta\":%ld,\"new_money\":%ld}",
             uid, old_money, delta, user.money);

    uint64_t seq = wal_write(WAL_OP_UPDATE_USER, json_data, strlen(json_data));
    if (seq == 0) {
        LOG_ERROR("function:user_service_update_money reason:WAL写入失败,操作终止：uid=%lu", uid);
        return -1;
    }
    LOG_INFO("function:user_service_update_money WAL写入成功,uid=%lu,seq=%lu,delta=%ld,new_money=%ld",
             uid, seq, delta, user.money);

    // 更新更新时间
    user.updated_at = time(NULL);

    WriteUserTaskArg *task_arg = (WriteUserTaskArg*)malloc(sizeof(WriteUserTaskArg));
    if (!task_arg) {
        LOG_ERROR("function:user_service_update_money reason:分配任务参数内存失败");
        return -1;
    }
    task_arg->user = user;

    if (thread_pool_submit(g_storage_thread_pool, write_user_task, task_arg) != 0) {
        LOG_WARN("function:user_service_update_money reason:提交异步任务失败，但是数据已经写入WAL，请检查线程池状态");
        free(task_arg);
    }
    return 0;
}

int user_service_update_passwd_hash(uint64_t uid, const char *passwd_hash) {
    if (uid == 0 || !passwd_hash) {
        LOG_ERROR("function:user_service_update_passwd_hash reason:无效的参数");
        return -1;
    }

    User user = {0};
    if (user_store_get(uid, &user) != 0) {
        LOG_ERROR("function:user_service_update_passwd_hash reason:无法获取用户数据, uid=%lu", uid);
        return -1;
    }

    // 复制密码哈希
    strncpy(user.passwd_hash, passwd_hash, sizeof(user.passwd_hash) - 1);
    user.passwd_hash[sizeof(user.passwd_hash) - 1] = '\0';

    // 写入WAL
    char json_data[1024];
    snprintf(json_data, sizeof(json_data),
             "{\"uid\":%lu,\"passwd_hash\":\"%s\"}",
             uid, passwd_hash);

    uint64_t seq = wal_write(WAL_OP_UPDATE_USER, json_data, strlen(json_data));
    if (seq == 0) {
        LOG_ERROR("function:user_service_update_passwd_hash reason:WAL写入失败,操作终止：uid=%lu", uid);
        return -1;
    }
    LOG_DEBUG("function:user_service_update_passwd_hash WAL写入成功,uid=%lu,seq=%lu", uid, seq);

    // 更新更新时间
    user.updated_at = time(NULL);

    WriteUserTaskArg *task_arg = (WriteUserTaskArg*)malloc(sizeof(WriteUserTaskArg));
    if (!task_arg) {
        LOG_ERROR("function:user_service_update_passwd_hash reason:分配任务参数内存失败");
        return -1;
    }
    task_arg->user = user;

    if (thread_pool_submit(g_storage_thread_pool, write_user_task, task_arg) != 0) {
        LOG_WARN("function:user_service_update_passwd_hash reason:提交异步任务失败，但是数据已经写入WAL，请检查线程池状态");
        free(task_arg);
    }
    return 0;
}

int user_service_update_age(uint64_t uid, int age) {
    if (uid == 0 || age < 0 || age > 150) {
        LOG_ERROR("function:user_service_update_age reason:无效的参数, uid=%lu, age=%d", uid, age);
        return -1;
    }

    User user = {0};
    if (user_store_get(uid, &user) != 0) {
        LOG_ERROR("function:user_service_update_age reason:无法获取用户数据, uid=%lu", uid);
        return -1;
    }

    user.age = age;

    // 写入WAL
    char json_data[1024];
    snprintf(json_data, sizeof(json_data),
             "{\"uid\":%lu,\"age\":%d}",
             uid, age);

    uint64_t seq = wal_write(WAL_OP_UPDATE_USER, json_data, strlen(json_data));
    if (seq == 0) {
        LOG_ERROR("function:user_service_update_age reason:WAL写入失败,操作终止：uid=%lu", uid);
        return -1;
    }
    LOG_DEBUG("function:user_service_update_age WAL写入成功,uid=%lu,seq=%lu,age=%d", uid, seq, age);

    // 更新更新时间
    user.updated_at = time(NULL);

    WriteUserTaskArg *task_arg = (WriteUserTaskArg*)malloc(sizeof(WriteUserTaskArg));
    if (!task_arg) {
        LOG_ERROR("function:user_service_update_age reason:分配任务参数内存失败");
        return -1;
    }
    task_arg->user = user;

    if (thread_pool_submit(g_storage_thread_pool, write_user_task, task_arg) != 0) {
        LOG_WARN("function:user_service_update_age reason:提交异步任务失败，但是数据已经写入WAL，请检查线程池状态");
        free(task_arg);
    }
    return 0;
}

int user_service_update_phone(uint64_t uid, const char *phone) {
    if (uid == 0 || !phone) {
        LOG_ERROR("function:user_service_update_phone reason:无效的参数");
        return -1;
    }

    // 简单的手机号长度验证
    size_t phone_len = strlen(phone);
    if (phone_len == 0 || phone_len >= sizeof(((User*)0)->phone)) {
        LOG_ERROR("function:user_service_update_phone reason:手机号长度无效, phone_len=%zu", phone_len);
        return -1;
    }

    User user = {0};
    if (user_store_get(uid, &user) != 0) {
        LOG_ERROR("function:user_service_update_phone reason:无法获取用户数据, uid=%lu", uid);
        return -1;
    }

    // 复制手机号
    strncpy(user.phone, phone, sizeof(user.phone) - 1);
    user.phone[sizeof(user.phone) - 1] = '\0';

    // 写入WAL
    char json_data[1024];
    snprintf(json_data, sizeof(json_data),
             "{\"uid\":%lu,\"phone\":\"%s\"}",
             uid, phone);

    uint64_t seq = wal_write(WAL_OP_UPDATE_USER, json_data, strlen(json_data));
    if (seq == 0) {
        LOG_ERROR("function:user_service_update_phone reason:WAL写入失败,操作终止：uid=%lu", uid);
        return -1;
    }
    LOG_DEBUG("function:user_service_update_phone WAL写入成功,uid=%lu,seq=%lu", uid, seq);

    // 更新更新时间
    user.updated_at = time(NULL);

    WriteUserTaskArg *task_arg = (WriteUserTaskArg*)malloc(sizeof(WriteUserTaskArg));
    if (!task_arg) {
        LOG_ERROR("function:user_service_update_phone reason:分配任务参数内存失败");
        return -1;
    }
    task_arg->user = user;

    if (thread_pool_submit(g_storage_thread_pool, write_user_task, task_arg) != 0) {
        LOG_WARN("function:user_service_update_phone reason:提交异步任务失败，但是数据已经写入WAL，请检查线程池状态");
        free(task_arg);
    }
    return 0;
}

int user_service_update_name(uint64_t uid, const char *name) {
    if (uid == 0 || !name) {
        LOG_ERROR("function:user_service_update_name reason:无效的参数");
        return -1;
    }

    // 简单的用户名长度验证
    size_t name_len = strlen(name);
    if (name_len == 0 || name_len >= sizeof(((User*)0)->name)) {
        LOG_ERROR("function:user_service_update_name reason:用户名长度无效, name_len=%zu", name_len);
        return -1;
    }

    User user = {0};
    if (user_store_get(uid, &user) != 0) {
        LOG_ERROR("function:user_service_update_name reason:无法获取用户数据, uid=%lu", uid);
        return -1;
    }

    // 复制用户名
    strncpy(user.name, name, sizeof(user.name) - 1);
    user.name[sizeof(user.name) - 1] = '\0';

    // 写入WAL
    char json_data[1024];
    snprintf(json_data, sizeof(json_data),
             "{\"uid\":%lu,\"name\":\"%s\"}",
             uid, name);

    uint64_t seq = wal_write(WAL_OP_UPDATE_USER, json_data, strlen(json_data));
    if (seq == 0) {
        LOG_ERROR("function:user_service_update_name reason:WAL写入失败,操作终止：uid=%lu", uid);
        return -1;
    }
    LOG_DEBUG("function:user_service_update_name WAL写入成功,uid=%lu,seq=%lu,name=%s", uid, seq, name);

    // 更新更新时间
    user.updated_at = time(NULL);

    WriteUserTaskArg *task_arg = (WriteUserTaskArg*)malloc(sizeof(WriteUserTaskArg));
    if (!task_arg) {
        LOG_ERROR("function:user_service_update_name reason:分配任务参数内存失败");
        return -1;
    }
    task_arg->user = user;

    if (thread_pool_submit(g_storage_thread_pool, write_user_task, task_arg) != 0) {
        LOG_WARN("function:user_service_update_name reason:提交异步任务失败，但是数据已经写入WAL，请检查线程池状态");
        free(task_arg);
    }
    return 0;
}

int user_service_update_sex(uint64_t uid, int sex) {
    if (uid == 0 || (sex != 0 && sex != 1 && sex != 2)) {
        LOG_ERROR("function:user_service_update_sex reason:无效的参数, uid=%lu, sex=%d", uid, sex);
        return -1;
    }

    User user = {0};
    if (user_store_get(uid, &user) != 0) {
        LOG_ERROR("function:user_service_update_sex reason:无法获取用户数据, uid=%lu", uid);
        return -1;
    }

    user.sex = sex;

    // 写入WAL
    char json_data[1024];
    snprintf(json_data, sizeof(json_data),
             "{\"uid\":%lu,\"sex\":%d}",
             uid, sex);

    uint64_t seq = wal_write(WAL_OP_UPDATE_USER, json_data, strlen(json_data));
    if (seq == 0) {
        LOG_ERROR("function:user_service_update_sex reason:WAL写入失败,操作终止：uid=%lu", uid);
        return -1;
    }
    LOG_DEBUG("function:user_service_update_sex WAL写入成功,uid=%lu,seq=%lu,sex=%d", uid, seq, sex);

    // 更新更新时间
    user.updated_at = time(NULL);

    WriteUserTaskArg *task_arg = (WriteUserTaskArg*)malloc(sizeof(WriteUserTaskArg));
    if (!task_arg) {
        LOG_ERROR("function:user_service_update_sex reason:分配任务参数内存失败");
        return -1;
    }
    task_arg->user = user;

    if (thread_pool_submit(g_storage_thread_pool, write_user_task, task_arg) != 0) {
        LOG_WARN("function:user_service_update_sex reason:提交异步任务失败，但是数据已经写入WAL，请检查线程池状态");
        free(task_arg);
    }
    return 0;
}


int user_service_update_email(uint64_t uid, const char *email) {
    if (uid == 0 || !email) {
        LOG_ERROR("function:user_service_update_email reason:无效的参数");
        return -1;
    }

    // 简单的邮箱长度验证
    size_t email_len = strlen(email);
    if (email_len == 0 || email_len >= sizeof(((User*)0)->email)) {
        LOG_ERROR("function:user_service_update_email reason:邮箱长度无效, email_len=%zu", email_len);
        return -1;
    }

    User user = {0};
    if (user_store_get(uid, &user) != 0) {
        LOG_ERROR("function:user_service_update_email reason:无法获取用户数据, uid=%lu", uid);
        return -1;
    }

    // 复制邮箱
    strncpy(user.email, email, sizeof(user.email) - 1);
    user.email[sizeof(user.email) - 1] = '\0';

    // 写入WAL
    char json_data[1024];
    snprintf(json_data, sizeof(json_data),
             "{\"uid\":%lu,\"email\":\"%s\"}",
             uid, email);

    uint64_t seq = wal_write(WAL_OP_UPDATE_USER, json_data, strlen(json_data));
    if (seq == 0) {
        LOG_ERROR("function:user_service_update_email reason:WAL写入失败,操作终止：uid=%lu", uid);
        return -1;
    }
    LOG_DEBUG("function:user_service_update_email WAL写入成功,uid=%lu,seq=%lu", uid, seq);

    // 更新更新时间
    user.updated_at = time(NULL);

    WriteUserTaskArg *task_arg = (WriteUserTaskArg*)malloc(sizeof(WriteUserTaskArg));
    if (!task_arg) {
        LOG_ERROR("function:user_service_update_email reason:分配任务参数内存失败");
        return -1;
    }
    task_arg->user = user;

    if (thread_pool_submit(g_storage_thread_pool, write_user_task, task_arg) != 0) {
        LOG_WARN("function:user_service_update_email reason:提交异步任务失败，但是数据已经写入WAL，请检查线程池状态");
        free(task_arg);
    }
    return 0;
}

int user_service_update_is_deleted(uint64_t uid, bool is_deleted) {
    if (uid == 0) {
        LOG_ERROR("function:user_service_update_is_deleted reason:无效的uid参数");
        return -1;
    }

    User user = {0};
    if (user_store_get(uid, &user) != 0) {
        LOG_ERROR("function:user_service_update_is_deleted reason:无法获取用户数据, uid=%lu", uid);
        return -1;
    }

    user.is_deleted = is_deleted;

    // 写入WAL
    char json_data[1024];
    snprintf(json_data, sizeof(json_data),
             "{\"uid\":%lu,\"is_deleted\":%s}",
             uid, is_deleted ? "true" : "false");

    uint64_t seq = wal_write(WAL_OP_UPDATE_USER, json_data, strlen(json_data));
    if (seq == 0) {
        LOG_ERROR("function:user_service_update_is_deleted reason:WAL写入失败,操作终止：uid=%lu", uid);
        return -1;
    }
    LOG_DEBUG("function:user_service_update_is_deleted WAL写入成功,uid=%lu,seq=%lu,is_deleted=%s",
              uid, seq, is_deleted ? "true" : "false");

    // 更新更新时间
    user.updated_at = time(NULL);

    WriteUserTaskArg *task_arg = (WriteUserTaskArg*)malloc(sizeof(WriteUserTaskArg));
    if (!task_arg) {
        LOG_ERROR("function:user_service_update_is_deleted reason:分配任务参数内存失败");
        return -1;
    }
    task_arg->user = user;

    if (thread_pool_submit(g_storage_thread_pool, write_user_task, task_arg) != 0) {
        LOG_WARN("function:user_service_update_is_deleted reason:提交异步任务失败，但是数据已经写入WAL，请检查线程池状态");
        free(task_arg);
    }

    if (is_deleted == true) {
        user_store_cache_remove(uid);
    }

    return 0;
}
// 上线下线
int user_service_update_is_online(uint64_t uid,bool is_online) {
    if (uid == 0) {
        LOG_ERROR("function:user_service_update_is_online reason:无效的uid参数");
        return -1;
    }

    User user = {0};
    if (user_store_get(uid, &user) != 0) {
        LOG_ERROR("function:user_service_update_is_online reason:无法获取用户数据, uid=%lu", uid);
        return -1;
    }

    user.is_online = is_online;

    // 写入WAL
    char json_data[1024];
    snprintf(json_data, sizeof(json_data),
             "{\"uid\":%lu,\"is_online\":%s}",
             uid, is_online ? "true" : "false");

    uint64_t seq = wal_write(WAL_OP_UPDATE_USER, json_data, strlen(json_data));
    if (seq == 0) {
        LOG_ERROR("function:user_service_update_is_online reason:WAL写入失败,操作终止：uid=%lu", uid);
        return -1;
    }
    LOG_DEBUG("function:user_service_update_is_online WAL写入成功,uid=%lu,seq=%lu,is_online=%s",
              uid, seq, is_online ? "true" : "false");

    // 更新更新时间
    user.updated_at = time(NULL);

    WriteUserTaskArg *task_arg = (WriteUserTaskArg*)malloc(sizeof(WriteUserTaskArg));
    if (!task_arg) {
        LOG_ERROR("function:user_service_update_is_online reason:分配任务参数内存失败");
        return -1;
    }
    task_arg->user = user;

    if (thread_pool_submit(g_storage_thread_pool, write_user_task, task_arg) != 0) {
        LOG_WARN("function:user_service_update_is_online reason:提交异步任务失败，但是数据已经写入WAL，请检查线程池状态");
        free(task_arg);
    }

    if (is_online == false) {
        user_store_cache_remove(uid);
    }

    return 0;
}

int user_service_delete(uint64_t uid) {
    return user_service_update_is_deleted(uid, true);
}

int user_service_get(uint64_t uid, User *user) {
    return user_store_get(uid,user);
}

bool user_service_exists(uint64_t uid) {
    return user_store_exists(uid);
}



void handle_user_create(HttpRequest *req, HttpResponse *res) {
    //前端传递用户基本信息 从req->body中解析
    LOG_INFO("handle_user_create: req->body: %s", req->body ? req->body : "(NULL)");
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
    cJSON *json = cJSON_Parse(req->body);
    // 设置响应
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    // 提取 email 和 password
    cJSON *email_json = cJSON_GetObjectItemCaseSensitive(json, "email");
    cJSON *password_json = cJSON_GetObjectItemCaseSensitive(json, "password");
    cJSON *name_json = cJSON_GetObjectItemCaseSensitive(json, "name");
    char *email= NULL;
    char *name =NULL;
    char *password= NULL;
    if (cJSON_IsString(email_json) && email_json->valuestring != NULL) {
        email = email_json->valuestring;
        LOG_INFO("提取到的 email: %s", email);
    } else {
        LOG_ERROR("email 字段不存在或格式错误");
    }

    if (cJSON_IsString(password_json) && password_json->valuestring != NULL) {
        password = password_json->valuestring;
        LOG_INFO("提取到的 password: %s", password);
    } else {
        LOG_ERROR("password 字段不存在或格式错误");
    }

    if (cJSON_IsString(name_json) && name_json->valuestring != NULL) {
        name = name_json->valuestring;
        LOG_INFO("提取到的 name: %s", name);
    } else {
        LOG_ERROR("name 字段不存在或格式错误");
    }


    // 检查必要字段是否都存在
    if (!email || !password || !name) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 email、password 或 name\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 调用服务层创建用户
    int ret = user_service_create(name, password, email);
    if (ret == -2) {
        // 邮箱已注册
        cJSON_Delete(json);
        res->status_code = 409;
        res->status_message = "Conflict";
        char *error_body = "{\"code\":409,\"message\":\"邮箱已被注册\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    } else if (ret != 0) {
        // 系统错误
        cJSON_Delete(json);
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"创建用户失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 设置成功响应
    res->status_code = 200;
    res->status_message = "OK";
    char *json_body = "{\"code\":200,\"message\":\"注册成功\"}";
    res->body = strdup(json_body);
    res->content_length = (int)strlen(json_body);
    add_response_header(res, "Content-Type", "application/json");

    // 释放 JSON 对象
    cJSON_Delete(json);
}

void handle_user_login(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_user_login: req->body: %s", req->body ? req->body : "(NULL)");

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

    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 提取 email 和 password
    cJSON *email_json = cJSON_GetObjectItemCaseSensitive(json, "email");
    cJSON *password_json = cJSON_GetObjectItemCaseSensitive(json, "password");
    char *email = NULL;
    char *password = NULL;

    if (cJSON_IsString(email_json) && email_json->valuestring != NULL) {
        email = email_json->valuestring;
        LOG_INFO("提取到的 email: %s", email);
    } else {
        LOG_ERROR("email 字段不存在或格式错误");
    }

    if (cJSON_IsString(password_json) && password_json->valuestring != NULL) {
        password = password_json->valuestring;
        LOG_INFO("提取到的 password: %s", password);
    } else {
        LOG_ERROR("password 字段不存在或格式错误");
    }

    // 检查必要字段是否都存在
    if (!email || !password) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 email 或 password\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 调用认证服务进行登录
    char token[512] = {0};
    uint64_t uid = 0;
    int ret = auth_service_login(email, password, token, sizeof(token), &uid, 0);

    if (ret != 0) {
        // 登录失败（用户不存在、密码错误等）
        cJSON_Delete(json);
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"邮箱或密码错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 登录成功，返回token和用户信息
    cJSON *response_json = cJSON_CreateObject();
    cJSON_AddNumberToObject(response_json, "code", 200);
    cJSON_AddStringToObject(response_json, "message", "登录成功");
    cJSON_AddStringToObject(response_json, "token", token);
    cJSON_AddNumberToObject(response_json, "uid", (double)uid);

    char *json_body = cJSON_Print(response_json);
    if (!json_body) {
        cJSON_Delete(response_json);
        cJSON_Delete(json);
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"生成响应失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    res->status_code = 200;
    res->status_message = "OK";
    res->body = json_body;
    res->content_length = (int)strlen(json_body);
    add_response_header(res, "Content-Type", "application/json");

    // 释放 JSON 对象
    cJSON_Delete(response_json);
    cJSON_Delete(json);
}

void handle_user_logout(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_user_logout: 开始处理登出请求");

    // 从请求中提取 token 并验证
    char token[512] = {0};
    if (auth_service_get_token_from_request(req, token, sizeof(token)) != 0) {
        // 没有 token，返回未授权
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 验证 token 并获取用户ID
    uint64_t uid = 0;
    if (auth_service_verify_token(token, &uid) != 0) {
        // Token 无效或已过期
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"Token无效或已过期\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 调用登出服务
    int ret = auth_service_logout(uid);
    if (ret != 0) {
        // 登出失败
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"登出失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 登出成功
    res->status_code = 200;
    res->status_message = "OK";
    char *json_body = "{\"code\":200,\"message\":\"登出成功\"}";
    res->body = strdup(json_body);
    res->content_length = (int)strlen(json_body);
    add_response_header(res, "Content-Type", "application/json");

    LOG_INFO("handle_user_logout: 用户登出成功, uid=%lu", uid);
}

void handle_get_profile(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_get_profile:开始处理获取用户信息请求");

    char token[512]={0};
    if (auth_service_get_token_from_request(req,token,sizeof(token))!=0) {
        // 没有token，返回未授权
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    uint64_t uid = 0;
    if (auth_service_verify_token(token,&uid)!=0) {
        // token 无效或已过期
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"Token无效或已过期\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    User user = {0};
    int ret = user_service_get(uid,&user);
    if (ret!=0) {
        // 获取用户信息失败
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"获取用户信息失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 将用户信息转换为 JSON（排除敏感信息）
    cJSON *user_json = user_to_json(&user);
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

    res->status_code = 200;
    res->status_message = "OK";
    res->body = json_body;  // cJSON_Print 返回的字符串需要由调用者释放
    res->content_length = (int)strlen(json_body);
    add_response_header(res, "Content-Type", "application/json");

    // 释放 JSON 对象（但保留字符串，因为 res->body 需要它）
    cJSON_Delete(user_json);

    LOG_INFO("handle_get_profile：获取用户信息成功, uid=%lu", uid);
}

void handle_update_profile(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_update_profile：开始处理更新用户信息请求");

    // 验证 token 并获取用户ID
    char token[512] = {0};
    if (auth_service_get_token_from_request(req, token, sizeof(token)) != 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    uint64_t uid = 0;
    if (auth_service_verify_token(token, &uid) != 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"Token无效或已过期\"}";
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

    // 解析 JSON 请求体
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 检查并拒绝修改不可更改的字段
    if (cJSON_GetObjectItem(json, "uid") ||
        cJSON_GetObjectItem(json, "email") ||
        cJSON_GetObjectItem(json, "money") ||
        cJSON_GetObjectItem(json, "created_at") ||
        cJSON_GetObjectItem(json, "updated_at") ||
        cJSON_GetObjectItem(json, "last_login_at") ||
        cJSON_GetObjectItem(json, "is_deleted") ||
        cJSON_GetObjectItem(json, "is_online") ||
        cJSON_GetObjectItem(json, "passwd_hash")) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"不允许修改该字段\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 先读取一次用户数据，避免并发写入导致的数据覆盖
    User user = {0};
    if (user_store_get(uid, &user) != 0) {
        LOG_ERROR("handle_update_profile: 无法获取用户数据, uid=%lu", uid);
        cJSON_Delete(json);
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"获取用户数据失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 更新可更改的字段（批量更新，避免多次读取和写入）
    int update_count = 0;
    int has_error = 0;
    char wal_json_data[2048] = {0};  // 用于合并WAL数据
    int wal_json_pos = 0;

    // 更新用户名
    cJSON *name_json = cJSON_GetObjectItemCaseSensitive(json, "name");
    if (name_json && cJSON_IsString(name_json) && name_json->valuestring) {
        strncpy(user.name, name_json->valuestring, sizeof(user.name) - 1);
        user.name[sizeof(user.name) - 1] = '\0';
        update_count++;
        if (wal_json_pos > 0) wal_json_pos += snprintf(wal_json_data + wal_json_pos, sizeof(wal_json_data) - wal_json_pos, ",");
        wal_json_pos += snprintf(wal_json_data + wal_json_pos, sizeof(wal_json_data) - wal_json_pos, "\"name\":\"%s\"", user.name);
        LOG_INFO("handle_update_profile: 更新用户名成功, uid=%lu, name=%s", uid, user.name);
    }

    // 更新年龄
    cJSON *age_json = cJSON_GetObjectItemCaseSensitive(json, "age");
    if (age_json && cJSON_IsNumber(age_json)) {
        int age = (int)age_json->valuedouble;
        if (age >= 0 && age <= 150) {
            user.age = age;
            update_count++;
            if (wal_json_pos > 0) wal_json_pos += snprintf(wal_json_data + wal_json_pos, sizeof(wal_json_data) - wal_json_pos, ",");
            wal_json_pos += snprintf(wal_json_data + wal_json_pos, sizeof(wal_json_data) - wal_json_pos, "\"age\":%d", age);
            LOG_INFO("handle_update_profile: 更新年龄成功, uid=%lu, age=%d", uid, age);
        } else {
            has_error = 1;
            LOG_ERROR("handle_update_profile: 年龄无效, uid=%lu, age=%d", uid, age);
        }
    }

    // 更新手机号
    cJSON *phone_json = cJSON_GetObjectItemCaseSensitive(json, "phone");
    if (phone_json && cJSON_IsString(phone_json) && phone_json->valuestring) {
        size_t phone_len = strlen(phone_json->valuestring);
        if (phone_len > 0 && phone_len < sizeof(user.phone)) {
            strncpy(user.phone, phone_json->valuestring, sizeof(user.phone) - 1);
            user.phone[sizeof(user.phone) - 1] = '\0';
            update_count++;
            if (wal_json_pos > 0) wal_json_pos += snprintf(wal_json_data + wal_json_pos, sizeof(wal_json_data) - wal_json_pos, ",");
            wal_json_pos += snprintf(wal_json_data + wal_json_pos, sizeof(wal_json_data) - wal_json_pos, "\"phone\":\"%s\"", user.phone);
            LOG_INFO("handle_update_profile: 更新手机号成功, uid=%lu, phone=%s", uid, user.phone);
        } else {
            has_error = 1;
            LOG_ERROR("handle_update_profile: 手机号长度无效, uid=%lu, phone_len=%zu", uid, phone_len);
        }
    }

    // 更新性别
    cJSON *sex_json = cJSON_GetObjectItemCaseSensitive(json, "sex");
    if (sex_json && cJSON_IsNumber(sex_json)) {
        int sex = (int)sex_json->valuedouble;
        if (sex == 0 || sex == 1 || sex == 2) {
            user.sex = sex;
            update_count++;
            if (wal_json_pos > 0) wal_json_pos += snprintf(wal_json_data + wal_json_pos, sizeof(wal_json_data) - wal_json_pos, ",");
            wal_json_pos += snprintf(wal_json_data + wal_json_pos, sizeof(wal_json_data) - wal_json_pos, "\"sex\":%d", sex);
            LOG_INFO("handle_update_profile: 更新性别成功, uid=%lu, sex=%d", uid, sex);
        } else {
            has_error = 1;
            LOG_ERROR("handle_update_profile: 性别值无效, uid=%lu, sex=%d", uid, sex);
        }
    }

    cJSON_Delete(json);

    // 如果有更新，写入WAL并提交异步写入任务
    if (update_count > 0) {
        // 更新更新时间
        user.updated_at = time(NULL);

        // 构建WAL JSON数据
        char final_wal_json[4096];  // 增加到 4096 字节，确保不会溢出（wal_json_data 最大 2048 + uid 等前缀后缀）
        snprintf(final_wal_json, sizeof(final_wal_json), "{\"uid\":%lu,%s}", uid, wal_json_data);

        // 写入WAL
        uint64_t seq = wal_write(WAL_OP_UPDATE_USER, final_wal_json, strlen(final_wal_json));
        if (seq == 0) {
            LOG_ERROR("handle_update_profile: WAL写入失败, uid=%lu", uid);
            has_error = 1;
        } else {
            LOG_DEBUG("handle_update_profile: WAL写入成功, uid=%lu, seq=%lu, update_count=%d", uid, seq, update_count);
            
            // 提交异步写入任务（只写入一次，包含所有更新）
            WriteUserTaskArg *task_arg = (WriteUserTaskArg*)malloc(sizeof(WriteUserTaskArg));
            if (!task_arg) {
                LOG_ERROR("handle_update_profile: 分配任务参数内存失败, uid=%lu", uid);
                has_error = 1;
            } else {
                task_arg->user = user;
                if (thread_pool_submit(g_storage_thread_pool, write_user_task, task_arg) != 0) {
                    LOG_WARN("handle_update_profile: 提交异步任务失败，但是数据已经写入WAL, uid=%lu", uid);
                    free(task_arg);
                }
            }
        }
    }

    // 构建响应
    if (has_error && update_count == 0) {
        // 所有更新都失败
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"更新用户信息失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
    } else if (has_error) {
        // 部分更新成功
        res->status_code = 200;
        res->status_message = "OK";
        char response_body[256];
        snprintf(response_body, sizeof(response_body),
                 "{\"code\":200,\"message\":\"部分更新成功\",\"updated_count\":%d}", update_count);
        res->body = strdup(response_body);
        res->content_length = (int)strlen(response_body);
        add_response_header(res, "Content-Type", "application/json");
    } else {
        // 全部更新成功
        res->status_code = 200;
        res->status_message = "OK";
        char response_body[256];
        snprintf(response_body, sizeof(response_body),
                 "{\"code\":200,\"message\":\"更新成功\",\"updated_count\":%d}", update_count);
        res->body = strdup(response_body);
        res->content_length = (int)strlen(response_body);
        add_response_header(res, "Content-Type", "application/json");
    }

    LOG_INFO("handle_update_profile：更新用户信息完成, uid=%lu, update_count=%d", uid, update_count);
}


void handle_change_password(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_change_password: 开始处理修改密码请求");

    // 验证 token 并获取用户ID
    char token[512] = {0};
    if (auth_service_get_token_from_request(req, token, sizeof(token)) != 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    uint64_t uid = 0;
    if (auth_service_verify_token(token, &uid) != 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"Token无效或已过期\"}";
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

    // 解析 JSON 请求体
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 提取旧密码和新密码
    cJSON *old_password_json = cJSON_GetObjectItemCaseSensitive(json, "old_password");
    cJSON *new_password_json = cJSON_GetObjectItemCaseSensitive(json, "new_password");
    
    char *old_password = NULL;
    char *new_password = NULL;

    if (cJSON_IsString(old_password_json) && old_password_json->valuestring != NULL) {
        old_password = old_password_json->valuestring;
    } else {
        LOG_ERROR("old_password 字段不存在或格式错误");
    }

    if (cJSON_IsString(new_password_json) && new_password_json->valuestring != NULL) {
        new_password = new_password_json->valuestring;
    } else {
        LOG_ERROR("new_password 字段不存在或格式错误");
    }

    // 检查必要字段是否都存在
    if (!old_password || !new_password) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 old_password 或 new_password\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 验证新密码长度（至少6位）
    if (strlen(new_password) < 6) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"新密码长度至少为6位\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 获取用户数据以验证旧密码
    User user = {0};
    if (user_service_get(uid, &user) != 0) {
        cJSON_Delete(json);
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"获取用户信息失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 验证旧密码
    if (!verify_password(old_password, user.passwd_hash)) {
        cJSON_Delete(json);
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"旧密码错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 加密新密码
    char new_password_hash[65] = {0};
    if (encrypt_password(new_password, new_password_hash) != 0) {
        cJSON_Delete(json);
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"密码加密失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 更新密码
    int ret = user_service_update_passwd_hash(uid, new_password_hash);
    cJSON_Delete(json);

    if (ret != 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"修改密码失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }

    // 修改成功
    res->status_code = 200;
    res->status_message = "OK";
    char *json_body = "{\"code\":200,\"message\":\"密码修改成功\"}";
    res->body = strdup(json_body);
    res->content_length = (int)strlen(json_body);
    add_response_header(res, "Content-Type", "application/json");

    LOG_INFO("handle_change_password: 密码修改成功, uid=%lu", uid);
}