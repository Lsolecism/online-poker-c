//
// Created by yiyu on 2025/12/19.
//

#ifndef PUKER_AUTH_SERVICE_H
#define PUKER_AUTH_SERVICE_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "../network/http_handler.h"

// ==================== 认证相关接口 ====================

// 用户登录（验证用户名和密码，生成JWT token）
// username: 邮箱
// password: 明文密码
// token: 输出参数，生成的JWT token（至少512字节）
// token_size: token缓冲区大小
// uid: 输出参数，用户ID
// expires_in_sec: token过期时间（秒），0表示使用默认值（2小时）
// 返回0表示成功，-1表示失败（用户名或密码错误）
int auth_service_login(const char *email, const char *password,
                       char *token, size_t token_size, uint64_t *uid,
                       uint64_t expires_in_sec);

// 用户登出（更新用户在线状态，JWT token由客户端删除）
// uid: 用户ID
// 返回0表示成功，-1表示失败
int auth_service_logout(uint64_t uid);

// 验证JWT token并获取用户ID
// token: JWT token字符串
// uid: 输出参数，用户ID
// 返回0表示token有效，-1表示token无效或已过期
int auth_service_verify_token(const char *token, uint64_t *uid);

// 验证JWT token并自动刷新（如果即将过期）
// token: JWT token字符串
// uid: 输出参数，用户ID
// new_token: 输出参数，如果token即将过期，这里会生成新token（可为NULL）
// new_token_size: new_token缓冲区大小
// token_refreshed: 输出参数，指示是否生成了新token（可为NULL）
// 返回0表示token有效，-1表示token无效或已过期
int auth_service_verify_token_with_refresh(const char *token, uint64_t *uid,
                                            char *new_token, size_t new_token_size,
                                            bool *token_refreshed);

// 刷新JWT token（生成新的token）
// old_token: 旧的token（可选，用于验证用户身份）
// uid: 用户ID（如果old_token为NULL，则必须提供）
// token: 输出参数，新的JWT token
// token_size: token缓冲区大小
// expires_in_sec: 新的过期时间（秒），0表示使用默认值
// 返回0表示成功，-1表示失败
int auth_service_refresh_token(const char *old_token, uint64_t uid,
                                char *token, size_t token_size,
                                uint64_t expires_in_sec);

// ==================== HTTP请求相关接口 ====================

// 从HTTP请求中提取JWT token（从Authorization header）
// 格式: "Authorization: Bearer <token>"
// req: HTTP请求对象
// token: 输出参数，提取的token字符串（建议至少512字节）
// token_size: token缓冲区大小
// 返回0表示成功提取，-1表示未找到token
int auth_service_get_token_from_request(HttpRequest *req, char *token, size_t token_size);

// 从HTTP请求中提取用户ID（先提取token，再验证token）
// req: HTTP请求对象
// 返回用户ID，0表示未找到或token无效
uint64_t auth_service_get_uid_from_request(HttpRequest *req);

// 检查HTTP请求是否包含有效的认证token
// req: HTTP请求对象
// uid: 输出参数，用户ID（如果token有效）
// 返回true表示token有效，false表示token无效或不存在
bool auth_service_is_authenticated(HttpRequest *req, uint64_t *uid);

#endif //PUKER_AUTH_SERVICE_H