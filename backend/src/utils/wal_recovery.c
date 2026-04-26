//
// Created by yiyu on 2025/12/25.
//
// WAL 恢复模块实现

#include "wal_recovery.h"
#include "wal.h"
#include "log.h"
#include "../storage/user_store.h"
#include "../storage/friend_store.h"
#include "../storage/chat_store.h"
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <stdio.h>
#include <unistd.h>

#include "config.h"
#define SHUTDOWN_FLAG_FILE CONFIG_PATH_SHUTDOWN_FLAG

// 从 JSON 字符串中解析 uint64_t 值
static int parse_json_uint64(const char *json, const char *key, uint64_t *value) {
    if (!json || !key || !value) {
        return -1;
    }

    // 构建搜索模式："key":
    char search_pattern[64];
    int pattern_len = snprintf(search_pattern, sizeof(search_pattern), "\"%s\":", key);
    if (pattern_len < 0 || pattern_len >= (int)sizeof(search_pattern)) {
        return -1;
    }

    const char *pos = strstr(json, search_pattern);
    if (!pos) {
        return -1;
    }

    // 跳过":"和可能的空格
    pos += pattern_len;
    while (*pos == ' ' || *pos == '\t') pos++;

    // 解析数字
    char *endptr;
    *value = strtoull(pos, &endptr, 10);

    // 检查解析是否成功
    if (endptr == pos) {
        return -1;
    }

    return 0;
}

// 从 JSON 字符串中解析 int64_t 值
static int parse_json_int64(const char *json, const char *key, int64_t *value) {
    if (!json || !key || !value) {
        return -1;
    }

    char search_pattern[64];
    int pattern_len = snprintf(search_pattern, sizeof(search_pattern), "\"%s\":", key);
    if (pattern_len < 0 || pattern_len >= (int)sizeof(search_pattern)) {
        return -1;
    }

    const char *pos = strstr(json, search_pattern);
    if (!pos) {
        return -1;
    }

    pos += pattern_len;
    while (*pos == ' ' || *pos == '\t') pos++;

    char *endptr;
    *value = strtoll(pos, &endptr, 10);

    if (endptr == pos) {
        return -1;
    }

    return 0;
}

// 从 JSON 字符串中解析字符串值
static int parse_json_string(const char *json, const char *key, char *value, size_t value_size) {
    if (!json || !key || !value || value_size == 0) {
        return -1;
    }

    char search_pattern[64];
    int pattern_len = snprintf(search_pattern, sizeof(search_pattern), "\"%s\":\"", key);
    if (pattern_len < 0 || pattern_len >= (int)sizeof(search_pattern)) {
        return -1;
    }

    const char *pos = strstr(json, search_pattern);
    if (!pos) {
        return -1;
    }

    pos += pattern_len;  // 跳过 "key":"

    // 查找结束引号
    const char *end = strchr(pos, '"');
    if (!end) {
        return -1;
    }

    size_t len = end - pos;
    if (len >= value_size) {
        len = value_size - 1;
    }

    strncpy(value, pos, len);
    value[len] = '\0';

    return 0;
}

// 恢复创建用户操作
static int recover_create_user(const char *json_data) {
    uint64_t uid = 0;
    char name[64] = {0};
    char email[256] = {0};
    char passwd_hash[65] = {0};
    int64_t money = 0;
    uint64_t created_at = 0;
    uint64_t updated_at = 0;
    bool is_deleted = false;

    // 解析 JSON
    if (parse_json_uint64(json_data, "uid", &uid) != 0 ||
        parse_json_string(json_data, "name", name, sizeof(name)) != 0 ||
        parse_json_string(json_data, "email", email, sizeof(email)) != 0 ||
        parse_json_string(json_data, "passwd_hash", passwd_hash, sizeof(passwd_hash)) != 0 ||
        parse_json_int64(json_data, "money", &money) != 0 ||
        parse_json_uint64(json_data, "created_at", &created_at) != 0 ||
        parse_json_uint64(json_data, "updated_at", &updated_at) != 0) {
        LOG_ERROR("wal_recovery: 解析创建用户 JSON 失败");
        return -1;
    }

    // 检查 is_deleted（可选字段）
    if (strstr(json_data, "\"is_deleted\":true") != NULL) {
        is_deleted = true;
    }

    // 检查用户是否已存在（避免重复恢复）
    User existing_user = {0};
    if (user_store_get(uid, &existing_user) == 0) {
        LOG_DEBUG("wal_recovery: 用户已存在，跳过恢复, uid=%lu", uid);
        return 0;  // 已存在，跳过
    }

    // 创建用户对象
    User user = {0};
    user.uid = uid;
    strncpy(user.name, name, sizeof(user.name) - 1);
    user.name[sizeof(user.name) - 1] = '\0';
    strncpy(user.email, email, sizeof(user.email) - 1);
    user.email[sizeof(user.email) - 1] = '\0';
    strncpy(user.passwd_hash, passwd_hash, sizeof(user.passwd_hash) - 1);
    user.passwd_hash[sizeof(user.passwd_hash) - 1] = '\0';
    user.money = money;
    user.created_at = created_at;
    user.updated_at = updated_at;
    user.is_deleted = is_deleted;

    // 直接写入文件（恢复时不需要再写 WAL）
    if (user_store_write(&user) != 0) {
        LOG_ERROR("wal_recovery: 恢复用户写入失败, uid=%lu", uid);
        return -1;
    }

    // 恢复 email 索引
    user_store_index_add(email, uid);

    LOG_INFO("wal_recovery: 恢复创建用户成功, uid=%lu, email=%s", uid, email);
    return 0;
}

// 恢复更新用户操作
static int recover_update_user(const char *json_data) {
    uint64_t uid = 0;

    // 解析 uid（必须字段）
    if (parse_json_uint64(json_data, "uid", &uid) != 0) {
        LOG_ERROR("wal_recovery: 解析更新用户 JSON 失败，缺少 uid");
        return -1;
    }

    // 获取现有用户数据
    User user = {0};
    if (user_store_get(uid, &user) != 0) {
        LOG_WARN("wal_recovery: 更新用户时用户不存在，跳过, uid=%lu", uid);
        return 0;  // 用户不存在，跳过
    }

    // 解析并更新字段（只更新 JSON 中存在的字段）
    int64_t new_money = 0;
    if (parse_json_int64(json_data, "new_money", &new_money) == 0) {
        user.money = new_money;
    }

    // 解析其他可能的更新字段
    char passwd_hash[65] = {0};
    if (parse_json_string(json_data, "passwd_hash", passwd_hash, sizeof(passwd_hash)) == 0) {
        strncpy(user.passwd_hash, passwd_hash, sizeof(user.passwd_hash) - 1);
        user.passwd_hash[sizeof(user.passwd_hash) - 1] = '\0';
    }

    int age = 0;
    if (parse_json_uint64(json_data, "age", (uint64_t*)&age) == 0) {
        user.age = age;
    }

    char phone[16] = {0};
    if (parse_json_string(json_data, "phone", phone, sizeof(phone)) == 0) {
        strncpy(user.phone, phone, sizeof(user.phone) - 1);
        user.phone[sizeof(user.phone) - 1] = '\0';
    }

    char name[64] = {0};
    if (parse_json_string(json_data, "name", name, sizeof(name)) == 0) {
        strncpy(user.name, name, sizeof(user.name) - 1);
        user.name[sizeof(user.name) - 1] = '\0';
    }

    int sex = 0;
    if (parse_json_uint64(json_data, "sex", (uint64_t*)&sex) == 0) {
        user.sex = sex;
    }

    bool is_deleted = false;
    if (strstr(json_data, "\"is_deleted\":true") != NULL) {
        is_deleted = true;
        user.is_deleted = true;
    } else if (strstr(json_data, "\"is_deleted\":false") != NULL) {
        is_deleted = false;
        user.is_deleted = false;
    }

    bool is_online = false;
    if (strstr(json_data, "\"is_online\":true") != NULL) {
        is_online = true;
        user.is_online = true;
    } else if (strstr(json_data, "\"is_online\":false") != NULL) {
        is_online = false;
        user.is_online = false;
    }

    uint64_t last_login_at = 0;
    if (parse_json_uint64(json_data, "last_login_at", &last_login_at) == 0) {
        user.last_login_at = last_login_at;
    }

    // 更新 updated_at
    user.updated_at = time(NULL);

    // 写入文件
    if (user_store_write(&user) != 0) {
        LOG_ERROR("wal_recovery: 恢复更新用户写入失败, uid=%lu", uid);
        return -1;
    }

    LOG_DEBUG("wal_recovery: 恢复更新用户成功, uid=%lu", uid);
    return 0;
}

// 恢复添加好友操作
static int recover_add_friend(const char *json_data) {
    uint64_t uid1 = 0;
    uint64_t uid2 = 0;
    uint64_t friend_id = 0;
    int status = 0;
    char remark[64] = {0};
    uint64_t created_at = 0;
    uint64_t updated_at = 0;

    // 解析 friend_id（必须字段）
    if (parse_json_uint64(json_data, "friend_id", &friend_id) != 0) {
        LOG_ERROR("wal_recovery: 解析添加好友 JSON 失败，缺少 friend_id");
        return -1;
    }

    // 解析 uid1 和 uid2（新格式，如果不存在则使用旧格式逻辑）
    bool has_uid = (parse_json_uint64(json_data, "uid1", &uid1) == 0 &&
                    parse_json_uint64(json_data, "uid2", &uid2) == 0);

    if (!has_uid) {
        // 旧格式：只有 friend_id，无法确定 uid1 和 uid2
        // 这种情况下，我们无法准确恢复，只能记录警告
        LOG_WARN("wal_recovery: 旧格式 WAL 日志，缺少 uid1 和 uid2，无法恢复添加好友操作, friend_id=%lu", friend_id);
        return 0;  // 跳过，不报错
    }

    // 解析其他字段
    if (parse_json_uint64(json_data, "status", (uint64_t*)&status) != 0 ||
        parse_json_uint64(json_data, "created_at", &created_at) != 0 ||
        parse_json_uint64(json_data, "updated_at", &updated_at) != 0) {
        LOG_ERROR("wal_recovery: 解析添加好友 JSON 失败，缺少必要字段");
        return -1;
    }

    // 解析备注（可选字段）
    parse_json_string(json_data, "remark", remark, sizeof(remark));

    // 检查好友关系是否已存在（避免重复恢复）
    FriendList *friend_list = NULL;
    if (friend_store_get_list(uid2, &friend_list) == 0) {
        bool exists = false;
        for (uint32_t i = 0; i < friend_list->friend_count; i++) {
            if (friend_list->friends[i].friend_id == friend_id) {
                exists = true;
                break;
            }
        }
        friend_store_list_free(friend_list);
        if (exists) {
            LOG_DEBUG("wal_recovery: 好友关系已存在，跳过恢复, uid1=%lu, uid2=%lu, friend_id=%lu", 
                     uid1, uid2, friend_id);
            return 0;
        }
    }

    // 在 uid2 的好友列表中添加 friend_id
    if (friend_store_add(uid2, friend_id) != 0) {
        LOG_ERROR("wal_recovery: 恢复添加好友失败, uid2=%lu, friend_id=%lu", uid2, friend_id);
        return -1;
    }

    // 如果需要更新状态和备注，使用 friend_store_update
    if (status != 0 || remark[0] != '\0') {
        FriendInfo friend_info = {
            .friend_id = friend_id,
            .status = (FriendStatus)status,
            .created_at = created_at,
            .updated_at = updated_at
        };
        strncpy(friend_info.remark, remark, sizeof(friend_info.remark) - 1);
        friend_info.remark[sizeof(friend_info.remark) - 1] = '\0';
        
        if (friend_store_update(uid2, friend_id, &friend_info) != 0) {
            LOG_WARN("wal_recovery: 更新好友信息失败, uid2=%lu, friend_id=%lu", uid2, friend_id);
        }
    }

    LOG_INFO("wal_recovery: 恢复添加好友成功, uid1=%lu, uid2=%lu, friend_id=%lu", uid1, uid2, friend_id);
    return 0;
}

// 恢复更新好友操作
static int recover_update_friend(const char *json_data) {
    uint64_t uid1 = 0;
    uint64_t uid2 = 0;
    uint64_t friend_id = 0;
    int status = 0;
    char remark[64] = {0};
    uint64_t created_at = 0;
    uint64_t updated_at = 0;

    // 解析 friend_id（必须字段）
    if (parse_json_uint64(json_data, "friend_id", &friend_id) != 0) {
        LOG_ERROR("wal_recovery: 解析更新好友 JSON 失败，缺少 friend_id");
        return -1;
    }

    // 解析 uid1 和 uid2（新格式，如果不存在则使用旧格式逻辑）
    bool has_uid = (parse_json_uint64(json_data, "uid1", &uid1) == 0 &&
                    parse_json_uint64(json_data, "uid2", &uid2) == 0);

    if (!has_uid) {
        // 旧格式：只有 friend_id，无法确定 uid1 和 uid2
        LOG_WARN("wal_recovery: 旧格式 WAL 日志，缺少 uid1 和 uid2，无法恢复更新好友操作, friend_id=%lu", friend_id);
        return 0;  // 跳过，不报错
    }

    // 解析其他字段
    if (parse_json_uint64(json_data, "status", (uint64_t*)&status) != 0 ||
        parse_json_uint64(json_data, "created_at", &created_at) != 0 ||
        parse_json_uint64(json_data, "updated_at", &updated_at) != 0) {
        LOG_ERROR("wal_recovery: 解析更新好友 JSON 失败，缺少必要字段");
        return -1;
    }

    // 解析备注（可选字段）
    parse_json_string(json_data, "remark", remark, sizeof(remark));

    // 检查好友关系是否存在
    FriendList *friend_list = NULL;
    if (friend_store_get_list(uid1, &friend_list) != 0) {
        LOG_WARN("wal_recovery: 获取好友列表失败，跳过更新, uid1=%lu", uid1);
        return 0;
    }

    bool exists = false;
    for (uint32_t i = 0; i < friend_list->friend_count; i++) {
        if (friend_list->friends[i].friend_id == friend_id) {
            exists = true;
            break;
        }
    }
    friend_store_list_free(friend_list);

    if (!exists) {
        LOG_WARN("wal_recovery: 好友关系不存在，跳过更新, uid1=%lu, friend_id=%lu", uid1, friend_id);
        return 0;
    }

    // 更新好友信息
    FriendInfo friend_info = {
        .friend_id = friend_id,
        .status = (FriendStatus)status,
        .created_at = created_at,
        .updated_at = updated_at
    };
    strncpy(friend_info.remark, remark, sizeof(friend_info.remark) - 1);
    friend_info.remark[sizeof(friend_info.remark) - 1] = '\0';

    if (friend_store_update(uid1, friend_id, &friend_info) != 0) {
        LOG_ERROR("wal_recovery: 恢复更新好友失败, uid1=%lu, friend_id=%lu", uid1, friend_id);
        return -1;
    }

    LOG_INFO("wal_recovery: 恢复更新好友成功, uid1=%lu, friend_id=%lu", uid1, friend_id);
    return 0;
}

// 恢复删除好友操作
static int recover_remove_friend(const char *json_data) {
    uint64_t uid1 = 0;
    uint64_t uid2 = 0;
    uint64_t friend_id = 0;

    // 解析 friend_id（必须字段）
    if (parse_json_uint64(json_data, "friend_id", &friend_id) != 0) {
        LOG_ERROR("wal_recovery: 解析删除好友 JSON 失败，缺少 friend_id");
        return -1;
    }

    // 解析 uid1 和 uid2（新格式，如果不存在则使用旧格式逻辑）
    bool has_uid = (parse_json_uint64(json_data, "uid1", &uid1) == 0 &&
                    parse_json_uint64(json_data, "uid2", &uid2) == 0);

    if (!has_uid) {
        // 旧格式：只有 friend_id，无法确定 uid1 和 uid2
        LOG_WARN("wal_recovery: 旧格式 WAL 日志，缺少 uid1 和 uid2，无法恢复删除好友操作, friend_id=%lu", friend_id);
        return 0;  // 跳过，不报错
    }

    // 在 uid1 的好友列表中删除 friend_id
    if (friend_store_remove(uid1, friend_id) != 0) {
        LOG_WARN("wal_recovery: 恢复删除好友失败（可能已不存在）, uid1=%lu, friend_id=%lu", 
                uid1, friend_id);
        // 不返回错误，因为可能已经不存在了
    }

    LOG_INFO("wal_recovery: 恢复删除好友成功, uid1=%lu, friend_id=%lu", uid1, friend_id);
    return 0;
}

// 恢复发送私聊消息操作
static int recover_send_chat_private(const char *json_data) {
    uint64_t from_uid = 0;
    uint64_t to_uid = 0;
    uint64_t timestamp = 0;
    char message[256] = {0};

    // 解析 JSON
    if (parse_json_uint64(json_data, "from_uid", &from_uid) != 0 ||
        parse_json_uint64(json_data, "to_uid", &to_uid) != 0 ||
        parse_json_uint64(json_data, "timestamp", &timestamp) != 0 ||
        parse_json_string(json_data, "message", message, sizeof(message)) != 0) {
        LOG_ERROR("wal_recovery: 解析发送私聊消息 JSON 失败");
        return -1;
    }

    // 写入聊天消息（恢复时不需要再写 WAL）
    size_t msg_len = strlen(message);
    if (chat_store_write_private_message(from_uid, to_uid, timestamp, message, msg_len) != 0) {
        LOG_ERROR("wal_recovery: 恢复发送私聊消息失败, from_uid=%lu, to_uid=%lu", from_uid, to_uid);
        return -1;
    }

    LOG_INFO("wal_recovery: 恢复发送私聊消息成功, from_uid=%lu, to_uid=%lu", from_uid, to_uid);
    return 0;
}

// WAL 恢复回调函数
static int wal_recovery_callback(const WalEntry *entry, void *user_data) {
    if (!entry) {
        return -1;
    }

    // 确保 data 以 null 结尾（用于字符串操作）
    char *json_data = NULL;
    if (entry->data_len > 0) {
        json_data = (char*)malloc(entry->data_len + 1);
        if (!json_data) {
            LOG_ERROR("wal_recovery: 分配内存失败");
            return -1;
        }
        memcpy(json_data, entry->data, entry->data_len);
        json_data[entry->data_len] = '\0';
    } else {
        json_data = (char*)calloc(1, 1);
    }

    int ret = 0;

    // 根据操作类型恢复数据
    switch (entry->op_type) {
        case WAL_OP_CREATE_USER:
            ret = recover_create_user(json_data);
            break;

        case WAL_OP_UPDATE_USER:
        case WAL_OP_DELETE_USER:
            // 删除用户实际上是标记为已删除
            ret = recover_update_user(json_data);
            break;

        case WAL_OP_CHECKPOINT:
            // Checkpoint 标记，只记录日志
            LOG_DEBUG("wal_recovery: 发现 checkpoint, seq=%lu", entry->sequence);
            ret = 0;
            break;

        case WAL_OP_ADD_FRIEND:
            ret = recover_add_friend(json_data);
            break;

        case WAL_OP_UPDATE_FRIEND:
            ret = recover_update_friend(json_data);
            break;

        case WAL_OP_REMOVE_FRIEND:
            ret = recover_remove_friend(json_data);
            break;

        case WAL_OP_SEND_CHAT_PRIVATE:
            ret = recover_send_chat_private(json_data);
            break;

        default:
            LOG_WARN("wal_recovery: 未知的操作类型: %d, seq=%lu", entry->op_type, entry->sequence);
            ret = 0;  // 跳过未知类型，不中断恢复
            break;
    }

    free(json_data);
    return ret;
}

// 执行 WAL 恢复
int wal_recovery_execute(void) {
    LOG_INFO("wal_recovery: 开始执行 WAL 恢复...");

    // 查找最新的 checkpoint
    uint64_t checkpoint_seq = wal_find_latest_checkpoint();
    if (checkpoint_seq > 0) {
        LOG_INFO("wal_recovery: 找到最新 checkpoint, seq=%lu", checkpoint_seq);
    } else {
        LOG_INFO("wal_recovery: 未找到 checkpoint，将从第一条日志开始恢复");
        checkpoint_seq = 0;
    }

    // 重放 WAL 日志
    int replayed_count = wal_replay(checkpoint_seq, wal_recovery_callback, NULL);
    if (replayed_count < 0) {
        LOG_ERROR("wal_recovery: WAL 恢复失败");
        return -1;
    }

    LOG_INFO("wal_recovery: WAL 恢复完成，成功重放 %d 条操作", replayed_count);
    return replayed_count;
}

// 检查是否需要执行 WAL 恢复
bool wal_need_recovery(void) {
    // 尝试打开关闭标志文件
    FILE *fp = fopen(SHUTDOWN_FLAG_FILE, "r");
    if (!fp) {
        // 标志文件不存在，可能是崩溃
        LOG_INFO("wal_recovery: 未找到关闭标志文件，可能需要恢复");
        return true;
    }
    
    // 读取保存的序列号
    uint64_t saved_seq = 0;
    if (fscanf(fp, "%lu", &saved_seq) != 1) {
        fclose(fp);
        LOG_WARN("wal_recovery: 关闭标志文件格式错误，可能需要恢复");
        return true;
    }
    fclose(fp);
    
    // 获取当前 WAL 序列号
    uint64_t current_seq = wal_get_current_sequence();
    
    LOG_DEBUG("wal_recovery: 关闭标志文件存在, saved_seq=%lu, current_seq=%lu", 
              saved_seq, current_seq);
    
    // 如果当前序列号 > 保存的序列号，说明有新的操作未完成
    if (current_seq > saved_seq) {
        LOG_INFO("wal_recovery: 检测到未完成的操作 (current_seq=%lu > saved_seq=%lu)，需要恢复", 
                 current_seq, saved_seq);
        return true;
    }
    
    // 正常关闭，删除标志文件
    if (unlink(SHUTDOWN_FLAG_FILE) == 0) {
        LOG_DEBUG("wal_recovery: 正常关闭，已删除关闭标志文件");
    }
    
    LOG_INFO("wal_recovery: 正常关闭，无需恢复");
    return false;
}

// 标记正常关闭
void wal_mark_clean_shutdown(void) {
    // 确保数据目录存在
    FILE *fp = fopen(SHUTDOWN_FLAG_FILE, "w");
    if (!fp) {
        LOG_WARN("wal_recovery: 无法创建关闭标志文件: %s", SHUTDOWN_FLAG_FILE);
        return;
    }
    
    // 获取当前序列号并写入
    uint64_t current_seq = wal_get_current_sequence();
    if (fprintf(fp, "%lu\n", current_seq) < 0) {
        LOG_WARN("wal_recovery: 写入关闭标志文件失败");
        fclose(fp);
        return;
    }
    
    // 立即刷新到磁盘
    fflush(fp);
    fsync(fileno(fp));
    fclose(fp);
    
    LOG_INFO("wal_recovery: 已标记正常关闭，序列号: %lu", current_seq);
}

