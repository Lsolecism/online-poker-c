//
// Created by yiyu on 2025/12/28.
//
// WebSocket 协议处理模块实现

#include "websocket_handler.h"

#include <stdio.h>

#include "../core/connection.h"
#include "../utils/log.h"
#include "../utils/config.h"
#include "../service/auth_service.h"
#include "buffer.h"
#include <openssl/sha.h>
#include <openssl/evp.h>
#include <openssl/bio.h>
#include <openssl/buffer.h>
#include <string.h>
#include <stdlib.h>
#include <strings.h>

// 辅助函数：从 HTTP 请求中查找头部
static const char* find_header(const HttpRequest *req, const char *name) {
    if (!req || !name) return NULL;
    for (int i = 0; i < req->header_count; i++) {
        if (req->headers[i][0] && strcasecmp(req->headers[i][0], name) == 0) {
            return req->headers[i][1];
        }
    }
    return NULL;
}

// ==================== 工具函数 ====================

int websocket_generate_accept(const char *key, char *accept, size_t accept_size) {
    if (!key || !accept || accept_size < 29) {
        return -1;
    }

    // WebSocket magic string
    const char *magic = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    char combined[256];
    int len = snprintf(combined, sizeof(combined), "%s%s", key, magic);
    if (len < 0 || len >= (int)sizeof(combined)) {
        return -1;
    }

    // SHA1哈希
    unsigned char hash[SHA_DIGEST_LENGTH];
    SHA1((unsigned char*)combined, len, hash);

    // 使用 OpenSSL 的 BIO 进行 Base64 编码
    BIO *bio, *b64;
    BUF_MEM *buffer_ptr;

    b64 = BIO_new(BIO_f_base64());
    if (!b64) {
        LOG_ERROR("websocket_generate_accept: 创建BIO失败");
        return -1;
    }

    bio = BIO_new(BIO_s_mem());
    if (!bio) {
        BIO_free_all(b64);
        LOG_ERROR("websocket_generate_accept: 创建BIO失败");
        return -1;
    }

    bio = BIO_push(b64, bio);

    // 不添加换行符
    BIO_set_flags(bio, BIO_FLAGS_BASE64_NO_NL);

    // 写入哈希值
    if (BIO_write(bio, hash, SHA_DIGEST_LENGTH) != SHA_DIGEST_LENGTH) {
        BIO_free_all(bio);
        LOG_ERROR("websocket_generate_accept: 写入BIO失败");
        return -1;
    }

    // 刷新BIO
    if (BIO_flush(bio) != 1) {
        BIO_free_all(bio);
        LOG_ERROR("websocket_generate_accept: 刷新BIO失败");
        return -1;
    }

    // 获取编码后的数据
    BIO_get_mem_ptr(bio, &buffer_ptr);
    if (buffer_ptr->length >= accept_size) {
        BIO_free_all(bio);
        LOG_ERROR("websocket_generate_accept: 缓冲区太小");
        return -1;
    }

    memcpy(accept, buffer_ptr->data, buffer_ptr->length);
    accept[buffer_ptr->length] = '\0';

    BIO_free_all(bio);

    LOG_DEBUG("websocket_generate_accept: key=%s, accept=%s", key, accept);
    return 0;
}

// ==================== 升级处理 ====================

bool websocket_is_upgrade_request(const HttpRequest *req) {
    if (!req) return false;
    
    const char *upgrade = find_header(req, "Upgrade");
    return (upgrade && strcasecmp(upgrade, "websocket") == 0);
}

int websocket_handle_upgrade(Connection *conn, const HttpRequest *req, 
                             uint64_t *uid, uint64_t *room_id) {
    if (!conn || !req || !uid || !room_id) {
        return -1;
    }

    // 检查是否是WebSocket升级请求
    if (!websocket_is_upgrade_request(req)) {
        return 0;  // 不是WebSocket请求
    }

    const char *ws_key = find_header(req, "Sec-WebSocket-Key");
    const char *ws_version = find_header(req, "Sec-WebSocket-Version");

    if (!ws_key || !ws_version) {
        LOG_ERROR("WebSocket升级请求缺少必要头部");
        return -1;
    }

    // 从Authorization头部或URL查询参数获取token
    const char *auth = find_header(req, "Authorization");
    char token[512] = {0};
    *uid = 0;
    
    // 优先从Authorization头部获取token
    if (auth && strncmp(auth, "Bearer ", 7) == 0) {
        strncpy(token, auth + 7, sizeof(token) - 1);
        token[sizeof(token) - 1] = '\0';
    } else if (req->url) {
        // 从URL查询参数获取token（格式：?room_id=4&token=xxx）
        const char *token_str = strstr(req->url, "token=");
        if (token_str) {
            token_str += 6;  // 跳过 "token="
            const char *token_end = strchr(token_str, '&');
            if (token_end) {
                size_t token_len = token_end - token_str;
                if (token_len < sizeof(token)) {
                    strncpy(token, token_str, token_len);
                    token[token_len] = '\0';
                }
            } else {
                // token是最后一个参数
                strncpy(token, token_str, sizeof(token) - 1);
                token[sizeof(token) - 1] = '\0';
            }
        }
    }
    
    if (token[0] == '\0') {
        LOG_ERROR("WebSocket升级: 缺少token（Authorization头部或URL参数）");
        return -1;
    }
    
    // 验证token获取uid
    if (auth_service_verify_token(token, uid) != 0) {
        LOG_ERROR("WebSocket升级: token验证失败");
        return -1;
    }

    // 从URL查询参数获取room_id（简化处理）
    *room_id = 0;
    if (req->url) {
        const char *room_id_str = strstr(req->url, "room_id=");
        if (room_id_str) {
            *room_id = strtoull(room_id_str + 8, NULL, 10);
        }
    }

    if (*room_id == 0) {
        LOG_ERROR("WebSocket升级: 缺少room_id参数");
        return -1;
    }

    // 生成WebSocket Accept密钥
    char accept_key[128];
    if (websocket_generate_accept(ws_key, accept_key, sizeof(accept_key)) != 0) {
        LOG_ERROR("WebSocket升级: 生成Accept密钥失败");
        return -1;
    }

    // 发送升级响应
    char response[512];
    int resp_len = snprintf(response, sizeof(response),
        "HTTP/1.1 101 Switching Protocols\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Accept: %s\r\n"
        "\r\n", accept_key);

    if (resp_len < 0 || resp_len >= (int)sizeof(response)) {
        LOG_ERROR("WebSocket升级: 构建响应失败");
        return -1;
    }

    // 写入响应到写缓冲区
    if (buffer_append(&conn->write_buffer, response, resp_len) != 0) {
        LOG_ERROR("WebSocket升级: 写入响应失败");
        return -1;
    }

    // 切换到WebSocket模式
    conn->type = CONN_TYPE_WEBSOCKET;
    conn->uid = *uid;
    conn->room_id = *room_id;
    conn->ws_read_pos = 0;
    conn->ws_read_size = 0;
    conn->ws_write_pos = 0;
    conn->ws_write_size = 0;

    // 从HTTP缓冲区迁移数据到WebSocket缓冲区（如果有）
    size_t remaining = buffer_readable_size(&conn->read_buffer);
    if (remaining > 0 && remaining < sizeof(conn->ws_read_buf)) {
        buffer_read(&conn->read_buffer, conn->ws_read_buf, remaining);
        conn->ws_read_size = remaining;
    }

    LOG_INFO("WebSocket升级成功: uid=%lu, room_id=%lu, fd=%d", *uid, *room_id, conn->fd);
    return 1;  // 返回1表示已处理WebSocket升级
}

// ==================== 帧构建（发送） ====================

int websocket_build_text_frame(uint8_t *buf, size_t buf_size, 
                               const char *payload, size_t payload_len) {
    if (!buf || !payload || buf_size < 2) {
        return -1;
    }

    // 计算需要的帧头大小
    size_t header_size = 2;  // 基础帧头：2字节
    if (payload_len >= 126) {
        if (payload_len > CONFIG_WS_MAX_PAYLOAD_LENGTH) {
            // 不支持超长帧（64位长度）
            LOG_ERROR("WebSocket: 消息太长，不支持（超过%d字节）", CONFIG_WS_MAX_PAYLOAD_LENGTH);
            return -1;
        }
        header_size = 4;  // 需要2字节扩展长度字段
    }

    // 检查缓冲区空间（需要帧头+数据）
    if (buf_size < header_size + payload_len) {
        LOG_ERROR("WebSocket: 缓冲区空间不足，需要%zu字节，可用%zu字节", 
                  header_size + payload_len, buf_size);
        return -1;
    }

    // 构建WebSocket帧头
    buf[0] = 0x81;  // FIN=1, Opcode=1(文本帧)
    
    if (payload_len < 126) {
        // 短帧：长度直接编码在第二个字节
        buf[1] = (uint8_t)payload_len;  // 不mask
        memcpy(buf + 2, payload, payload_len);
        return 2 + payload_len;
    } else {
        // 中等长度帧：使用2字节扩展长度字段
        buf[1] = 126;  // 表示使用2字节扩展长度，不mask
        // 长度以大端序存储
        buf[2] = (payload_len >> 8) & 0xFF;
        buf[3] = payload_len & 0xFF;
        memcpy(buf + 4, payload, payload_len);
        return 4 + payload_len;
    }
}

int websocket_build_close_frame(uint8_t *buf, size_t buf_size, uint16_t code) {
    if (!buf || buf_size < 2) {
        return -1;
    }

    // 关闭帧：基础2字节 + 可选的关闭码（2字节）
    size_t frame_len = 2;
    if (code != 0) {
        if (buf_size < 4) {
            return -1;
        }
        frame_len = 4;
        // 关闭码以大端序存储
        buf[2] = (code >> 8) & 0xFF;
        buf[3] = code & 0xFF;
    }

    buf[0] = 0x88;  // FIN=1, Opcode=8(关闭帧)
    buf[1] = (code != 0) ? 2 : 0;  // payload长度

    return (int)frame_len;
}

int websocket_build_pong_frame(uint8_t *buf, size_t buf_size, 
                               const char *payload, size_t payload_len) {
    if (!buf || buf_size < 2) {
        return -1;
    }

    // Pong帧：基础2字节 + payload（可选）
    if (payload && payload_len > 0) {
        if (buf_size < 2 + payload_len || payload_len >= 126) {
            LOG_ERROR("WebSocket: Pong帧payload太长");
            return -1;
        }
        buf[0] = 0x8A;  // FIN=1, Opcode=10(Pong帧)
        buf[1] = (uint8_t)payload_len;
        memcpy(buf + 2, payload, payload_len);
        return 2 + payload_len;
    } else {
        buf[0] = 0x8A;  // FIN=1, Opcode=10(Pong帧)
        buf[1] = 0;  // 无payload
        return 2;
    }
}

// ==================== 帧解析（接收） ====================

int websocket_parse_frame(const uint8_t *data, size_t data_len, 
                         WebSocketFrame *frame, size_t *consumed) {
    if (!data || !frame || !consumed || data_len < 2) {
        return 1;  // 数据不完整
    }

    memset(frame, 0, sizeof(WebSocketFrame));
    *consumed = 0;

    // 解析帧头
    uint8_t first_byte = data[0];
    uint8_t second_byte = data[1];

    frame->fin = (first_byte & 0x80) != 0;
    uint8_t opcode = first_byte & 0x0F;
    frame->masked = (second_byte & 0x80) != 0;
    uint8_t payload_len_byte = second_byte & 0x7F;

    size_t frame_len = 2;  // 基础帧头长度

    // 解析payload长度
    uint64_t payload_len = payload_len_byte;
    if (payload_len_byte == 126) {
        if (data_len < 4) {
            return 1;  // 数据不完整
        }
        payload_len = ((uint64_t)data[2] << 8) | data[3];
        frame_len = 4;
    } else if (payload_len_byte == 127) {
        // 不支持超长帧（64位长度）
        LOG_ERROR("WebSocket: 不支持超长帧（64位长度）");
        return -1;
    }

    // 解析masking key（如果存在）
    uint8_t *mask = NULL;
    if (frame->masked) {
        if (data_len < frame_len + 4) {
            return 1;  // 数据不完整
        }
        mask = (uint8_t*)(data + frame_len);
        frame_len += 4;
    }

    // 检查是否有完整的payload
    size_t total_frame_len = frame_len + payload_len;
    if (data_len < total_frame_len) {
        return 1;  // 数据不完整
    }

    // 解析opcode
    switch (opcode) {
        case 0x1:
            frame->type = WS_FRAME_TEXT;
            break;
        case 0x2:
            frame->type = WS_FRAME_BINARY;
            break;
        case 0x8:
            frame->type = WS_FRAME_CLOSE;
            break;
        case 0x9:
            frame->type = WS_FRAME_PING;
            break;
        case 0xA:
            frame->type = WS_FRAME_PONG;
            break;
        default:
            LOG_ERROR("WebSocket: 未知的opcode: 0x%02X", opcode);
            return -1;
    }

    frame->payload_len = payload_len;

    // 提取payload
    if (payload_len > 0) {
        frame->payload = (char*)malloc(payload_len + 1);
        if (!frame->payload) {
            LOG_ERROR("WebSocket: 分配payload内存失败");
            return -1;
        }

        const uint8_t *payload_data = data + frame_len;

        // 解mask（如果存在）
        if (frame->masked && mask) {
            for (size_t i = 0; i < payload_len; i++) {
                frame->payload[i] = payload_data[i] ^ mask[i % 4];
            }
        } else {
            memcpy(frame->payload, payload_data, payload_len);
        }

        frame->payload[payload_len] = '\0';  // 添加字符串结束符
    } else {
        frame->payload = NULL;
    }

    *consumed = total_frame_len;
    return 0;  // 成功解析
}

void websocket_free_frame(WebSocketFrame *frame) {
    if (!frame) return;
    
    if (frame->payload) {
        free(frame->payload);
        frame->payload = NULL;
    }
    
    memset(frame, 0, sizeof(WebSocketFrame));
}


