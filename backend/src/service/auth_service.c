//
// Created by yiyu on 2025/12/19.
//

#include "auth_service.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "user_service.h"
#include "../storage/user_store.h"
#include "../utils/encrypt.h"
#include "../utils/log.h"
#include "../utils/token.h"
#include "../utils/wal.h"

int auth_service_login(const char *email, const char *password,
    char *token, size_t token_size, uint64_t *uid,
    uint64_t expires_in_sec) {
    // 1. 参数验证
    if (!email || !password || !token || token_size < 512 || !uid) {
        LOG_ERROR("auth_service_login: 无效的参数");
        return -1;
    }

    // 2. 通过email查找用户ID
    uint64_t user_id = 0;
    if (user_store_get_by_email(email, &user_id) != 0) {
        LOG_ERROR("auth_service_login: 用户不存在，email=%s", email);
        return -1;
    }

    // 3. 获取用户信息
    User user = {0};
    if (user_store_get(user_id, &user) != 0) {
        LOG_ERROR("auth_service_login: 无法获取用户数据，uid=%lu", user_id);
        return -1;
    }

    // 4. 检查用户是否被删除
    if (user.is_deleted) {
        LOG_ERROR("auth_service_login: 用户已被删除，uid=%lu", user_id);
        return -1;
    }

    // 5. 验证密码
    LOG_DEBUG("auth_service_login: 开始验证密码, uid=%lu, stored_hash_len=%zu, stored_hash=%s", 
              user_id, strlen(user.passwd_hash), user.passwd_hash);
    if (!verify_password(password, user.passwd_hash)) {
        LOG_ERROR("auth_service_login: 密码错误，uid=%lu, stored_hash_len=%zu", 
                  user_id, strlen(user.passwd_hash));
        return -1;
    }
    LOG_DEBUG("auth_service_login: 密码验证成功, uid=%lu", user_id);

    // 6. 生成JWT token
    uint64_t actual_expires = (expires_in_sec == 0) ? JWT_DEFAULT_EXPIRES_IN_SEC : expires_in_sec;
    if (jwt_generate(token, token_size, user_id, actual_expires) != 0) {
        LOG_ERROR("auth_service_login: token生成失败，uid=%lu", user_id);
        return -1;
    }

    // 7. 更新用户在线状态和最后登录时间
    user.is_online = true;
    user.last_login_at = time(NULL);
    user.updated_at = time(NULL);

    // 写入WAL并更新用户数据
    char json_data[1024];
    snprintf(json_data, sizeof(json_data),
    "{\"uid\":%lu,\"is_online\":true,\"last_login_at\":%lu}",
    user_id, user.last_login_at);

    uint64_t seq = wal_write(WAL_OP_UPDATE_USER, json_data, strlen(json_data));
    if (seq == 0) {
    LOG_ERROR("auth_service_login: WAL写入失败，uid=%lu", user_id);
    // 注意：这里WAL失败但token已生成，可以记录警告但继续
    } else {
    // 异步写入用户数据（通过user_service_update_is_online，然后手动更新last_login_at）
    // 或者直接使用user_store_write（如果不需要WAL双重记录）
    user_service_update_is_online(user_id, true);

    // 手动更新last_login_at（如果user_service没有专门的函数）
    // 这里简化处理：直接写入文件（因为WAL已经记录了）
    user_store_write(&user);
    }

    // 8. 返回用户ID
    *uid = user_id;

    LOG_INFO("auth_service_login: 用户登录成功，uid=%lu, email=%s", user_id, email);
    return 0;
}

// 用户登出（更新用户在线状态，JWT token由客户端删除）
int auth_service_logout(uint64_t uid) {
    if (uid == 0) {
        LOG_ERROR("auth_service_logout: 无效的uid参数");
        return -1;
    }

    // 更新用户在线状态为false
    if (user_service_update_is_online(uid, false) != 0) {
        LOG_ERROR("auth_service_logout: 更新用户在线状态失败，uid=%lu", uid);
        return -1;
    }

    LOG_INFO("auth_service_logout: 用户登出成功，uid=%lu", uid);
    return 0;
}

// 验证JWT token并获取用户ID
int auth_service_verify_token(const char *token, uint64_t *uid) {
    if (!token || !uid) {
        LOG_ERROR("auth_service_verify_token: 无效的参数");
        return -1;
    }

    TokenPayload payload;
    if (jwt_verify(token, &payload) != 0) {
        LOG_DEBUG("auth_service_verify_token: Token验证失败");
        return -1;
    }

    // 验证用户是否存在且未被删除
    User user = {0};
    if (user_store_get(payload.uid, &user) != 0) {
        LOG_DEBUG("auth_service_verify_token: 用户不存在，uid=%lu", payload.uid);
        return -1;
    }

    if (user.is_deleted) {
        LOG_DEBUG("auth_service_verify_token: 用户已被删除，uid=%lu", payload.uid);
        return -1;
    }

    *uid = payload.uid;
    LOG_DEBUG("auth_service_verify_token: Token验证成功，uid=%lu", payload.uid);
    return 0;
}

// 验证JWT token并自动刷新（如果即将过期）
int auth_service_verify_token_with_refresh(const char *token, uint64_t *uid,
                                            char *new_token, size_t new_token_size,
                                            bool *token_refreshed) {
    if (!token || !uid) {
        LOG_ERROR("auth_service_verify_token_with_refresh: 无效的参数");
        return -1;
    }

    // 使用增强的验证函数，获取剩余时间信息
    TokenPayload payload;
    if (jwt_verify_with_remaining(token, &payload) != 0) {
        LOG_DEBUG("auth_service_verify_token_with_refresh: Token验证失败");
        return -1;
    }

    // 验证用户是否存在且未被删除
    User user = {0};
    if (user_store_get(payload.uid, &user) != 0) {
        LOG_DEBUG("auth_service_verify_token_with_refresh: 用户不存在，uid=%lu", payload.uid);
        return -1;
    }

    if (user.is_deleted) {
        LOG_DEBUG("auth_service_verify_token_with_refresh: 用户已被删除，uid=%lu", payload.uid);
        return -1;
    }

    *uid = payload.uid;

    // 初始化输出参数
    if (token_refreshed) {
        *token_refreshed = false;
    }

    // 如果token即将过期，且提供了新token缓冲区，则自动刷新
    if (payload.expires_soon && new_token && new_token_size >= 512) {
        if (jwt_generate(new_token, new_token_size, payload.uid, 0) == 0) {
            if (token_refreshed) {
                *token_refreshed = true;
            }
            LOG_INFO("auth_service_verify_token_with_refresh: Token已自动刷新, uid=%lu, remaining=%lu秒", 
                     payload.uid, payload.remaining_sec);
        } else {
            LOG_WARN("auth_service_verify_token_with_refresh: Token刷新失败, uid=%lu", payload.uid);
        }
    }

    LOG_DEBUG("auth_service_verify_token_with_refresh: Token验证成功, uid=%lu, remaining=%lu秒, expires_soon=%d", 
              payload.uid, payload.remaining_sec, payload.expires_soon);
    return 0;
}

// 刷新JWT token（生成新的token）
int auth_service_refresh_token(const char *old_token, uint64_t uid,
                                char *token, size_t token_size,
                                uint64_t expires_in_sec) {
    if (!token || token_size < 512) {
        LOG_ERROR("auth_service_refresh_token: 无效的参数");
        return -1;
    }

    // 如果提供了旧token，验证它
    if (old_token) {
        uint64_t old_uid = 0;
        if (auth_service_verify_token(old_token, &old_uid) != 0) {
            LOG_ERROR("auth_service_refresh_token: 旧token验证失败");
            return -1;
        }

        // 如果提供了uid，检查是否匹配
        if (uid != 0 && old_uid != uid) {
            LOG_ERROR("auth_service_refresh_token: Token中的uid与提供的uid不匹配");
            return -1;
        }

        uid = old_uid;  // 使用token中的uid
    } else {
        // 如果没有提供旧token，必须提供uid
        if (uid == 0) {
            LOG_ERROR("auth_service_refresh_token: 必须提供old_token或uid");
            return -1;
        }

        // 验证用户是否存在且未被删除
        User user = {0};
        if (user_store_get(uid, &user) != 0 || user.is_deleted) {
            LOG_ERROR("auth_service_refresh_token: 用户不存在或已被删除，uid=%lu", uid);
            return -1;
        }
    }

    // 生成新token
    uint64_t actual_expires = (expires_in_sec == 0) ? JWT_DEFAULT_EXPIRES_IN_SEC : expires_in_sec;
    if (jwt_generate(token, token_size, uid, actual_expires) != 0) {
        LOG_ERROR("auth_service_refresh_token: Token生成失败，uid=%lu", uid);
        return -1;
    }

    LOG_INFO("auth_service_refresh_token: Token刷新成功，uid=%lu", uid);
    return 0;
}

// 从HTTP请求中提取JWT token（从Authorization header）
int auth_service_get_token_from_request(HttpRequest *req, char *token, size_t token_size) {
    if (!req || !token || token_size < 512) {
        LOG_ERROR("auth_service_get_token_from_request: 无效的参数");
        return -1;
    }

    // 查找 Authorization header
    for (int i = 0; i < req->header_count; i++) {
        if (req->headers[i][0] && req->headers[i][1]) {
            // 不区分大小写比较
            if (strcasecmp(req->headers[i][0], "Authorization") == 0) {
                const char *auth_value = req->headers[i][1];
                
                // 格式应该是 "Bearer <token>"
                const char *bearer_prefix = "Bearer ";
                size_t bearer_len = strlen(bearer_prefix);
                
                if (strncmp(auth_value, bearer_prefix, bearer_len) == 0) {
                    const char *token_start = auth_value + bearer_len;
                    size_t token_len = strlen(token_start);
                    
                    if (token_len == 0) {
                        LOG_DEBUG("auth_service_get_token_from_request: Token为空");
                        return -1;
                    }
                    
                    if (token_len >= token_size) {
                        LOG_ERROR("auth_service_get_token_from_request: Token太长");
                        return -1;
                    }
                    
                    strncpy(token, token_start, token_size - 1);
                    token[token_size - 1] = '\0';
                    
                    LOG_DEBUG("auth_service_get_token_from_request: 成功提取token");
                    return 0;
                } else {
                    LOG_DEBUG("auth_service_get_token_from_request: Authorization格式错误（缺少Bearer前缀）");
                    return -1;
                }
            }
        }
    }

    LOG_DEBUG("auth_service_get_token_from_request: 未找到Authorization header");
    return -1;
}

// 从HTTP请求中提取用户ID（先提取token，再验证token）
uint64_t auth_service_get_uid_from_request(HttpRequest *req) {
    if (!req) {
        return 0;
    }

    char token[512] = {0};
    if (auth_service_get_token_from_request(req, token, sizeof(token)) != 0) {
        return 0;
    }

    uint64_t uid = 0;
    if (auth_service_verify_token(token, &uid) != 0) {
        return 0;
    }

    return uid;
}

// 检查HTTP请求是否包含有效的认证token
bool auth_service_is_authenticated(HttpRequest *req, uint64_t *uid) {
    if (!req) {
        return false;
    }

    char token[512] = {0};
    if (auth_service_get_token_from_request(req, token, sizeof(token)) != 0) {
        return false;
    }

    uint64_t extracted_uid = 0;
    if (auth_service_verify_token(token, &extracted_uid) != 0) {
        return false;
    }

    if (uid) {
        *uid = extracted_uid;
    }

    return true;
}
