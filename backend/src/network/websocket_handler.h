//
// Created by yiyu on 2025/12/28.
//
// WebSocket 协议处理模块
// 负责 WebSocket 协议的升级、帧构建和解析
// 类似于 http_handler 和 http_reader 的职责

#ifndef PUKER_WEBSOCKET_HANDLER_H
#define PUKER_WEBSOCKET_HANDLER_H

#include "../core/connection.h"
#include "http_handler.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

// WebSocket 帧类型
typedef enum {
    WS_FRAME_TEXT = 0x1,      // 文本帧
    WS_FRAME_BINARY = 0x2,    // 二进制帧
    WS_FRAME_CLOSE = 0x8,     // 关闭帧
    WS_FRAME_PING = 0x9,      // Ping 帧
    WS_FRAME_PONG = 0xA       // Pong 帧
} WebSocketFrameType;

// WebSocket 解析结果
typedef struct {
    WebSocketFrameType type;   // 帧类型
    bool fin;                  // FIN 标志
    bool masked;               // 是否被 mask
    uint64_t payload_len;      // payload 长度
    char *payload;             // payload 数据（需要调用者释放，使用 websocket_free_frame）
} WebSocketFrame;

// ==================== 升级处理 ====================

// 检查是否是 WebSocket 升级请求
// req: HTTP 请求
// 返回 true 表示是 WebSocket 升级请求
bool websocket_is_upgrade_request(const HttpRequest *req);

// 处理 WebSocket 升级请求
// conn: 连接对象
// req: HTTP 请求
// uid: 输出参数，返回解析出的用户ID（从 Authorization header）
// room_id: 输出参数，返回解析出的房间ID（从 URL 查询参数）
// 返回 0 表示不是 WebSocket 请求，1 表示升级成功，-1 表示升级失败
// 注意：升级成功后会修改 conn 的状态，并写入升级响应到 conn->write_buffer
int websocket_handle_upgrade(Connection *conn, const HttpRequest *req, 
                             uint64_t *uid, uint64_t *room_id);

// ==================== 帧构建（发送） ====================

// 构建 WebSocket 文本帧
// buf: 输出缓冲区
// buf_size: 缓冲区大小
// payload: 要发送的数据
// payload_len: 数据长度
// 返回实际写入的字节数，-1 表示失败（缓冲区不足或数据太长）
int websocket_build_text_frame(uint8_t *buf, size_t buf_size, 
                               const char *payload, size_t payload_len);

// 构建 WebSocket 关闭帧
// buf: 输出缓冲区
// buf_size: 缓冲区大小
// code: 关闭码（可选，0 表示无关闭码）
// 返回实际写入的字节数，-1 表示失败
int websocket_build_close_frame(uint8_t *buf, size_t buf_size, uint16_t code);

// 构建 WebSocket Pong 帧（响应 Ping）
// buf: 输出缓冲区
// buf_size: 缓冲区大小
// payload: Ping 帧的 payload（可选，可以为 NULL）
// payload_len: payload 长度（如果 payload 为 NULL，则为 0）
// 返回实际写入的字节数，-1 表示失败
int websocket_build_pong_frame(uint8_t *buf, size_t buf_size, 
                               const char *payload, size_t payload_len);

// ==================== 帧解析（接收） ====================

// 从缓冲区解析 WebSocket 帧
// data: 输入数据
// data_len: 数据长度
// frame: 输出参数，解析出的帧信息（需要调用 websocket_free_frame 释放）
// consumed: 输出参数，实际消耗的字节数
// 返回 0 表示成功解析完整帧，-1 表示解析失败（协议错误），1 表示数据不完整需要更多数据
int websocket_parse_frame(const uint8_t *data, size_t data_len, 
                         WebSocketFrame *frame, size_t *consumed);

// 释放 WebSocket 帧（释放 payload 内存）
// frame: 要释放的帧
void websocket_free_frame(WebSocketFrame *frame);

// ==================== 工具函数 ====================

// 生成 WebSocket Accept 密钥（用于升级握手）
// key: 客户端发送的 Sec-WebSocket-Key
// accept: 输出缓冲区（至少 29 字节）
// accept_size: 缓冲区大小
// 返回 0 表示成功，-1 表示失败
int websocket_generate_accept(const char *key, char *accept, size_t accept_size);

#endif // PUKER_WEBSOCKET_HANDLER_H







