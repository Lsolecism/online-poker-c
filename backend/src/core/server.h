//
// Created by yiyu on 2025/12/15.
//
// 用来处理epoll主循环，accept连接

#ifndef PUKER_SERVER_H
#define PUKER_SERVER_H

#include <stdint.h>
#include <stdbool.h>
#include <time.h>

// 服务器配置
typedef struct {
    const char *host;                 // 监听地址（NULL表示INADDR_ANY）
    uint16_t port;                    // 监听端口
    int max_connections;              // 最大连接数
    int epoll_max_events;             // epoll最大事件数
    bool use_et_mode;                 // 保留字段（已废弃，始终使用LT模式）
    int thread_pool_size;             // 线程池大小（0表示不使用线程池）
    time_t connection_timeout;        // 连接超时时间（秒）
} ServerConfig;

// 服务器结构
typedef struct {
    int listen_fd;                    // 监听socket文件描述符
    ServerConfig config;               // 服务器配置
    bool running;                      // 服务器运行状态
} Server;

// 初始化服务器
// server: 服务器指针（需要调用者分配）
// config: 服务器配置
// 返回0表示成功，-1表示失败
int server_init(Server *server, const ServerConfig *config);

// 启动服务器（阻塞运行，直到调用server_stop）
// server: 服务器指针
// 返回0表示正常退出，-1表示错误
int server_run(Server *server);

// 停止服务器
// server: 服务器指针
void server_stop(Server *server);

// 销毁服务器（释放资源）
// server: 服务器指针
void server_destroy(Server *server);


// 游戏消息发送（WebSocket）
// 向指定房间内的所有玩家发送消息（除了sender_uid）
// room_id: 房间ID
// sender_uid: 发送者UID（不发送给发送者自己）
// json_data: JSON格式的消息数据
// 返回0表示成功，-1表示失败
int server_send_game_message(uint64_t room_id, uint64_t sender_uid, const char *json_data);

// 向指定用户发送游戏消息（WebSocket）
// uid: 目标用户ID
// json_data: JSON格式的消息数据
// 返回0表示成功，-1表示失败
int server_send_game_message_to_user(uint64_t uid, const char *json_data);

#endif //PUKER_SERVER_H
