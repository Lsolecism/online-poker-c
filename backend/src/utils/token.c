//
// Created by yiyu on 2025/12/19.
//

#include "token.h"
#include "log.h"
#include <openssl/evp.h>
#include <openssl/err.h>
#include <string.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <stdbool.h>

// Base64编码表（URL安全，不使用+/和=填充）
static const char base64_chars[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

// Base64编码（URL安全版本，去掉填充）
static int base64_encode_urlsafe(const unsigned char *input, size_t input_len, char *output, size_t output_size) {
    size_t output_len = 0;
    for (size_t i = 0; i < input_len; i += 3) {
        if (output_len + 4 >= output_size) {
            return -1;
        }

        unsigned char byte1 = input[i];
        unsigned char byte2 = (i + 1 < input_len) ? input[i + 1] : 0;
        unsigned char byte3 = (i + 2 < input_len) ? input[i + 2] : 0;

        output[output_len++] = base64_chars[byte1 >> 2];
        output[output_len++] = base64_chars[((byte1 & 0x03) << 4) | (byte2 >> 4)];

        if (i + 1 < input_len) {
            output[output_len++] = base64_chars[((byte2 & 0x0F) << 2) | (byte3 >> 6)];
        }

        if (i + 2 < input_len) {
            output[output_len++] = base64_chars[byte3 & 0x3F];
        }
    }

    output[output_len] = '\0';
    return 0;
}

// Base64解码（URL安全版本）
static int base64_decode_urlsafe(const char *input, unsigned char *output, size_t *output_len) {
    if (!input) {
        return -1;
    }

    // Base64解码表（懒加载初始化）
    static unsigned char base64_lookup[256];
    static bool lookup_initialized = false;

    if (!lookup_initialized) {
        memset(base64_lookup, 0, sizeof(base64_lookup));
        for (int i = 0; i < 26; i++) base64_lookup['A' + i] = i;
        for (int i = 0; i < 26; i++) base64_lookup['a' + i] = i + 26;
        for (int i = 0; i < 10; i++) base64_lookup['0' + i] = i + 52;
        base64_lookup['-'] = 62;
        base64_lookup['_'] = 63;
        lookup_initialized = true;
    }

    size_t input_len = strlen(input);
    size_t len = 0;

    // Base64解码：每4个字符解码为3个字节
    for (size_t i = 0; i < input_len; i += 4) {
        if (len + 3 >= *output_len) {
            return -1;
        }

        unsigned char c1 = base64_lookup[(unsigned char)input[i]];
        unsigned char c2 = (i + 1 < input_len) ? base64_lookup[(unsigned char)input[i + 1]] : 0;
        unsigned char c3 = (i + 2 < input_len) ? base64_lookup[(unsigned char)input[i + 2]] : 0;
        unsigned char c4 = (i + 3 < input_len) ? base64_lookup[(unsigned char)input[i + 3]] : 0;

        output[len++] = (c1 << 2) | (c2 >> 4);
        if (i + 2 < input_len) {
            output[len++] = ((c2 & 0x0F) << 4) | (c3 >> 2);
        }
        if (i + 3 < input_len) {
            output[len++] = ((c3 & 0x03) << 6) | c4;
        }
    }

    *output_len = len;
    return 0;
}

// 计算HMAC-SHA256（使用OpenSSL 3.0兼容的EVP API）
static int hmac_sha256(const unsigned char *data, size_t data_len,
                       const unsigned char *key, size_t key_len,
                       unsigned char *output) {
    EVP_MD_CTX *mdctx = NULL;
    EVP_PKEY *pkey = NULL;
    const EVP_MD *md = NULL;
    size_t output_len = 32;
    int result = -1;

    // 获取SHA256摘要算法
    md = EVP_get_digestbyname("SHA256");
    if (!md) {
        LOG_ERROR("hmac_sha256: 获取SHA256算法失败");
        return -1;
    }

    // 从密钥创建EVP_PKEY（HMAC密钥）
    pkey = EVP_PKEY_new_mac_key(EVP_PKEY_HMAC, NULL, key, (int)key_len);
    if (!pkey) {
        LOG_ERROR("hmac_sha256: 创建PKEY失败");
        return -1;
    }

    // 创建摘要上下文
    mdctx = EVP_MD_CTX_new();
    if (!mdctx) {
        LOG_ERROR("hmac_sha256: 创建MD_CTX失败");
        goto cleanup;
    }

    // 初始化签名操作（HMAC通过DigestSign实现）
    if (EVP_DigestSignInit(mdctx, NULL, md, NULL, pkey) != 1) {
        LOG_ERROR("hmac_sha256: DigestSignInit失败");
        goto cleanup;
    }

    // 更新数据
    if (EVP_DigestSignUpdate(mdctx, data, data_len) != 1) {
        LOG_ERROR("hmac_sha256: DigestSignUpdate失败");
        goto cleanup;
    }

    // 完成签名（获取HMAC结果）
    if (EVP_DigestSignFinal(mdctx, output, &output_len) != 1) {
        LOG_ERROR("hmac_sha256: DigestSignFinal失败");
        goto cleanup;
    }

    if (output_len != 32) {
        LOG_ERROR("hmac_sha256: 输出长度不正确, expected=32, got=%zu", output_len);
        goto cleanup;
    }

    result = 0;

cleanup:
    if (mdctx) {
        EVP_MD_CTX_free(mdctx);
    }
    if (pkey) {
        EVP_PKEY_free(pkey);
    }

    return result;
}

// 简单的JSON解析：提取uint64值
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

    // 检查解析是否成功（endptr应该指向非数字字符）
    if (endptr == pos) {
        return -1;
    }

    return 0;
}

// 生成JWT Token
int jwt_generate(char *token, size_t token_size, uint64_t uid, uint64_t expires_in_sec) {
    if (!token || token_size < 256 || uid == 0) {
        LOG_ERROR("jwt_generate: 无效参数");
        return -1;
    }

    if (expires_in_sec == 0) {
        expires_in_sec = JWT_DEFAULT_EXPIRES_IN_SEC;
    }

    uint64_t now = (uint64_t)time(NULL);
    uint64_t exp = now + expires_in_sec;

    // 1. 构建Header（固定值，表示使用HS256算法）
    const char *header_json = "{\"alg\":\"HS256\",\"typ\":\"JWT\"}";
    char header_base64[128];
    if (base64_encode_urlsafe((unsigned char*)header_json, strlen(header_json),
                              header_base64, sizeof(header_base64)) != 0) {
        LOG_ERROR("jwt_generate: Header编码失败");
        return -1;
    }

    // 2. 构建Payload（包含uid、签发时间、过期时间）
    char payload_json[256];
    int payload_len = snprintf(payload_json, sizeof(payload_json),
                               "{\"uid\":%lu,\"iat\":%lu,\"exp\":%lu}",
                               uid, now, exp);
    if (payload_len < 0 || payload_len >= (int)sizeof(payload_json)) {
        LOG_ERROR("jwt_generate: Payload构建失败");
        return -1;
    }

    char payload_base64[256];
    if (base64_encode_urlsafe((unsigned char*)payload_json, payload_len,
                              payload_base64, sizeof(payload_base64)) != 0) {
        LOG_ERROR("jwt_generate: Payload编码失败");
        return -1;
    }

    // 3. 计算签名：HMAC-SHA256(header.payload, secret)
    char message[512];
    int message_len = snprintf(message, sizeof(message), "%s.%s",
                               header_base64, payload_base64);
    if (message_len < 0 || message_len >= (int)sizeof(message)) {
        LOG_ERROR("jwt_generate: 消息构建失败");
        return -1;
    }

    unsigned char signature[32];
    if (hmac_sha256((unsigned char*)message, message_len,
                    (unsigned char*)JWT_SECRET_KEY, strlen(JWT_SECRET_KEY),
                    signature) != 0) {
        LOG_ERROR("jwt_generate: 签名计算失败");
        return -1;
    }

    char signature_base64[128];
    if (base64_encode_urlsafe(signature, 32, signature_base64, sizeof(signature_base64)) != 0) {
        LOG_ERROR("jwt_generate: 签名编码失败");
        return -1;
    }

    // 4. 组合最终token：header.payload.signature
    int token_len = snprintf(token, token_size, "%s.%s.%s",
                             header_base64, payload_base64, signature_base64);
    if (token_len < 0 || token_len >= (int)token_size) {
        LOG_ERROR("jwt_generate: Token构建失败");
        return -1;
    }

    LOG_DEBUG("jwt_generate: Token生成成功, uid=%lu, exp=%lu", uid, exp);
    return 0;
}

// 解析并验证JWT Token
int jwt_verify(const char *token, TokenPayload *payload) {
    if (!token || !payload) {
        return -1;
    }

    // 1. 分割token（应该有三部分：header.payload.signature）
    char token_copy[1024];
    if (strlen(token) >= sizeof(token_copy)) {
        LOG_DEBUG("jwt_verify: Token太长");
        return -1;
    }
    strncpy(token_copy, token, sizeof(token_copy) - 1);
    token_copy[sizeof(token_copy) - 1] = '\0';

    char *header_base64 = token_copy;
    char *payload_base64 = strchr(header_base64, '.');
    if (!payload_base64) {
        LOG_DEBUG("jwt_verify: Token格式错误（缺少分隔符）");
        return -1;
    }
    *payload_base64++ = '\0';

    char *signature_base64 = strchr(payload_base64, '.');
    if (!signature_base64) {
        LOG_DEBUG("jwt_verify: Token格式错误（缺少签名）");
        return -1;
    }
    *signature_base64++ = '\0';

    // 2. 验证签名
    char message[512];
    int message_len = snprintf(message, sizeof(message), "%s.%s",
                               header_base64, payload_base64);
    if (message_len < 0 || message_len >= (int)sizeof(message)) {
        return -1;
    }

    // 重新计算签名
    unsigned char expected_signature[32];
    if (hmac_sha256((unsigned char*)message, message_len,
                    (unsigned char*)JWT_SECRET_KEY, strlen(JWT_SECRET_KEY),
                    expected_signature) != 0) {
        LOG_ERROR("jwt_verify: 签名计算失败");
        return -1;
    }

    char expected_signature_base64[128];
    if (base64_encode_urlsafe(expected_signature, 32,
                              expected_signature_base64, sizeof(expected_signature_base64)) != 0) {
        return -1;
    }

    // ========== 关键：使用常量时间比较签名（防止时序攻击） ==========
    size_t sig_len = strlen(signature_base64);
    size_t expected_sig_len = strlen(expected_signature_base64);

    // 首先检查长度
    if (sig_len != expected_sig_len) {
        LOG_DEBUG("jwt_verify: 签名长度不匹配");
        return -1;
    }

    // 常量时间比较（防止时序攻击）
    unsigned char diff = 0;
    for (size_t i = 0; i < sig_len; i++) {
        diff |= (signature_base64[i] ^ expected_signature_base64[i]);
    }

    if (diff != 0) {
        LOG_DEBUG("jwt_verify: 签名验证失败");
        return -1;
    }
    // ===========================================================

    // 3. 解码Payload
    unsigned char payload_json[512];
    size_t payload_json_len = sizeof(payload_json);
    if (base64_decode_urlsafe(payload_base64, payload_json, &payload_json_len) != 0) {
        LOG_DEBUG("jwt_verify: Payload解码失败");
        return -1;
    }
    payload_json[payload_json_len] = '\0';

    // 4. 解析Payload中的字段
    if (parse_json_uint64((char*)payload_json, "uid", &payload->uid) != 0 ||
        parse_json_uint64((char*)payload_json, "iat", &payload->iat) != 0 ||
        parse_json_uint64((char*)payload_json, "exp", &payload->exp) != 0) {
        LOG_DEBUG("jwt_verify: Payload解析失败");
        return -1;
    }

    // 5. 检查过期时间
    uint64_t now = (uint64_t)time(NULL);
    if (now > payload->exp) {
        LOG_DEBUG("jwt_verify: Token已过期, exp=%lu, now=%lu", payload->exp, now);
        return -1;
    }

    LOG_DEBUG("jwt_verify: Token验证成功, uid=%lu", payload->uid);
    return 0;
}

// 从Token中提取UID（便捷函数）
int jwt_get_uid(const char *token, uint64_t *uid) {
    if (!token || !uid) {
        return -1;
    }

    TokenPayload payload;
    if (jwt_verify(token, &payload) != 0) {
        return -1;
    }

    *uid = payload.uid;
    return 0;
}

// 解析并验证JWT Token，同时计算剩余时间和是否即将过期
int jwt_verify_with_remaining(const char *token, TokenPayload *payload) {
    if (!token || !payload) {
        return -1;
    }

    // 先调用原有的验证函数
    if (jwt_verify(token, payload) != 0) {
        return -1;
    }

    // 计算剩余时间和是否即将过期
    uint64_t now = (uint64_t)time(NULL);
    if (payload->exp > now) {
        payload->remaining_sec = payload->exp - now;
        
        // 计算总生命周期
        uint64_t total_lifetime = payload->exp - payload->iat;
        
        // 如果剩余时间 < 20% 的总生命周期，则认为即将过期
        // 或者剩余时间 < 15分钟（900秒），也认为即将过期
        payload->expires_soon = (payload->remaining_sec < total_lifetime / 5) || 
                                (payload->remaining_sec < 900);
    } else {
        payload->remaining_sec = 0;
        payload->expires_soon = true;
    }

    LOG_DEBUG("jwt_verify_with_remaining: Token验证成功, uid=%lu, remaining=%lu秒, expires_soon=%d", 
              payload->uid, payload->remaining_sec, payload->expires_soon);
    return 0;
}