//
// Created by yiyu on 2025/12/15.
//
// 连接管理（TCP连接层，不包含业务状态）
// Connection负责管理TCP连接的技术细节：
// - socket文件描述符
// - 数据缓冲区（处理TCP流式数据的分片和组装）
// - HTTP请求提取状态机
// - 连接生命周期管理（超时检测等）
// 
// 注意：Connection不存储业务状态（如用户认证信息），
// 因为HTTP是无状态的，每个请求都应该从token中解析用户信息。

#ifndef PUKER_CONNECTION_H
#define PUKER_CONNECTION_H

#include <stdint.h>
#include <stdbool.h>
#include <time.h>
#include "../network/buffer.h"
#include "../network/http_reader.h"
#include "../utils/config.h"

// 连接类型
typedef enum {
    CONN_TYPE_HTTP,      // HTTP连接（普通API，响应后关闭）
    CONN_TYPE_WEBSOCKET  // WebSocket连接（游戏实时通信，保持长连接）
} ConnectionType;

// 连接状态
typedef enum {
    CONN_STATE_CONNECTING,    // 连接中
    CONN_STATE_READY,         // 就绪（已建立连接）
    CONN_STATE_CLOSING,       // 正在关闭
    CONN_STATE_CLOSED         // 已关闭
} ConnectionState;

// 连接结构（每个TCP连接对应一个Connection）
// 注意：HTTP是无状态的，Connection只管理TCP连接的技术细节，不存储业务状态
typedef struct {
    int fd;                          // socket文件描述符
    
    ConnectionType type;             // 连接类型（HTTP或WebSocket）
    ConnectionState state;           // 连接状态
    
    // TCP层必需：缓冲区（处理流式数据的分片和组装）
    Buffer read_buffer;              // 读缓冲区（从socket接收的原始字节流）
    Buffer write_buffer;             // 写缓冲区（要发送给客户端的字节流）
    
    // HTTP层必需：请求提取器（从字节流中提取完整HTTP请求）
    HttpReader reader;               // HTTP请求读取状态机
    
    // WebSocket层（简化版，固定大小缓冲区）
    char ws_read_buf[CONFIG_WS_READ_BUF_SIZE];          // WebSocket读缓冲区
    size_t ws_read_pos;              // WebSocket读位置
    size_t ws_read_size;             // WebSocket读数据大小
    
    char ws_write_buf[CONFIG_WS_WRITE_BUF_SIZE];        // WebSocket写缓冲区（增大以容纳连续多帧）
    size_t ws_write_pos;             // WebSocket写位置
    size_t ws_write_size;             // WebSocket写数据大小
    
    // 游戏相关（仅WebSocket连接时使用）
    uint64_t uid;                    // 用户ID（仅WebSocket时使用）
    uint64_t room_id;                // 房间ID（仅WebSocket时使用）
    
    // 连接生命周期管理
    time_t created_at;              // 连接创建时间
    time_t last_active_time;         // 最后活跃时间（用于超时检测和清理僵尸连接）
    
    // 可选：用户自定义数据指针（可用于存储临时上下文，但不应该存储业务状态）
    void *user_data;
} Connection;

// 初始化连接
// conn: 连接指针（需要调用者分配）
// fd: socket文件描述符
// 返回0表示成功，-1表示失败
int connection_init(Connection *conn, int fd);

// 销毁连接（释放资源，但不关闭fd）
// conn: 连接指针
void connection_destroy(Connection *conn);

// 关闭连接（关闭fd并清理资源）
// conn: 连接指针
void connection_close(Connection *conn);

// 更新最后活跃时间
// conn: 连接指针
void connection_update_active_time(Connection *conn);

// 检查连接是否超时
// conn: 连接指针
// timeout_seconds: 超时时间（秒）
// 返回true表示超时，false表示未超时
bool connection_is_timeout(const Connection *conn, time_t timeout_seconds);

#endif //PUKER_CONNECTION_H
