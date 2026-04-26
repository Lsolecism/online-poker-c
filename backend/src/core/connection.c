//
// Created by yiyu on 2025/12/15.
//

#include "connection.h"
#include "../utils/log.h"
#include "../utils/config.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

// 初始化连接
int connection_init(Connection *conn, int fd) {
    if (!conn || fd < 0) {
        LOG_ERROR("connection_init: 无效的参数");
        return -1;
    }

    memset(conn, 0, sizeof(Connection));
    
    conn->fd = fd;
    conn->type = CONN_TYPE_HTTP;  // 默认是HTTP连接
    conn->state = CONN_STATE_READY;
    conn->created_at = time(NULL);
    conn->last_active_time = time(NULL);
    conn->user_data = NULL;
    conn->uid = 0;
    conn->room_id = 0;

    // 初始化读缓冲区
    if (buffer_init(&conn->read_buffer, CONFIG_BUFFER_CONNECTION_READ) != 0) {
        LOG_ERROR("connection_init: 初始化读缓冲区失败，fd=%d", fd);
        return -1;
    }

    // 初始化写缓冲区
    if (buffer_init(&conn->write_buffer, CONFIG_BUFFER_CONNECTION_WRITE) != 0) {
        LOG_ERROR("connection_init: 初始化写缓冲区失败，fd=%d", fd);
        buffer_destroy(&conn->read_buffer);
        return -1;
    }

    // 初始化HTTP读取器
    http_reader_init(&conn->reader);

    // LOG_DEBUG("connection_init: 连接初始化成功，fd=%d", fd);
    return 0;
}

// 销毁连接（释放资源，但不关闭fd）
void connection_destroy(Connection *conn) {
    if (!conn) return;

    // 销毁缓冲区
    buffer_destroy(&conn->read_buffer);
    buffer_destroy(&conn->write_buffer);

    // 清理用户数据（如果需要）
    if (conn->user_data) {
        // 注意：这里不free user_data，因为可能由外部管理
        conn->user_data = NULL;
    }

    conn->state = CONN_STATE_CLOSED;
    LOG_DEBUG("connection_destroy: 连接资源已释放，fd=%d", conn->fd);
}

// 关闭连接（关闭fd并清理资源）
void connection_close(Connection *conn) {
    if (!conn) return;

    if (conn->fd >= 0) {
        close(conn->fd);
        conn->fd = -1;
    }

    connection_destroy(conn);
    LOG_DEBUG("connection_close: 连接已关闭");
}

// 更新最后活跃时间
void connection_update_active_time(Connection *conn) {
    if (conn) {
        conn->last_active_time = time(NULL);
    }
}

// 检查连接是否超时
bool connection_is_timeout(const Connection *conn, time_t timeout_seconds) {
    if (!conn || conn->state == CONN_STATE_CLOSED) {
        return true;
    }

    time_t now = time(NULL);
    time_t elapsed = now - conn->last_active_time;
    
    return elapsed > timeout_seconds;
}
