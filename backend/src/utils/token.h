//
// Created by yiyu on 2025/12/19.
//

#ifndef PUKER_TOKEN_H
#define PUKER_TOKEN_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

// JWT配置
#define JWT_SECRET_KEY "x2w3AaFmJoWFtzdEhwEywSTaW4s4eMdsIpa0b9n21HvGZNwkfWbcYu0KQhaZ2mmNce2UlM4bMc4kOFTuPd7XhA=="  // 密钥（建议从配置文件读取）
#define JWT_DEFAULT_EXPIRES_IN_SEC 7200  // 默认2小时过期（7200秒）

// Token载荷结构（从JWT中解析）
typedef struct {
    uint64_t uid;              // 用户ID
    uint64_t iat;              // 签发时间（Issued At）
    uint64_t exp;              // 过期时间（Expiration Time）
    uint64_t remaining_sec;    // 剩余秒数（由 jwt_verify_with_remaining 填充）
    bool expires_soon;          // 是否即将过期（剩余时间 < 20%）
} TokenPayload;

// 生成JWT Token
// token: 输出参数，生成的JWT token字符串（建议至少512字节）
// token_size: token缓冲区大小
// uid: 用户ID
// expires_in_sec: 过期时间（秒），0表示使用默认值
// 返回0表示成功，-1表示失败
int jwt_generate(char *token, size_t token_size, uint64_t uid, uint64_t expires_in_sec);

// 解析并验证JWT Token
// token: JWT token字符串
// payload: 输出参数，解析出的token信息
// 返回0表示有效，-1表示token格式错误、签名无效或已过期
int jwt_verify(const char *token, TokenPayload *payload);

// 从Token中提取UID（便捷函数）
// token: JWT token字符串
// uid: 输出参数，用户ID
// 返回0表示成功，-1表示失败
int jwt_get_uid(const char *token, uint64_t *uid);

// 解析并验证JWT Token，同时计算剩余时间和是否即将过期
// token: JWT token字符串
// payload: 输出参数，解析出的token信息（包含剩余时间等信息）
// 返回0表示有效，-1表示token格式错误、签名无效或已过期
int jwt_verify_with_remaining(const char *token, TokenPayload *payload);
#endif //PUKER_TOKEN_H