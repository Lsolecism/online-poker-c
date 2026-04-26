//
// Created by yiyu on 2025/12/15.
//
//密码加密（SHA256）
#ifndef PUKER_ENCRYPT_H
#define PUKER_ENCRYPT_H

#include <stdbool.h>

// 密码哈希（SHA256）
// 将明文密码转换为 SHA256 哈希（64字节的十六进制字符串）
// password: 明文密码
// hash_output: 输出缓冲区（至少 65 字节，用于存储 64 字节哈希 + '\0'）
// 返回 0 表示成功，-1 表示失败
int encrypt_password(const char *password, char *hash_output);

// 验证密码
// password: 明文密码
// hash: 存储的密码哈希（64字节的十六进制字符串）
// 返回 true 表示密码匹配，false 表示不匹配
bool verify_password(const char *password, const char *hash);

#endif //PUKER_ENCRYPT_H
