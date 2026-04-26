//
// Created by yiyu on 2025/12/16.
//
/*功能：

    封装epoll系统调用

    管理事件注册、修改、删除

    使用水平触发(LT)模式

    事件回调机制*/

#ifndef PUKER_EPOLL_HANDLER_H
#define PUKER_EPOLL_HANDLER_H

#include <stdint.h>
#include <stdbool.h>
#include <sys/epoll.h>

// epoll事件类型
typedef enum {
    EPOLL_EVENT_READ = EPOLLIN,        // 可读事件
    EPOLL_EVENT_WRITE = EPOLLOUT,      // 可写事件
    EPOLL_EVENT_RDHUP = EPOLLRDHUP,    // 对端关闭连接
    EPOLL_EVENT_ONESHOT = EPOLLONESHOT // 一次性事件
} EpollEventType;

// epoll处理器结构
typedef struct {
    int epfd;                          // epoll文件描述符
    struct epoll_event *events;        // 事件数组
    int max_events;                    // 最大事件数
    bool use_et_mode;                  // 保留字段（已废弃，始终为false，使用LT模式）
} EpollHandler;

// 事件回调函数类型
// fd: 文件描述符
// events: 触发的事件类型（EPOLLIN/EPOLLOUT等）
// user_data: 用户数据指针（通常是Connection结构）
// 返回0表示成功，-1表示错误（会关闭连接）
typedef int (*EpollEventCallback)(int fd, uint32_t events, void *user_data);

// 初始化epoll处理器（使用LT模式）
// handler: epoll处理器指针（需要调用者分配）
// max_events: 最大事件数（通常为1024或更大）
// use_et_mode: 保留参数（已废弃，始终使用LT模式）
// 返回0表示成功，-1表示失败
int epoll_handler_init(EpollHandler *handler, int max_events, bool use_et_mode);

// 销毁epoll处理器
// handler: epoll处理器指针
void epoll_handler_destroy(EpollHandler *handler);

// 添加文件描述符到epoll（LT模式）
// handler: epoll处理器指针
// fd: 文件描述符
// events: 事件类型（EPOLLIN | EPOLLOUT等，使用LT模式）
// user_data: 用户数据指针（通常指向Connection结构）
// 返回0表示成功，-1表示失败
int epoll_handler_add(EpollHandler *handler, int fd, uint32_t events, void *user_data);

// 修改epoll中的文件描述符事件
// handler: epoll处理器指针
// fd: 文件描述符
// events: 新的事件类型
// user_data: 用户数据指针（可以为NULL，表示不修改）
// 返回0表示成功，-1表示失败
int epoll_handler_modify(EpollHandler *handler, int fd, uint32_t events, void *user_data);

// 从epoll中删除文件描述符
// handler: epoll处理器指针
// fd: 文件描述符
// 返回0表示成功，-1表示失败
int epoll_handler_delete(EpollHandler *handler, int fd);

// 等待事件（epoll_wait的封装）
// handler: epoll处理器指针
// timeout: 超时时间（毫秒），-1表示阻塞等待，0表示非阻塞
// callback: 事件回调函数
// 返回就绪的事件数，-1表示错误，0表示超时
int epoll_handler_wait(EpollHandler *handler, int timeout, EpollEventCallback callback);

// 获取epoll文件描述符（用于需要直接操作epoll的场景）
// handler: epoll处理器指针
// 返回epfd
int epoll_handler_get_fd(const EpollHandler *handler);

#endif //PUKER_EPOLL_HANDLER_H
