//
// Created by yiyu on 2025/12/15.
//
//密码加密（SHA256）

#include "encrypt.h"
#include <openssl/evp.h>
#include <openssl/err.h>
#include <string.h>

#include "log.h"

// 将二进制数据转换为十六进制字符串
static void bin_to_hex(const unsigned char *bin, size_t bin_len, char *hex) {
    const char hex_chars[] = "0123456789abcdef";
    for (size_t i = 0; i < bin_len; i++) {
        hex[i * 2] = hex_chars[(bin[i] >> 4) & 0x0F];
        hex[i * 2 + 1] = hex_chars[bin[i] & 0x0F];
    }
    hex[bin_len * 2] = '\0';
}

// 将十六进制字符串转换为二进制数据
static int hex_to_bin(const char *hex, unsigned char *bin, size_t bin_len) {
    if (strlen(hex) != bin_len * 2) {
        return -1;
    }

    for (size_t i = 0; i < bin_len; i++) {
        char c1 = hex[i * 2];
        char c2 = hex[i * 2 + 1];

        unsigned char b1, b2;

        if (c1 >= '0' && c1 <= '9') {
            b1 = c1 - '0';
        } else if (c1 >= 'a' && c1 <= 'f') {
            b1 = c1 - 'a' + 10;
        } else if (c1 >= 'A' && c1 <= 'F') {
            b1 = c1 - 'A' + 10;
        } else {
            return -1;
        }

        if (c2 >= '0' && c2 <= '9') {
            b2 = c2 - '0';
        } else if (c2 >= 'a' && c2 <= 'f') {
            b2 = c2 - 'a' + 10;
        } else if (c2 >= 'A' && c2 <= 'F') {
            b2 = c2 - 'A' + 10;
        } else {
            return -1;
        }

        bin[i] = (b1 << 4) | b2;
    }

    return 0;
}

// 密码哈希（SHA256）使用 OpenSSL 3.0 EVP API
int encrypt_password(const char *password, char *hash_output) {
    if (!password || !hash_output) {
        LOG_ERROR("给原来的密码加密的时候出错了");
        return -1;
    }

    EVP_MD_CTX *mdctx = NULL;
    const EVP_MD *md = NULL;
    unsigned char hash[32];  // SHA256 输出 32 字节
    unsigned int hash_len = 0;
    int result = -1;

    // 获取 SHA-256 摘要算法
    md = EVP_get_digestbyname("SHA256");
    if (md == NULL) {
        return -1;
    }

    // 创建并初始化摘要上下文
    mdctx = EVP_MD_CTX_new();
    if (mdctx == NULL) {
        return -1;
    }

    // 初始化摘要操作
    if (EVP_DigestInit_ex(mdctx, md, NULL) != 1) {
        goto cleanup;
    }

    // 更新摘要数据（输入密码）
    if (EVP_DigestUpdate(mdctx, password, strlen(password)) != 1) {
        goto cleanup;
    }

    // 完成摘要计算
    if (EVP_DigestFinal_ex(mdctx, hash, &hash_len) != 1) {
        goto cleanup;
    }

    // 转换为十六进制字符串（32 字节 -> 64 字符）
    bin_to_hex(hash, hash_len, hash_output);
    result = 0;

cleanup:
    // 清理资源
    if (mdctx != NULL) {
        EVP_MD_CTX_free(mdctx);
    }

    return result;
}

// 验证密码
bool verify_password(const char *password, const char *hash) {
    if (!password || !hash) {
        return false;
    }

    // 计算输入密码的哈希
    char computed_hash[65];  // 64 字符 + '\0'
    if (encrypt_password(password, computed_hash) != 0) {
        return false;
    }

    // 比较哈希值（使用常量时间比较，避免时序攻击）
    size_t hash_len = strlen(hash);
    size_t computed_len = strlen(computed_hash);
    if (hash_len != 64 || computed_len != 64) {
        LOG_DEBUG("verify_password: 哈希长度不匹配, stored_len=%zu, computed_len=%zu", 
                  hash_len, computed_len);
        return false;
    }

    // 简单的常量时间比较（虽然不是完美的，但对大多数场景足够）
    unsigned char result = 0;
    for (int i = 0; i < 64; i++) {
        result |= (hash[i] ^ computed_hash[i]);
    }

    return result == 0;
}