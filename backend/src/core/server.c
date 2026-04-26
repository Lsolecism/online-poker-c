//
// Created by yiyu on 2025/12/15.
//

#include "server.h"
#include "connection.h"
#include "thread_pool.h"
#include "../network/epoll_handler.h"
#include "../network/http_handler.h"
#include "../network/http_reader.h"
#include "../network/websocket_handler.h"
#include "../router/router.h"
#include "../service/game_service.h"
#include "../service/room_service.h"
#include "../storage/room_store.h"
#include "../utils/log.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <signal.h>
#include <pthread.h>
#include <stdio.h>

// 请求处理包装结构（用于线程池传递数据）
typedef struct {
    Connection *conn;
    char *request_str;
    size_t request_len;
} RequestTask;

// 连接管理（使用简单的数组，实际可以使用哈希表等）
#define MAX_CONNECTIONS 10000
static Connection *g_connections[MAX_CONNECTIONS] = {0};
static pthread_mutex_t g_connections_mutex = PTHREAD_MUTEX_INITIALIZER;

// 服务器全局变量
static Server *g_server = NULL;
static EpollHandler *g_epoll_handler = NULL;
static ThreadPool *g_thread_pool = NULL;

static const char* find_header(const HttpRequest *req, const char *name) {
    if (!req || !name) return NULL;
    for (int i = 0; i < req->header_count; i++) {
        if (req->headers[i][0] && strcasecmp(req->headers[i][0], name) == 0) {
            return req->headers[i][1];
        }
    }
    return NULL;
}

// 游戏连接管理器（UID -> Connection映射，仅WebSocket连接）
#define MAX_GAME_USERS 10000
static Connection *g_game_connections[MAX_GAME_USERS] = {0};
static pthread_rwlock_t g_game_connections_rwlock = PTHREAD_RWLOCK_INITIALIZER;

// 注册游戏连接
static int game_connection_register(uint64_t uid, Connection *conn) {
    if (uid == 0 || !conn || uid >= MAX_GAME_USERS) {
        return -1;
    }

    pthread_rwlock_wrlock(&g_game_connections_rwlock);

    // 如果之前有连接，先清理
    if (g_game_connections[uid]) {
        Connection *old_conn = g_game_connections[uid];
        old_conn->uid = 0;
        old_conn->room_id = 0;
    }

    // 注册新连接
    g_game_connections[uid] = conn;
    conn->uid = uid;

    pthread_rwlock_unlock(&g_game_connections_rwlock);

    LOG_INFO("游戏连接注册成功: uid=%lu, fd=%d", uid, conn->fd);
    return 0;
}

// 取消注册游戏连接
static void game_connection_unregister(uint64_t uid) {
    if (uid == 0 || uid >= MAX_GAME_USERS) {
        return;
    }

    uint64_t room_id = 0;
    pthread_rwlock_wrlock(&g_game_connections_rwlock);
    if (g_game_connections[uid]) {
        Connection *conn = g_game_connections[uid];
        room_id = conn->room_id;  // 保存房间ID，用于后续清理
        conn->uid = 0;
        conn->room_id = 0;
        g_game_connections[uid] = NULL;
    }
    pthread_rwlock_unlock(&g_game_connections_rwlock);
    
    // 如果玩家在房间中，通知游戏服务处理玩家断开（标记为离线，但不从房间移除）
    if (room_id > 0) {
        LOG_INFO("WebSocket断开，标记玩家离线: uid=%lu, room_id=%lu", uid, room_id);
        // 通知游戏服务处理玩家断开（标记为离线，如果轮到该玩家自动跳过）
        game_service_on_player_disconnect(room_id, uid);
        // 注意：不从房间中移除玩家，允许玩家重新连接后继续游戏
    }
}

// 获取游戏连接
static Connection* game_connection_get(uint64_t uid) {
    if (uid == 0 || uid >= MAX_GAME_USERS) {
        return NULL;
    }

    pthread_rwlock_rdlock(&g_game_connections_rwlock);
    Connection *conn = g_game_connections[uid];
    pthread_rwlock_unlock(&g_game_connections_rwlock);

    return conn;
}

// WebSocket 升级处理已移至 websocket_handler 模块

// 函数声明
int websocket_send_text_internal(Connection *conn, const char *json_data);
static int handle_websocket_write(Connection *conn);

// 获取连接（线程安全）
static Connection* get_connection(int fd) {
    if (fd < 0 || fd >= MAX_CONNECTIONS) {
        return NULL;
    }
    pthread_mutex_lock(&g_connections_mutex);
    Connection *conn = g_connections[fd];
    pthread_mutex_unlock(&g_connections_mutex);
    return conn;
}

// 添加连接（线程安全）
static int add_connection(int fd, Connection *conn) {
    if (fd < 0 || fd >= MAX_CONNECTIONS) {
        return -1;
    }
    pthread_mutex_lock(&g_connections_mutex);
    g_connections[fd] = conn;
    pthread_mutex_unlock(&g_connections_mutex);
    return 0;
}

// 删除连接（线程安全）
static void remove_connection(int fd) {
    if (fd < 0 || fd >= MAX_CONNECTIONS) {
        return;
    }
    pthread_mutex_lock(&g_connections_mutex);
    g_connections[fd] = NULL;
    pthread_mutex_unlock(&g_connections_mutex);
}

// 设置socket为非阻塞模式
static int set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) {
        return -1;
    }
    if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        return -1;
    }
    return 0;
}

// 创建监听socket
static int create_listen_socket(const char *host, uint16_t port) {
    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        LOG_ERROR("创建socket失败: %s", strerror(errno));
        return -1;
    }

    // 设置socket选项（重用地址）
    int reuse = 1;
    if (setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        LOG_ERROR("设置SO_REUSEADDR失败: %s", strerror(errno));
        close(listen_fd);
        return -1;
    }

    // 设置为非阻塞
    if (set_nonblocking(listen_fd) < 0) {
        LOG_ERROR("设置非阻塞模式失败: %s", strerror(errno));
        close(listen_fd);
        return -1;
    }

    // 绑定地址
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);

    if (host && strlen(host) > 0) {
        if (inet_aton(host, &addr.sin_addr) == 0) {
            LOG_ERROR("无效的IP地址: %s", host);
            close(listen_fd);
            return -1;
        }
    } else {
        addr.sin_addr.s_addr = INADDR_ANY;
    }

    if (bind(listen_fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        LOG_ERROR("绑定地址失败: %s", strerror(errno));
        close(listen_fd);
        return -1;
    }

    // 开始监听
    if (listen(listen_fd, 128) < 0) {
        LOG_ERROR("监听失败: %s", strerror(errno));
        close(listen_fd);
        return -1;
    }

    LOG_INFO("监听socket创建成功: %s:%d",
             host ? host : "0.0.0.0", port);
    return listen_fd;
}

// 接受新连接（LT模式）
static int accept_new_connection(int listen_fd) {
    struct sockaddr_in client_addr;
    socklen_t addr_len = sizeof(client_addr);

    // LT模式：循环接受所有就绪的连接，直到EAGAIN
    // 这样可以充分利用单次事件，减少epoll触发次数
    int accepted_count = 0;
    while (1) {
        int client_fd = accept(listen_fd, (struct sockaddr*)&client_addr, &addr_len);
        if (client_fd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                // LT模式：暂时没有更多连接可接受，等待下次epoll触发
                // 这是正常的，因为LT模式会持续触发直到连接队列为空
                if (accepted_count > 0) {
                    LOG_DEBUG("accept_new_connection: 本次共接受 %d 个新连接", accepted_count);
                }
                break;
            }
            LOG_ERROR("接受连接失败: %s", strerror(errno));
            return -1;
        }

        accepted_count++;

        // 设置为非阻塞
        if (set_nonblocking(client_fd) < 0) {
            LOG_ERROR("设置客户端socket非阻塞失败: %s", strerror(errno));
            close(client_fd);
            continue;
        }

        // 创建连接对象
        Connection *conn = (Connection*)malloc(sizeof(Connection));
        if (!conn) {
            LOG_ERROR("分配连接内存失败");
            close(client_fd);
            continue;
        }

        if (connection_init(conn, client_fd) != 0) {
            LOG_ERROR("初始化连接失败");
            free(conn);
            close(client_fd);
            continue;
        }

        // 添加到连接表
        if (add_connection(client_fd, conn) != 0) {
            LOG_ERROR("添加连接到连接表失败");
            connection_close(conn);
            free(conn);
            continue;
        }

        // 添加到epoll（LT模式：只监听读事件，需要写时再添加EPOLLOUT）
        if (epoll_handler_add(g_epoll_handler, client_fd, EPOLLIN | EPOLLRDHUP, conn) != 0) {
            LOG_ERROR("添加连接到epoll失败");
            remove_connection(client_fd);
            connection_close(conn);
            free(conn);
            continue;
        }

        char client_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, INET_ADDRSTRLEN);
        LOG_INFO("新连接: fd=%d, ip=%s:%d",
                 client_fd, client_ip, ntohs(client_addr.sin_port));
    }

    return 0;
}

// 处理HTTP请求（在业务线程中执行）
static void process_http_request(void *arg) {
    RequestTask *task = (RequestTask*)arg;
    if (!task || !task->conn || task->conn->fd < 0) {
        if (task) {
            if (task->request_str) free(task->request_str);
            free(task);
        }
        return;
    }

    Connection *conn = task->conn;
    char *request_str = task->request_str;

    // 注意：数据已经在 handle_read_event 中被消费了
    // 这里只需要处理请求即可

    // 释放任务结构（但保留 request_str，稍后释放）
    free(task);

    // 解析HTTP请求
    LOG_DEBUG("process_http_request: 开始解析HTTP请求，fd=%d", conn->fd);
    HttpRequest *req = parse_http_request(request_str);
    if (!req) {
        LOG_ERROR("解析HTTP请求失败，fd=%d", conn->fd);
        free(request_str);
        // 发送400错误响应
        HttpResponse *resp = create_http_response(400, "Bad Request");
        add_cors_headers(resp, NULL);
        size_t resp_len = 0;
        char *resp_str = serialize_response(resp, &resp_len);
        if (resp_str) {
            buffer_append(&conn->write_buffer, resp_str, resp_len);
            free(resp_str);
        }
        free_http_response(resp);

        // 立即尝试发送错误响应
        size_t writable = buffer_readable_size(&conn->write_buffer);
        if (writable > 0) {
            const char *data = conn->write_buffer.data + conn->write_buffer.read_pos;
            ssize_t n = send(conn->fd, data, writable, 0);

            if (n > 0) {
                buffer_discard(&conn->write_buffer, n);
                connection_update_active_time(conn);
                writable = buffer_readable_size(&conn->write_buffer);
                if (writable > 0) {
                    epoll_handler_modify(g_epoll_handler, conn->fd, EPOLLIN | EPOLLOUT | EPOLLRDHUP, conn);
                } else {
                    epoll_handler_modify(g_epoll_handler, conn->fd, EPOLLIN | EPOLLRDHUP, conn);
                }
            } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                epoll_handler_modify(g_epoll_handler, conn->fd, EPOLLIN | EPOLLOUT | EPOLLRDHUP, conn);
            } else {
                LOG_ERROR("process_http_request: 发送400错误响应失败，fd=%d, error: %s", conn->fd, strerror(errno));
                epoll_handler_modify(g_epoll_handler, conn->fd, EPOLLIN | EPOLLOUT | EPOLLRDHUP, conn);
            }
        } else {
            epoll_handler_modify(g_epoll_handler, conn->fd, EPOLLIN | EPOLLRDHUP, conn);
        }
        return;
    }

    LOG_DEBUG("process_http_request: HTTP请求解析成功，method=%d, url=%s, fd=%d",
              req->method, req->url ? req->url : "(NULL)", conn->fd);

    // 检查是否是WebSocket升级请求（在路由之前处理）
    uint64_t uid = 0;
    uint64_t room_id = 0;
    int ws_upgrade_result = websocket_handle_upgrade(conn, req, &uid, &room_id);
    if (ws_upgrade_result == 1) {
        // WebSocket升级成功，注册到游戏连接管理器
        if (game_connection_register(uid, conn) != 0) {
            LOG_ERROR("process_http_request: WebSocket升级后注册连接失败, fd=%d", conn->fd);
        }
        
        // WebSocket升级成功，响应已写入缓冲区，直接发送
        LOG_DEBUG("process_http_request: WebSocket升级成功，准备发送响应，fd=%d", conn->fd);

        // 立即尝试发送升级响应
        size_t writable = buffer_readable_size(&conn->write_buffer);
        if (writable > 0) {
            const char *data = conn->write_buffer.data + conn->write_buffer.read_pos;
            ssize_t n = send(conn->fd, data, writable, 0);

            if (n > 0) {
                buffer_discard(&conn->write_buffer, n);
                connection_update_active_time(conn);
                writable = buffer_readable_size(&conn->write_buffer);
                if (writable > 0) {
                    epoll_handler_modify(g_epoll_handler, conn->fd, EPOLLIN | EPOLLOUT | EPOLLRDHUP, conn);
                } else {
                    epoll_handler_modify(g_epoll_handler, conn->fd, EPOLLIN | EPOLLRDHUP, conn);
                }
            } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                epoll_handler_modify(g_epoll_handler, conn->fd, EPOLLIN | EPOLLOUT | EPOLLRDHUP, conn);
            }
        }

        // WebSocket升级成功后，通过 game_service 发送手牌给玩家
        if (room_id > 0 && uid > 0) {
            if (game_service_send_hand_cards(room_id, uid) != 0) {
                LOG_WARN("process_http_request: 发送手牌失败, uid=%lu, room_id=%lu", uid, room_id);
            }
        }

        // 清理
        free_http_request(req);
        free(request_str);
        return;  // WebSocket升级完成，不再处理HTTP路由
    } else if (ws_upgrade_result < 0) {
        // WebSocket升级失败，发送错误响应
        LOG_ERROR("process_http_request: WebSocket升级失败，fd=%d", conn->fd);
        HttpResponse *error_resp = create_http_response(400, "Bad Request");
        add_cors_headers(error_resp, req);
        size_t resp_len = 0;
        char *resp_str = serialize_response(error_resp, &resp_len);
        if (resp_str) {
            buffer_append(&conn->write_buffer, resp_str, resp_len);
            free(resp_str);
        }
        free_http_response(error_resp);

        // 标记为待关闭
        conn->state = CONN_STATE_CLOSING;

        // 尝试发送错误响应
        size_t writable = buffer_readable_size(&conn->write_buffer);
        if (writable > 0) {
            const char *data = conn->write_buffer.data + conn->write_buffer.read_pos;
            ssize_t n = send(conn->fd, data, writable, 0);
            if (n > 0) {
                buffer_discard(&conn->write_buffer, n);
            }
            epoll_handler_modify(g_epoll_handler, conn->fd, EPOLLIN | EPOLLOUT | EPOLLRDHUP, conn);
        }

        free_http_request(req);
        free(request_str);
        return;
    }

    // 普通HTTP请求，继续处理
    // 创建HTTP响应
    HttpResponse *resp = create_http_response(200, NULL);

    // 路由处理（调用业务逻辑）
    LOG_DEBUG("process_http_request: 开始路由处理，url=%s, fd=%d",
              req->url ? req->url : "(NULL)", conn->fd);
    route_request(req, resp);
    LOG_DEBUG("process_http_request: 路由处理完成，fd=%d", conn->fd);

    // 普通HTTP API：默认关闭连接（简化连接管理）
    // 只有客户端明确请求keep-alive时才保持连接
    const char *req_connection = find_header(req, "Connection");
    int found_connection = 0;

    // 查找响应中的Connection头部
    for (int i = 0; i < resp->header_count; i++) {
        if (resp->headers[i][0] && strcasecmp(resp->headers[i][0], "Connection") == 0) {
            found_connection = 1;
            // 如果客户端明确请求keep-alive，才保持连接
            if (req_connection && strcasecmp(req_connection, "keep-alive") == 0) {
                free(resp->headers[i][1]);
                resp->headers[i][1] = strdup("keep-alive");
            } else {
                // 默认关闭连接
                free(resp->headers[i][1]);
                resp->headers[i][1] = strdup("close");
                conn->state = CONN_STATE_CLOSING;  // 标记为待关闭
            }
            break;
        }
    }

    // 如果没有找到Connection头部，添加一个
    if (!found_connection && resp->header_count < 100) {
        if (req_connection && strcasecmp(req_connection, "keep-alive") == 0) {
            add_response_header(resp, "Connection", "keep-alive");
        } else {
            // 默认关闭连接（简化管理）
            add_response_header(resp, "Connection", "close");
            conn->state = CONN_STATE_CLOSING;  // 标记为待关闭
        }
    }

    // 添加CORS头部
    add_cors_headers(resp, req);

    // 确保Content-Length头部被正确设置（如果响应有body但缺少Content-Length头部）
    if (resp->body && resp->content_length > 0) {
        int has_content_length = 0;
        for (int i = 0; i < resp->header_count; i++) {
            if (resp->headers[i][0] && strcasecmp(resp->headers[i][0], "Content-Length") == 0) {
                has_content_length = 1;
                // 更新现有的Content-Length值为正确的值
                char length_str[20];
                snprintf(length_str, sizeof(length_str), "%d", resp->content_length);
                free(resp->headers[i][1]);
                resp->headers[i][1] = strdup(length_str);
                break;
            }
        }
        if (!has_content_length) {
            // 添加Content-Length头部
            char length_str[20];
            snprintf(length_str, sizeof(length_str), "%d", resp->content_length);
            add_response_header(resp, "Content-Length", length_str);
        }
    }

    // 序列化响应
    size_t resp_len = 0;
    char *resp_str = serialize_response(resp, &resp_len);
    if (!resp_str) {
        LOG_ERROR("process_http_request: 响应序列化失败，fd=%d", conn->fd);
        // 尝试发送一个简单的错误响应
        const char *error_resp = "HTTP/1.1 500 Internal Server Error\r\n"
                                  "Content-Type: text/plain\r\n"
                                  "Content-Length: 0\r\n"
                                  "\r\n";
        buffer_append(&conn->write_buffer, error_resp, strlen(error_resp));
    } else {
        // 添加到写缓冲区（使用实际长度，而不是 strlen，因为可能包含二进制数据）
        LOG_DEBUG("process_http_request: 响应序列化成功，长度=%zu，fd=%d", resp_len, conn->fd);
        if (buffer_append(&conn->write_buffer, resp_str, resp_len) != 0) {
            LOG_ERROR("process_http_request: 添加到写缓冲区失败，fd=%d", conn->fd);
        }
        free(resp_str);
    }

    // 关键修复：立即尝试发送数据，而不是等待epoll事件
    // 这样可以减少延迟，提高响应速度
    size_t writable = buffer_readable_size(&conn->write_buffer);
    LOG_DEBUG("process_http_request: 准备发送响应，可写数据=%zu字节，fd=%d", writable, conn->fd);
    if (writable > 0) {
        const char *data = conn->write_buffer.data + conn->write_buffer.read_pos;
        ssize_t n = send(conn->fd, data, writable, 0);

        if (n > 0) {
            // 成功发送了部分或全部数据
            buffer_discard(&conn->write_buffer, n);
            connection_update_active_time(conn);
            LOG_DEBUG("process_http_request: 立即发送了 %zd 字节数据，fd=%d", n, conn->fd);

            // 检查是否还有数据要发送
            writable = buffer_readable_size(&conn->write_buffer);
            if (writable > 0) {
                // 还有数据要发送，添加EPOLLOUT监听，等待epoll事件
                epoll_handler_modify(g_epoll_handler, conn->fd, EPOLLIN | EPOLLOUT | EPOLLRDHUP, conn);
                LOG_DEBUG("process_http_request: 还有 %zu 字节数据待发送，添加写事件监听，fd=%d", writable, conn->fd);
            } else {
                // 数据已全部发送
                // 如果是普通HTTP连接且标记为待关闭，关闭写端并等待客户端关闭
                if (conn->type == CONN_TYPE_HTTP && conn->state == CONN_STATE_CLOSING) {
                    LOG_DEBUG("process_http_request: HTTP响应发送完成，关闭写端，fd=%d", conn->fd);
                    // 关闭写端，告诉客户端响应完成
                    shutdown(conn->fd, SHUT_WR);
                    // 只监听RDHUP事件，等待客户端关闭连接
                    epoll_handler_modify(g_epoll_handler, conn->fd, EPOLLRDHUP, conn);
                } else {
                    // 数据已全部发送，只监听读事件（keep-alive或WebSocket）
                    epoll_handler_modify(g_epoll_handler, conn->fd, EPOLLIN | EPOLLRDHUP, conn);
                    LOG_DEBUG("process_http_request: 数据已全部发送，只保留读事件监听，fd=%d", conn->fd);
                }
            }
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            // 发送缓冲区满，需要等待EPOLLOUT事件
            epoll_handler_modify(g_epoll_handler, conn->fd, EPOLLIN | EPOLLOUT | EPOLLRDHUP, conn);
            LOG_DEBUG("process_http_request: 发送缓冲区满，添加写事件监听，等待epoll事件，fd=%d", conn->fd);
        } else if (n < 0) {
            // 发送失败（非EAGAIN错误），记录错误但不关闭连接
            // 因为我们在线程池中，不能直接关闭连接
            LOG_ERROR("process_http_request: 发送响应失败，fd=%d, error: %s", conn->fd, strerror(errno));
            // 添加EPOLLOUT监听，让主循环处理错误
            epoll_handler_modify(g_epoll_handler, conn->fd, EPOLLIN | EPOLLOUT | EPOLLRDHUP, conn);
        }
    } else {
        // 没有数据要发送
        // 如果是普通HTTP连接且标记为待关闭，关闭写端
        if (conn->type == CONN_TYPE_HTTP && conn->state == CONN_STATE_CLOSING) {
            LOG_DEBUG("process_http_request: HTTP响应无数据，关闭写端，fd=%d", conn->fd);
            shutdown(conn->fd, SHUT_WR);
            epoll_handler_modify(g_epoll_handler, conn->fd, EPOLLRDHUP, conn);
        } else {
            // 只监听读事件
            epoll_handler_modify(g_epoll_handler, conn->fd, EPOLLIN | EPOLLRDHUP, conn);
        }
    }

    // 清理
    free_http_request(req);
    free_http_response(resp);
    free(request_str);

    // 更新活跃时间
    connection_update_active_time(conn);
}

// 处理WebSocket读事件（使用 websocket_handler 模块）
static int handle_websocket_read(Connection *conn) {
    if (conn->type != CONN_TYPE_WEBSOCKET) {
        return -1;
    }

    // 读取数据到WebSocket缓冲区
    ssize_t n = recv(conn->fd,
                     conn->ws_read_buf + conn->ws_read_size,
                     sizeof(conn->ws_read_buf) - conn->ws_read_size, 0);

    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return 0;
        }
        return -1;
    } else if (n == 0) {
        // 对端关闭连接
        return -1;
    }

    conn->ws_read_size += n;
    connection_update_active_time(conn);

    // 使用 websocket_handler 模块解析帧
    while (conn->ws_read_size >= 2) {
        WebSocketFrame frame = {0};
        size_t consumed = 0;
        
        int parse_result = websocket_parse_frame((uint8_t*)conn->ws_read_buf, 
                                                 conn->ws_read_size, 
                                                 &frame, 
                                                 &consumed);
        
        if (parse_result == 1) {
            // 数据不完整，等待更多数据
            break;
        } else if (parse_result < 0) {
            // 解析失败（协议错误）
            LOG_ERROR("WebSocket: 帧解析失败，fd=%d", conn->fd);
            websocket_free_frame(&frame);
            return -1;
        }

        // 成功解析帧，处理不同类型的帧
        if (frame.type == WS_FRAME_TEXT) {
            // 文本帧
            LOG_DEBUG("WebSocket收到文本消息: uid=%lu, room_id=%lu, fd=%d, len=%lu",
                     conn->uid, conn->room_id, conn->fd, frame.payload_len);
            
            // 更新活跃时间（收到消息时）
            connection_update_active_time(conn);
            
            // 调用 WebSocket 消息路由
            if (route_websocket_message(conn->uid, conn->room_id, frame.payload) != 0) {
                LOG_ERROR("WebSocket: 消息路由失败, uid=%lu, room_id=%lu", 
                          conn->uid, conn->room_id);
            }
            
        } else if (frame.type == WS_FRAME_CLOSE) {
            // 关闭帧
            LOG_DEBUG("WebSocket收到关闭帧，fd=%d", conn->fd);
            websocket_free_frame(&frame);
            return -1;
            
        } else if (frame.type == WS_FRAME_PING) {
            // Ping帧，回复Pong
            LOG_DEBUG("WebSocket收到Ping，回复Pong，fd=%d", conn->fd);
            
            // 更新活跃时间（心跳响应）
            connection_update_active_time(conn);
            
            // 构建Pong帧
            uint8_t pong_buf[128];
            int pong_len = websocket_build_pong_frame(pong_buf, sizeof(pong_buf),
                                                      frame.payload, frame.payload_len);
            if (pong_len > 0) {
                // 检查写缓冲区空间
                if (conn->ws_write_size + pong_len <= sizeof(conn->ws_write_buf)) {
                    memcpy(conn->ws_write_buf + conn->ws_write_size, pong_buf, pong_len);
                    conn->ws_write_size += pong_len;
                    
                    // 添加写监听
                    if (g_epoll_handler) {
                        epoll_handler_modify(g_epoll_handler, conn->fd,
                                            EPOLLIN | EPOLLOUT | EPOLLRDHUP, conn);
                    }
                }
            }
            
        } else if (frame.type == WS_FRAME_PONG) {
            // Pong帧
            LOG_DEBUG("WebSocket收到Pong，fd=%d", conn->fd);
        }

        // 释放帧内存
        websocket_free_frame(&frame);

        // 移除已处理的帧数据
        memmove(conn->ws_read_buf,
                conn->ws_read_buf + consumed,
                conn->ws_read_size - consumed);
        conn->ws_read_size -= consumed;
    }

    return 0;
}

// 处理WebSocket写事件（简化版）
static int handle_websocket_write(Connection *conn) {
    if (!conn || conn->type != CONN_TYPE_WEBSOCKET) {
        return -1;
    }

    if (conn->ws_write_pos >= conn->ws_write_size) {
        return 0;
    }

    ssize_t n = send(conn->fd,
                     conn->ws_write_buf + conn->ws_write_pos,
                     conn->ws_write_size - conn->ws_write_pos, 0);

    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return 0;
        }
        return -1;
    }

    conn->ws_write_pos += n;
    
    // 更新活跃时间（重要：防止超时清理）
    connection_update_active_time(conn);

    if (conn->ws_write_pos >= conn->ws_write_size) {
        conn->ws_write_pos = 0;
        conn->ws_write_size = 0;
    }

    return 0;
}

// 处理读事件（LT模式）
static int handle_read_event(int fd, uint32_t events, void *user_data) {
    Connection *conn = user_data;
    if (!conn || conn->fd != fd) {
        LOG_ERROR("handle_read_event: 无效的连接，fd=%d", fd);
        return -1;
    }

    // 根据连接类型分发
    if (conn->type == CONN_TYPE_WEBSOCKET) {
        return handle_websocket_read(conn);
    }

    // HTTP连接处理（原有逻辑）
    LOG_DEBUG("handle_read_event: 开始读取数据，fd=%d", fd);

    // LT模式：循环读取直到EAGAIN，充分利用单次事件处理
    // 这样可以减少epoll事件触发次数，提高效率
    ssize_t total_read = 0;
    while (1) {
        char buf[4096];
        ssize_t n = recv(fd, buf, sizeof(buf), 0);

        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                // LT模式：暂时没有数据可读，等待下次epoll触发
                // 这是正常的，因为LT模式会持续触发直到数据读完
                if (total_read > 0) {
                    LOG_DEBUG("handle_read_event: 本次共读取 %zd 字节数据，fd=%d", total_read, fd);
                }
                break;
            }
            LOG_ERROR("读取socket数据失败，fd=%d, error: %s", fd, strerror(errno));
            return -1;
        } else if (n == 0) {
            // 对端关闭连接
            LOG_DEBUG("对端关闭连接，fd=%d", fd);
            return -1;
        }

        total_read += n;
        LOG_DEBUG("handle_read_event: 读取到 %zd 字节数据，累计 %zd 字节，fd=%d", n, total_read, fd);

        // 追加到读缓冲区
        if (buffer_append(&conn->read_buffer, buf, n) != 0) {
            LOG_ERROR("追加数据到读缓冲区失败，fd=%d", fd);
            return -1;
        }
    }

    // 如果没有读取到任何数据，直接返回
    if (total_read == 0) {
        return 0;
    }

    // 更新活跃时间
    connection_update_active_time(conn);

    // 处理缓冲区中的完整HTTP请求（可能一次读取包含多个请求）
    int processed_count = 0;
    while (1) {
        // 检查缓冲区中还有多少数据
        size_t remaining = buffer_readable_size(&conn->read_buffer);
        if (remaining == 0) {
            // 缓冲区已空，退出循环
            break;
        }

        LOG_DEBUG("handle_read_event: 缓冲区剩余数据=%zu字节, fd=%d, 已处理=%d",
                  remaining, fd, processed_count);

        // 尝试提取完整的HTTP请求（不消费数据，只检查）
        char *request_str = NULL;
        size_t request_len = 0;
        HttpReaderStatus status = http_reader_try_extract(&conn->reader,
                                                          &conn->read_buffer,
                                                          &request_str,
                                                          &request_len);

        LOG_DEBUG("handle_read_event: HTTP请求提取状态=%d, fd=%d, 已处理=%d, 请求长度=%zu",
                  status, fd, processed_count, request_len);

        if (status == HTTP_READER_COMPLETE) {
            LOG_DEBUG("handle_read_event: HTTP请求完整，开始处理，fd=%d, 请求长度=%zu",
                     fd, request_len);
            processed_count++;

            // 重要：立即从缓冲区消费数据，避免重复提取
            // 这样即使使用线程池，也不会出现数据竞争
            size_t discarded = buffer_discard(&conn->read_buffer, request_len);
            LOG_DEBUG("handle_read_event: 消费了%zu字节数据，fd=%d", discarded, fd);
            http_reader_reset(&conn->reader);

            // 创建请求任务结构
            RequestTask *task = (RequestTask*)malloc(sizeof(RequestTask));
            if (!task) {
                LOG_ERROR("handle_read_event: 分配任务内存失败，fd=%d", fd);
                free(request_str);
                return -1;
            }
            task->conn = conn;
            task->request_str = request_str;  // request_str 将在 process_http_request 中释放
            task->request_len = request_len;

            // 请求完整，提交到线程池处理（或直接处理）
            if (g_thread_pool) {
                // 使用线程池异步处理
                LOG_DEBUG("handle_read_event: 提交到线程池处理，fd=%d", fd);
                thread_pool_submit(g_thread_pool, process_http_request, task);
            } else {
                // 直接处理（同步）
                LOG_DEBUG("handle_read_event: 直接处理（同步），fd=%d", fd);
                process_http_request(task);
            }

            // 继续循环，检查是否还有更多完整的请求
        } else if (status == HTTP_READER_TOO_LARGE) {
            LOG_WARN("HTTP请求过大，fd=%d", fd);
            free(request_str);
            return -1;
        } else if (status == HTTP_READER_ERROR) {
            LOG_ERROR("HTTP请求解析错误，fd=%d", fd);
            free(request_str);
            return -1;
        } else {
            // HTTP_READER_INCOMPLETE: 请求不完整，等待更多数据
            // LT模式：如果还有数据可读，epoll会继续触发读事件
            size_t remaining_after = buffer_readable_size(&conn->read_buffer);
            LOG_DEBUG("handle_read_event: HTTP请求不完整，等待更多数据，fd=%d, 已处理=%d个请求, 缓冲区剩余=%zu字节",
                     fd, processed_count, remaining_after);
            free(request_str);
            break;  // 退出循环，等待更多数据
        }
    }

    if (processed_count > 0) {
        LOG_DEBUG("handle_read_event: 本次处理了 %d 个完整请求，fd=%d", processed_count, fd);
    }

    // LT模式说明：
    // 1. 如果缓冲区还有未处理的完整请求，会在下次epoll触发时继续处理
    // 2. 如果缓冲区有未完成的请求，等待更多数据到达时，epoll会再次触发读事件
    // 3. 不需要手动检查或特殊处理，LT模式会自动处理
    // 4. 在同一个连接上，响应发送完成后，如果客户端发送新的请求数据，
    //    LT模式会再次触发EPOLLIN事件，支持HTTP/1.1 keep-alive多请求复用连接

    return 0;
}

// 处理写事件（LT模式）
static int handle_write_event(int fd, uint32_t events, void *user_data) {
    Connection *conn = (Connection*)user_data;
    if (conn->fd != fd) {
        return -1;
    }

    // 根据连接类型分发
    if (conn->type == CONN_TYPE_WEBSOCKET) {
        if (handle_websocket_write(conn) < 0) {
            // WebSocket写失败，关闭连接
            if (conn->uid > 0) {
                game_connection_unregister(conn->uid);
            }
            remove_connection(fd);
            epoll_handler_delete(g_epoll_handler, fd);
            connection_close(conn);
            free(conn);
            return -1;
        }

        // 检查是否还有数据要发送
        if (conn->ws_write_pos >= conn->ws_write_size) {
            // 所有数据已发送完
            epoll_handler_modify(g_epoll_handler, fd, EPOLLIN | EPOLLRDHUP, conn);
        } else {
            // 还有数据要发送
            epoll_handler_modify(g_epoll_handler, fd, EPOLLIN | EPOLLOUT | EPOLLRDHUP, conn);
        }
        return 0;
    }

    // HTTP连接处理（原有逻辑）
    // 检查写缓冲区是否有数据
    size_t writable = buffer_readable_size(&conn->write_buffer);
    if (writable == 0) {
        // 没有数据要发送，移除写事件监听
        // LT模式：当写缓冲区为空时，移除EPOLLOUT，避免不必要的写事件触发
        epoll_handler_modify(g_epoll_handler, fd, EPOLLIN | EPOLLRDHUP, conn);
        LOG_DEBUG("handle_write_event: 写缓冲区为空，移除写事件监听，fd=%d", fd);
        return 0;
    }

    // LT模式：循环发送直到EAGAIN或数据发送完
    // 这样可以充分利用单次事件，减少epoll触发次数
    ssize_t total_sent = 0;
    while (writable > 0) {
        // 获取可读数据
        const char *data = conn->write_buffer.data + conn->write_buffer.read_pos;
        ssize_t n = send(fd, data, writable, 0);

        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                // LT模式：暂时无法发送，等待下次epoll触发写事件
                // 这是正常的，因为LT模式会持续触发直到数据写完
                if (total_sent > 0) {
                    LOG_DEBUG("handle_write_event: 本次共发送 %zd 字节数据，fd=%d，剩余 %zu 字节",
                             total_sent, fd, writable);
                }
                break;
            }
            LOG_ERROR("发送数据失败，fd=%d, error: %s", fd, strerror(errno));
            return -1;
        }

        // 从写缓冲区移除已发送的数据
        buffer_discard(&conn->write_buffer, n);
        total_sent += n;
        writable = buffer_readable_size(&conn->write_buffer);

        LOG_DEBUG("handle_write_event: 发送了 %zd 字节数据，累计 %zd 字节，剩余 %zu 字节，fd=%d",
                 n, total_sent, writable, fd);
    }

    // 更新活跃时间
    connection_update_active_time(conn);

    // 检查是否还有数据要发送
    writable = buffer_readable_size(&conn->write_buffer);
    if (writable > 0) {
        // 还有数据要发送，继续监听写事件
        // LT模式：只要写缓冲区有数据且socket可写，epoll会持续触发写事件
        epoll_handler_modify(g_epoll_handler, fd, EPOLLIN | EPOLLOUT | EPOLLRDHUP, conn);
        LOG_DEBUG("handle_write_event: 还有 %zu 字节数据待发送，继续监听写事件，fd=%d", writable, fd);
    } else {
        // 数据已发送完

        // 如果是普通HTTP连接且标记为待关闭，关闭写端并等待客户端关闭
        if (conn->type == CONN_TYPE_HTTP && conn->state == CONN_STATE_CLOSING) {
            LOG_DEBUG("handle_write_event: HTTP响应发送完成，关闭写端，fd=%d", fd);
            // 关闭写端，告诉客户端响应完成
            shutdown(fd, SHUT_WR);
            // 只监听RDHUP事件，等待客户端关闭连接
            epoll_handler_modify(g_epoll_handler, fd, EPOLLRDHUP, conn);
            return 0;
        }

        // WebSocket连接或keep-alive的HTTP连接：保留连接
        // LT模式：当写缓冲区为空时，移除EPOLLOUT，避免不必要的写事件触发
        epoll_handler_modify(g_epoll_handler, fd, EPOLLIN | EPOLLRDHUP, conn);
        LOG_DEBUG("handle_write_event: 数据已全部发送完成，移除写事件监听，保留读事件监听，fd=%d", fd);
        size_t readable = buffer_readable_size(&conn->read_buffer);
        if (readable > 0) {
            LOG_DEBUG("handle_write_event: 检测到读缓冲区有 %zu 字节数据，立即处理，fd=%d", readable, fd);
            // 立即处理读事件，避免等待epoll触发
            if (handle_read_event(fd, EPOLLIN, conn) < 0) {
                // 读事件处理失败，连接会被关闭
                return -1;
            }
        }
    }

    return 0;
}

// epoll事件回调
static int epoll_event_callback(int fd, uint32_t events, void *user_data) {
    if (!g_server || !g_epoll_handler) {
        return -1;
    }

    // 监听socket的读事件 = 新连接
    // 注意：如果 fd == -1 且 user_data == NULL，说明是监听 socket（从 epoll_handler_wait 传递的特殊值）
    int actual_fd = fd;
    if (fd == -1 && user_data == NULL) {
        // 这是监听 socket，使用 g_server->listen_fd
        actual_fd = g_server->listen_fd;
    }

    if (actual_fd == g_server->listen_fd) {
        LOG_DEBUG("监听socket收到事件: fd=%d, events=0x%x", actual_fd, events);
        if (events & EPOLLIN) {
            LOG_DEBUG("处理新连接请求...");
            accept_new_connection(actual_fd);
        }
        if (events & (EPOLLERR | EPOLLHUP)) {
            LOG_ERROR("监听socket发生错误: events=0x%x", events);
        }
        return 0;
    }

    // 客户端连接事件
    Connection *conn = user_data;
    if (!conn) {
        return -1;
    }

    // 处理错误事件和连接关闭
    if (events & (EPOLLERR | EPOLLHUP)) {
        LOG_DEBUG("连接错误，fd=%d", fd);
        // 如果是WebSocket连接，取消注册
        if (conn->type == CONN_TYPE_WEBSOCKET && conn->uid > 0) {
            game_connection_unregister(conn->uid);
        }
        remove_connection(fd);
        epoll_handler_delete(g_epoll_handler, fd);
        connection_close(conn);
        free(conn);
        return -1;
    }

    // 处理对端关闭连接（EPOLLRDHUP）
    if (events & EPOLLRDHUP) {
        LOG_DEBUG("对端关闭连接，fd=%d", fd);
        // 如果是WebSocket连接，取消注册
        if (conn->type == CONN_TYPE_WEBSOCKET && conn->uid > 0) {
            game_connection_unregister(conn->uid);
        }
        // 如果是HTTP连接且标记为CLOSING，或者收到RDHUP，关闭连接
        if (conn->type == CONN_TYPE_HTTP) {
            remove_connection(fd);
            epoll_handler_delete(g_epoll_handler, fd);
            connection_close(conn);
            free(conn);
            return -1;
        }
        // WebSocket连接：继续处理，可能还有数据要读取
    }

    // 处理读事件
    if (events & EPOLLIN) {
        if (handle_read_event(fd, events, conn) < 0) {
            // 读事件处理失败，关闭连接
            // 如果是WebSocket连接，取消注册
            if (conn->type == CONN_TYPE_WEBSOCKET && conn->uid > 0) {
                game_connection_unregister(conn->uid);
            }
            remove_connection(fd);
            epoll_handler_delete(g_epoll_handler, fd);
            connection_close(conn);
            free(conn);
            return -1;
        }
    }

    // 处理写事件
    if (events & EPOLLOUT) {
        if (handle_write_event(fd, events, conn) < 0) {
            // 写事件处理失败，连接已关闭（handle_write_event内部已清理）
            return -1;
        }
    }

    return 0;
}

// 清理超时连接
static void cleanup_timeout_connections(Server *server) {
    int cleaned = 0;

    pthread_mutex_lock(&g_connections_mutex);
    for (int i = 0; i < MAX_CONNECTIONS; i++) {
        Connection *conn = g_connections[i];
        if (conn) {
            // WebSocket 连接使用更长的超时时间（游戏进行中需要保持连接）
            time_t timeout = server->config.connection_timeout;
            if (conn->type == CONN_TYPE_WEBSOCKET) {
                // WebSocket 连接超时时间设为 1 小时（3600秒）
                timeout = 3600;
            }
            
            if (connection_is_timeout(conn, timeout)) {
                LOG_DEBUG("清理超时连接，fd=%d, type=%s", 
                         conn->fd, 
                         conn->type == CONN_TYPE_WEBSOCKET ? "WebSocket" : "HTTP");
                // 如果是WebSocket连接，取消注册
                if (conn->type == CONN_TYPE_WEBSOCKET && conn->uid > 0) {
                    game_connection_unregister(conn->uid);
                }
                epoll_handler_delete(g_epoll_handler, conn->fd);
                connection_close(conn);
                free(conn);
                g_connections[i] = NULL;
                cleaned++;
            }
        }
    }
    pthread_mutex_unlock(&g_connections_mutex);

    if (cleaned > 0) {
        LOG_DEBUG("清理了 %d 个超时连接", cleaned);
    }
}

// 初始化服务器
int server_init(Server *server, const ServerConfig *config) {
    if (!server || !config) {
        LOG_ERROR("server_init: 无效的参数");
        return -1;
    }

    memset(server, 0, sizeof(Server));
    server->config = *config;
    server->running = false;

    // 创建监听socket
    server->listen_fd = create_listen_socket(config->host, config->port);
    if (server->listen_fd < 0) {
        return -1;
    }

    // 初始化epoll
    g_epoll_handler = (EpollHandler*)malloc(sizeof(EpollHandler));
    if (!g_epoll_handler) {
        LOG_ERROR("分配epoll_handler内存失败");
        close(server->listen_fd);
        return -1;
    }

    // 强制使用LT模式（忽略config->use_et_mode参数）
    if (epoll_handler_init(g_epoll_handler, config->epoll_max_events, false) != 0) {
        LOG_ERROR("初始化epoll_handler失败");
        free(g_epoll_handler);
        close(server->listen_fd);
        return -1;
    }
    LOG_INFO("epoll使用LT（Level Triggered）模式");

    // 将监听socket添加到epoll
    if (epoll_handler_add(g_epoll_handler, server->listen_fd, EPOLLIN, NULL) != 0) {
        LOG_ERROR("添加监听socket到epoll失败");
        epoll_handler_destroy(g_epoll_handler);
        free(g_epoll_handler);
        close(server->listen_fd);
        return -1;
    }

    // 初始化线程池（如果配置了）
    if (config->thread_pool_size > 0) {
        g_thread_pool = thread_pool_create(config->thread_pool_size);
        if (!g_thread_pool) {
            LOG_WARN("创建线程池失败，将使用同步处理");
        } else {
            LOG_INFO("线程池创建成功，线程数: %d", config->thread_pool_size);
        }
    }

    g_server = server;

    LOG_INFO("服务器初始化成功");
    return 0;
}

// 启动服务器
int server_run(Server *server) {
    if (!server || server->listen_fd < 0) {
        LOG_ERROR("server_run: 服务器未初始化");
        return -1;
    }

    server->running = true;
    LOG_INFO("服务器启动，开始监听连接...");

    // 主循环
    while (server->running) {
        // 等待事件（超时500ms，减少不必要的唤醒，提高性能）
        // 超时时间不需要太短，因为清理超时连接只需要每10秒执行一次
        int n = epoll_handler_wait(g_epoll_handler, 500, epoll_event_callback);

        if (n < 0) {
            LOG_ERROR("epoll_wait失败");
            break;
        }

        // 每1000次循环输出一次调试信息（避免日志过多）
        static int loop_count = 0;
        if (++loop_count % 1000 == 0) {
            LOG_DEBUG("服务器主循环运行中，已处理 %d 次循环", loop_count);
        }

        // 定期清理超时连接（每10秒）
        static time_t last_cleanup = 0;
        time_t now = time(NULL);
        if (now - last_cleanup >= 10) {
            cleanup_timeout_connections(server);
            last_cleanup = now;
        }
        
        // 定期检查游戏超时和广播倒计时（每秒检查一次）
        static time_t last_game_timeout_check = 0;
        if (now - last_game_timeout_check >= 1) {
            // 检查超时
            int processed = game_service_check_timeouts();
            if (processed > 0) {
                LOG_DEBUG("server_run: 处理了 %d 个游戏超时", processed);
            }
            
            // 广播倒计时
            int broadcasted = game_service_broadcast_timers();
            if (broadcasted > 0) {
                LOG_DEBUG("server_run: 广播了 %d 个房间的倒计时", broadcasted);
            }
            
            last_game_timeout_check = now;
        }
    }

    LOG_INFO("服务器主循环退出");
    return 0;
}

// 停止服务器
void server_stop(Server *server) {
    if (server) {
        server->running = false;
        LOG_INFO("服务器停止信号已发送");
    }
}

// 销毁服务器
void server_destroy(Server *server) {
    if (!server) {
        return;
    }

    // 关闭所有连接
    pthread_mutex_lock(&g_connections_mutex);
    for (int i = 0; i < MAX_CONNECTIONS; i++) {
        Connection *conn = g_connections[i];
        if (conn) {
            epoll_handler_delete(g_epoll_handler, conn->fd);
            connection_close(conn);
            free(conn);
            g_connections[i] = NULL;
        }
    }
    pthread_mutex_unlock(&g_connections_mutex);

    // 销毁线程池
    if (g_thread_pool) {
        thread_pool_destroy(g_thread_pool);
        g_thread_pool = NULL;
    }

    // 销毁epoll
    if (g_epoll_handler) {
        epoll_handler_destroy(g_epoll_handler);
        free(g_epoll_handler);
        g_epoll_handler = NULL;
    }

    // 关闭监听socket
    if (server->listen_fd >= 0) {
        close(server->listen_fd);
        server->listen_fd = -1;
    }

    g_server = NULL;
    LOG_INFO("服务器资源已释放");
}

// 发送WebSocket消息（内部函数，非static以便导出）
// 使用 websocket_handler 模块构建帧
int websocket_send_text_internal(Connection *conn, const char *json_data) {
    if (!conn || conn->type != CONN_TYPE_WEBSOCKET || !json_data) {
        return -1;
    }
    // 新策略：允许在同一个 ws_write_buf 中“追加多帧”，避免缓冲区忙导致消息丢失
    // 只要 ws_write_buf 还有空间，就把新的 frame 追加到 ws_write_size 之后。

    size_t json_len = strlen(json_data);

    uint8_t *buf = (uint8_t*)conn->ws_write_buf;
    size_t capacity = sizeof(conn->ws_write_buf);

    // 计算写入偏移：如果已有待发送数据，追加到末尾；否则从头写
    size_t offset = 0;
    if (conn->ws_write_pos < conn->ws_write_size) {
        offset = conn->ws_write_size;
    } else {
        conn->ws_write_pos = 0;
        conn->ws_write_size = 0;
        offset = 0;
    }

    if (offset >= capacity) {
        LOG_ERROR("WebSocket: 写缓冲区已满，无法追加新消息");
        return -1;
    }

    // 使用 websocket_handler 模块构建文本帧
    int frame_len = websocket_build_text_frame(buf + offset, capacity - offset, json_data, json_len);
    if (frame_len < 0) {
        LOG_ERROR("WebSocket: 构建文本帧失败");
        return -1;
    }
    conn->ws_write_size = offset + (size_t)frame_len;

    // 添加写监听
    if (g_epoll_handler) {
        epoll_handler_modify(g_epoll_handler, conn->fd,
                            EPOLLIN | EPOLLOUT | EPOLLRDHUP, conn);
    }

    LOG_DEBUG("WebSocket: 已构建文本帧并入队，frame_len=%d, total_pending=%zu", frame_len, conn->ws_write_size - conn->ws_write_pos);
    return 0;
}

// 向指定房间内的所有玩家发送消息（除了sender_uid）
int server_send_game_message(uint64_t room_id, uint64_t sender_uid, const char *json_data) {
    if (room_id == 0 || !json_data) {
        LOG_ERROR("server_send_game_message: 无效参数");
        return -1;
    }

    // 获取房间信息
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("server_send_game_message: 房间不存在, room_id=%lu", room_id);
        return -1;
    }

    int sent_count = 0;

    // 遍历房间内的所有玩家
    for (int i = 0; i < room.player_count; i++) {
        uint64_t uid = room.player_ids[i];

        // 跳过发送者自己
        if (uid == sender_uid) {
            continue;
        }

        // 获取玩家的WebSocket连接
        Connection *conn = game_connection_get(uid);
        if (conn && conn->type == CONN_TYPE_WEBSOCKET && conn->room_id == room_id) {
            if (websocket_send_text_internal(conn, json_data) == 0) {
                sent_count++;
                LOG_DEBUG("server_send_game_message: 发送消息给uid=%lu成功", uid);
            } else {
                LOG_ERROR("server_send_game_message: 发送消息给uid=%lu失败", uid);
            }
        } else {
            LOG_DEBUG("server_send_game_message: uid=%lu不在线或不在房间内", uid);
        }
    }

    LOG_INFO("server_send_game_message: 房间%lu内发送消息完成, 发送给%d个玩家",
             room_id, sent_count);
    return (sent_count > 0) ? 0 : -1;
}

// 向指定用户发送游戏消息
int server_send_game_message_to_user(uint64_t uid, const char *json_data) {
    LOG_DEBUG("server_send_game_message_to_user: 开始发送消息, uid=%lu, json_data_len=%zu", uid, json_data ? strlen(json_data) : 0);
    if (uid == 0 || !json_data) {
        LOG_ERROR("server_send_game_message_to_user: 无效参数, uid=%lu, json_data=%p", uid, json_data);
        return -1;
    }

    // 获取玩家的WebSocket连接
    Connection *conn = game_connection_get(uid);
    if (!conn) {
        LOG_WARN("server_send_game_message_to_user: uid=%lu的连接不存在", uid);
        return -1;
    }
    if (conn->type != CONN_TYPE_WEBSOCKET) {
        LOG_WARN("server_send_game_message_to_user: uid=%lu的连接类型不正确, type=%d", uid, conn->type);
        return -1;
    }
    LOG_DEBUG("server_send_game_message_to_user: 找到连接, uid=%lu, fd=%d, type=%d", uid, conn->fd, conn->type);

    int ret = websocket_send_text_internal(conn, json_data);
    if (ret == 0) {
        LOG_DEBUG("server_send_game_message_to_user: 发送消息给uid=%lu成功, fd=%d, json_data_len=%zu", uid, conn->fd, strlen(json_data));
        return 0;
    } else {
        LOG_ERROR("server_send_game_message_to_user: 发送消息给uid=%lu失败, fd=%d, ret=%d", uid, conn->fd, ret);
        return -1;
    }
}
