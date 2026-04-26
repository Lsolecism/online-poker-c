//
// Created by yiyu on 2025/12/16.
//

#include "epoll_handler.h"
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include "../utils/log.h"

// 初始化epoll处理器（使用LT模式）
int epoll_handler_init(EpollHandler *handler, int max_events, bool use_et_mode) {
    if (!handler || max_events <= 0) {
        LOG_ERROR("epoll_handler_init: 无效的参数");
        return -1;
    }

    // 创建epoll文件描述符
    int epfd = epoll_create1(EPOLL_CLOEXEC);
    if (epfd < 0) {
        LOG_ERROR("epoll_handler_init: 创建epoll失败，error: %s", strerror(errno));
        return -1;
    }

    // 分配事件数组
    struct epoll_event *events = (struct epoll_event*)malloc(sizeof(struct epoll_event) * max_events);
    if (!events) {
        LOG_ERROR("epoll_handler_init: 分配事件数组失败");
        close(epfd);
        return -1;
    }

    handler->epfd = epfd;
    handler->events = events;
    handler->max_events = max_events;
    handler->use_et_mode = false;  // 强制使用LT模式

    // LOG_INFO("epoll_handler初始化成功: epfd=%d, max_events=%d, mode=LT",
    //          epfd, max_events);

    return 0;
}

// 销毁epoll处理器
void epoll_handler_destroy(EpollHandler *handler) {
    if (!handler) return;

    if (handler->events) {
        free(handler->events);
        handler->events = NULL;
    }

    if (handler->epfd >= 0) {
        close(handler->epfd);
        handler->epfd = -1;
    }

    handler->max_events = 0;
    handler->use_et_mode = false;  // LT模式
}

// 添加文件描述符到epoll
int epoll_handler_add(EpollHandler *handler, int fd, uint32_t events, void *user_data) {
    if (!handler || fd < 0) {
        LOG_ERROR("epoll_handler_add: 无效的参数");
        return -1;
    }

    struct epoll_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.events = events;
    // 使用LT模式（默认模式，不需要添加EPOLLET标志）

    // 注意：epoll_data 是 union，只能使用其中一个字段
    // 我们使用 ptr 来存储 user_data，这样更灵活
    ev.data.ptr = user_data;

    if (epoll_ctl(handler->epfd, EPOLL_CTL_ADD, fd, &ev) < 0) {
        LOG_ERROR("epoll_handler_add: 添加fd到epoll失败，fd=%d, error: %s", fd, strerror(errno));
        return -1;
    }

    // LOG_DEBUG("epoll_handler_add: 成功添加fd=%d到epoll, events=0x%x", fd, ev.events);
    return 0;
}

// 修改epoll中的文件描述符事件
int epoll_handler_modify(EpollHandler *handler, int fd, uint32_t events, void *user_data) {
    if (!handler || fd < 0) {
        LOG_ERROR("epoll_handler_modify: 无效的参数");
        return -1;
    }

    struct epoll_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.events = events;
    // 使用LT模式（默认模式，不需要添加EPOLLET标志）

    // 注意：epoll_data 是 union，只能使用其中一个字段
    // 我们使用 ptr 来存储 user_data，这样更灵活
    ev.data.ptr = user_data;

    if (epoll_ctl(handler->epfd, EPOLL_CTL_MOD, fd, &ev) < 0) {
        LOG_ERROR("epoll_handler_modify: 修改fd事件失败，fd=%d, error: %s", fd, strerror(errno));
        return -1;
    }

    // LOG_DEBUG("epoll_handler_modify: 成功修改fd=%d的事件, events=0x%x", fd, ev.events);
    return 0;
}

// 从epoll中删除文件描述符
int epoll_handler_delete(EpollHandler *handler, int fd) {
    if (!handler || fd < 0) {
        LOG_ERROR("epoll_handler_delete: 无效的参数");
        return -1;
    }

    // EPOLL_CTL_DEL时event参数可以忽略（但某些系统可能要求非NULL）
    struct epoll_event ev;
    if (epoll_ctl(handler->epfd, EPOLL_CTL_DEL, fd, &ev) < 0) {
        // 如果fd已经被关闭或不存在，这是正常的，不记录错误
        if (errno != ENOENT && errno != EBADF) {
            LOG_ERROR("epoll_handler_delete: 删除fd失败，fd=%d, error: %s", fd, strerror(errno));
            return -1;
        }
    }

    // LOG_DEBUG("epoll_handler_delete: 成功从epoll删除fd=%d", fd);
    return 0;
}

// 等待事件
int epoll_handler_wait(EpollHandler *handler, int timeout, EpollEventCallback callback) {
    if (!handler || !callback) {
        LOG_ERROR("epoll_handler_wait: 无效的参数");
        return -1;
    }

    // 调用epoll_wait
    int nfds = epoll_wait(handler->epfd, handler->events, handler->max_events, timeout);
    
    if (nfds < 0) {
        if (errno == EINTR) {
            // 被信号中断，这是正常的，返回0
            return 0;
        }
        LOG_ERROR("epoll_handler_wait: epoll_wait失败，error: %s", strerror(errno));
        return -1;
    }

    if (nfds == 0) {
        // 超时，没有事件
        return 0;
    }

    // LOG_DEBUG("epoll_handler_wait: 收到 %d 个事件", nfds);

    // 处理所有就绪的事件
    int processed = 0;
    for (int i = 0; i < nfds; i++) {
        struct epoll_event *ev = &handler->events[i];
        uint32_t events = ev->events;
        void *user_data = ev->data.ptr;
        
        // 获取 fd：从 user_data（Connection结构）中获取
        // 对于监听 socket，user_data 是 NULL，传递 -1，callback 会处理
        int fd = -1;
        if (user_data) {
            // user_data 是 Connection*，Connection 结构的第一个字段是 fd
            typedef struct { int fd; } Connection;
            Connection *conn = (Connection *)user_data;
            fd = conn->fd;
        }

        // LOG_DEBUG("epoll_handler_wait: 处理事件 fd=%d, events=0x%x", fd, events);

        // 检查错误事件（优先处理）
        if (events & (EPOLLERR | EPOLLHUP)) {
            // LOG_DEBUG("epoll_handler_wait: fd=%d发生错误或挂起事件", fd);
            if (callback(fd, events, user_data) < 0) {
                processed++;
                continue;
            }
            processed++;
            continue;
        }
        
        // 单独处理EPOLLRDHUP（对端关闭连接）
        if (events & EPOLLRDHUP) {
            if (callback(fd, events, user_data) < 0) {
                processed++;
                continue;
            }
        }

        // 处理可读事件和可写事件
        if (events & (EPOLLIN | EPOLLOUT)) {
            if (callback(fd, events, user_data) < 0) {
                processed++;
                continue;
            }
        }

        processed++;
    }

    return processed;
}

// 获取epoll文件描述符
int epoll_handler_get_fd(const EpollHandler *handler) {
    if (!handler) {
        return -1;
    }
    return handler->epfd;
}
