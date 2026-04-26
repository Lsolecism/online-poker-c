//
// Created by yiyu on 2025/12/15.
//

#include "router.h"
#include <stdio.h>
#include <stdlib.h>

#include "../service/user_service.h"
#include "../service/auth_service.h"
#include "../service/friend_service.h"
#include "../service/room_service.h"
#include "../service/websocket_service.h"
#include "../network/http_handler.h"
#include "../utils/log.h"
#include "../utils/config.h"
#include <cJSON.h>
#include <string.h>
#include <strings.h>
#include <time.h>

static const char* http_method_str(HttpMethod method) {
    switch(method) {
        case HTTP_GET: return "GET";
        case HTTP_POST: return "POST";
        case HTTP_PUT: return "PUT";
        case HTTP_DELETE: return "DELETE";
        case HTTP_HEAD: return "HEAD";
        case HTTP_OPTIONS: return "OPTIONS";
        case HTTP_CONNECT: return "CONNECT";
        case HTTP_TRACE: return "TRACE";
        case HTTP_PATCH: return "PATCH";
        default: return "UNKNOWN";
    }
}

typedef struct {
    const char *message_type;
    WebSocketMessageHandler handler;
} WebSocketRouteEntry;

static WebSocketRouteEntry ws_routes[] = {
    // 游戏操作相关
    {"game_action",     handle_websocket_game_action},      // 通用游戏操作
    {"game_bet",        handle_websocket_game_bet},         // 下注
    {"game_call",       handle_websocket_game_call},        // 跟注
    {"game_raise",      handle_websocket_game_raise},       // 加注
    {"game_fold",       handle_websocket_game_fold},        // 弃牌
    {"game_check",      handle_websocket_game_check},       // 过牌

    // 叫地主相关
    {"call_landlord",   handle_websocket_call_landlord},   // 叫地主/不叫

    // 游戏状态相关
    {"game_state",      handle_websocket_game_state},       // 获取游戏状态
    {"game_hand",       handle_websocket_game_hand},        // 获取手牌
    {"hand_received_ack", handle_websocket_hand_received_ack}, // 手牌接收确认

    // 聊天相关（可选，如果游戏内聊天也用 WebSocket）
    {"chat",            handle_websocket_chat},             // 聊天消息

    // 心跳相关
    {"ping",            handle_websocket_ping},             // 心跳（可选）
};



// WebSocket 消息路由查找函数（新增）
static WebSocketMessageHandler find_websocket_route_handler(const char *message_type) {
    if (!message_type) {
        return NULL;
    }

    for (int i = 0; i < sizeof(ws_routes) / sizeof(WebSocketRouteEntry); i++) {
        if (strcmp(ws_routes[i].message_type, message_type) == 0) {
            return ws_routes[i].handler;
        }
    }

    return NULL;
}

// WebSocket 消息路由主函数（新增）
int route_websocket_message(uint64_t uid, uint64_t room_id,
                            const char *json_payload) {
    if (!json_payload || uid == 0) {
        LOG_ERROR("route_websocket_message: 无效参数");
        return -1;
    }

    // 解析 JSON，提取 type 字段
    cJSON *json = cJSON_Parse(json_payload);
    if (!json) {
        LOG_ERROR("route_websocket_message: JSON 解析失败");
        return -1;
    }

    cJSON *type_json = cJSON_GetObjectItemCaseSensitive(json, "type");
    if (!type_json || !cJSON_IsString(type_json)) {
        LOG_ERROR("route_websocket_message: 消息缺少 type 字段或格式错误");
        cJSON_Delete(json);
        return -1;
    }

    const char *message_type = type_json->valuestring;
    LOG_DEBUG("route_websocket_message: 路由消息, type=%s, uid=%lu, room_id=%lu",
              message_type, uid, room_id);

    // 查找对应的处理函数
    WebSocketMessageHandler handler = find_websocket_route_handler(message_type);

    if (!handler) {
        LOG_WARN("route_websocket_message: 未找到消息类型路由, type=%s", message_type);
        cJSON_Delete(json);
        return -1;
    }

    // 执行处理函数
    handler(uid, room_id, json_payload);

    cJSON_Delete(json);
    return 0;
}




// 路由表结构
typedef struct {
    const char *method;      // GET, POST, PUT, DELETE
    const char *pattern;     // URL模式
    RouteHandler handler;    // 处理函数指针
} RouteEntry;

// 路由表数组
static RouteEntry routes[] = {
    // 用户认证相关
    {"POST",   "/api/user/register",      handle_user_create},//TODO 邮箱验证码
    {"POST",   "/api/user/login",         handle_user_login},
    {"POST",   "/api/user/logout",        handle_user_logout},
    {"GET",    "/api/user/profile",       handle_get_profile},
    {"POST",   "/api/user/profile",      handle_update_profile},
    {"POST",   "/api/user/password",      handle_change_password},
    //
    // // 大厅相关
    {"POST",    "/api/lobby/rooms",       handle_room_get_list},
    {"POST",   "/api/lobby/create",       handle_room_create},
    {"POST",   "/api/lobby/create_test",  handle_room_create_test},
    {"POST",   "/api/room/search",        handle_room_search},
    //
    // // 房间相关
    {"POST",   "/api/room/join",          handle_room_join},
    {"POST",   "/api/room/leave",         handle_room_leave},
    {"POST",   "/api/room/chat",          handle_room_send_message},
    {"POST",   "/api/room/messages",      handle_room_get_messages},
    {"POST",   "/api/room/info",          handle_room_get_room},
    {"POST",   "/api/room/ready",         handle_room_player_ready},
    {"POST",   "/api/room/start",         handle_room_start_game},
    {"POST",   "/api/room/invite",        handle_room_invite_friend},
    {"POST",   "/api/room/accept",        handle_room_accept_invite},
    {"POST",   "/api/room/update",        handle_room_update},
    {"POST",   "/api/room/add/friend",    handle_room_add_friend},
    //
    // // 好友相关
    {"GET",    "/api/friend/list",        handle_friend_get_list},
    {"POST",   "/api/friend/request",     handle_friend_send_request},
    {"POST",   "/api/friend/accept",      handle_friend_accept_request},
    {"POST",   "/api/friend/reject",      handle_friend_reject_request},
    {"POST",   "/api/friend/remove",      handle_friend_remove},
    {"POST",   "/api/friend/chat",        handle_friend_send_message},
    {"POST",   "/api/friend/search",      handle_friend_search},
    {"POST",   "/api/friend/update",      handle_friend_update_remark},
    {"POST",  "/api/friend/chat/history", handle_friend_get_message_history}
};

// 路由查找函数（优化：移除调试输出，提高性能）
RouteHandler find_route_handler(const char *method, const char *path) {
    if (!method || !path) {
        return NULL;
    }
    
    // 提取路径部分（去掉查询参数，即 ? 之后的部分）
    char path_without_query[CONFIG_ROUTER_PATH_MAX_SIZE];
    const char *query_start = strchr(path, '?');
    if (query_start) {
        size_t path_len = query_start - path;
        if (path_len >= sizeof(path_without_query)) {
            path_len = sizeof(path_without_query) - 1;
        }
        strncpy(path_without_query, path, path_len);
        path_without_query[path_len] = '\0';
        path = path_without_query;
    }
    
    // 优化：先按方法过滤，减少比较次数
    for (int i = 0; i < sizeof(routes) / sizeof(RouteEntry); i++) {
        // 快速跳过方法不匹配的路由
        if (strcmp(routes[i].method, method) != 0) {
            continue;
        }
        
        // 方法匹配，检查路径
        // 精确匹配（最常见的情况）
        if (strcmp(routes[i].pattern, path) == 0) {
            return routes[i].handler;
        }

        // 支持通配符匹配（如 /static/*）
        if (strstr(routes[i].pattern, "/*")) {
            char pattern_copy[CONFIG_ROUTER_PATTERN_MAX_SIZE];
            strcpy(pattern_copy, routes[i].pattern);
            pattern_copy[strlen(pattern_copy) - 2] = '\0'; // 去掉"/*"

            if (strncmp(path, pattern_copy, strlen(pattern_copy)) == 0) {
                return routes[i].handler;
            }
        }
    }
    
    return NULL;
}

// 创建JSON错误响应
static void create_error_response(HttpResponse *res, int status_code,
                                  const char *error_msg, const char *path) {
    res->status_code = status_code;

    // 根据状态码设置状态消息
    switch(status_code) {
        case 400: res->status_message = "Bad Request"; break;
        case 401: res->status_message = "Unauthorized"; break;
        case 403: res->status_message = "Forbidden"; break;
        case 404: res->status_message = "Not Found"; break;
        case 409: res->status_message = "Conflict"; break;
        case 500: res->status_message = "Internal Server Error"; break;
        default: res->status_message = "Error"; break;
    }

    // 创建JSON错误响应体
    char json_body[CONFIG_ROUTER_JSON_BODY_MAX_SIZE];
    snprintf(json_body, sizeof(json_body),
             "{\"code\":%d,\"message\":\"%s\",\"path\":\"%s\",\"timestamp\":%ld}",
             status_code, error_msg, path, time(NULL));

    res->body = strdup(json_body);
    res->content_length = (int)strlen(json_body);

    // 添加必要的响应头
    add_response_header(res, "Content-Type", "application/json");
    add_response_header(res, "Content-Length", json_body);
}

// 检查并刷新 token（如果即将过期）
// 如果 token 即将过期，自动生成新 token 并在响应头中返回
static void check_and_refresh_token(HttpRequest *req, HttpResponse *res) {
    // 跳过不需要认证的接口（如注册、登录）
    if (req->url && (strstr(req->url, "/api/user/register") != NULL || 
                     strstr(req->url, "/api/user/login") != NULL)) {
        return;
    }

    // 尝试从请求中提取 token
    char token[CONFIG_ROUTER_TOKEN_MAX_SIZE] = {0};
    if (auth_service_get_token_from_request(req, token, sizeof(token)) != 0) {
        // 没有 token，不需要处理
        return;
    }

    // 验证 token 并尝试刷新
    uint64_t uid = 0;
    char new_token[CONFIG_ROUTER_TOKEN_MAX_SIZE] = {0};
    bool token_refreshed = false;

    if (auth_service_verify_token_with_refresh(token, &uid, new_token, sizeof(new_token), &token_refreshed) == 0) {
        // Token 有效
        if (token_refreshed) {
            // Token 已刷新，在响应头中返回新 token
            add_response_header(res, "X-New-Token", new_token);
            add_response_header(res, "X-Token-Refreshed", "true");
            
            // 同时添加提示信息
            char remaining_str[64];
            // 从 token 中提取剩余时间信息（这里简化处理，实际可以从 payload 中获取）
            snprintf(remaining_str, sizeof(remaining_str), "Token refreshed for uid=%lu", uid);
            add_response_header(res, "X-Token-Info", remaining_str);
            
            LOG_DEBUG("route_request: Token已自动刷新, uid=%lu", uid);
        } else {
            // Token 有效但不需要刷新，添加剩余时间提示
            // 这里可以解析 token 获取剩余时间，但为了简化，我们只添加一个提示
            add_response_header(res, "X-Token-Status", "valid");
        }
    } else {
        // Token 无效或已过期，但不影响当前请求（可能是不需要认证的接口）
        // 这里不设置响应头，让业务逻辑处理认证失败
    }
}

// 路由分发主函数（优化：移除调试输出，提高性能）
void route_request(HttpRequest *req, HttpResponse *res) {
    // 1. 获取HTTP方法字符串
    const char *method_str = http_method_str(req->method);
    
    LOG_DEBUG("route_request: method=%d (%s), url=%s", req->method, method_str, req->url ? req->url : "(NULL)");

    // 2. 处理 OPTIONS 预检请求（CORS）
    if (req->method == HTTP_OPTIONS) {
        LOG_DEBUG("route_request: 处理 OPTIONS 请求");
        res->status_code = 200;
        res->status_message = "OK";
        // CORS 头部会在后面统一添加
        return;
    }

    // 3. 查找对应的处理函数
    RouteHandler handler = find_route_handler(method_str, req->url);

    if (!handler) {
        LOG_DEBUG("route_request: 未找到路由 handler，返回404, url=%s", req->url ? req->url : "(NULL)");
        // 返回404
        create_error_response(res, 404, "API endpoint not found", req->url);
        return;
    }

    // 3. 执行处理函数
    handler(req, res);

    // 3.5. 检查并刷新 token（如果即将过期）
    // 在 handler 执行后检查，这样即使业务逻辑失败，token 刷新也能正常工作
    check_and_refresh_token(req, res);

    // 4. 如果没有设置状态码，默认设为200
    if (res->status_code == 0) {
        res->status_code = 200;
        if (!res->status_message) {
            res->status_message = "OK";
        }
    }

    // 5. 如果没有Content-Type头部，默认为application/json
    int has_content_type = 0;
    for (int i = 0; i < res->header_count; i++) {
        if (strcasecmp(res->headers[i][0], "Content-Type") == 0) {
            has_content_type = 1;
            break;
        }
    }

    if (!has_content_type && res->body) {
        add_response_header(res, "Content-Type", "application/json");
    }

    // 5.5. 确保Content-Length头部被正确设置（如果响应有body）
    if (res->body && res->content_length > 0) {
        int has_content_length = 0;
        for (int i = 0; i < res->header_count; i++) {
            if (res->headers[i][0] && strcasecmp(res->headers[i][0], "Content-Length") == 0) {
                has_content_length = 1;
                // 更新现有的Content-Length值为正确的值
                char length_str[20];
                snprintf(length_str, sizeof(length_str), "%d", (int)res->content_length);
                free(res->headers[i][1]);
                res->headers[i][1] = strdup(length_str);
                break;
            }
        }
        if (!has_content_length) {
            // 添加Content-Length头部
            char length_str[20];
            snprintf(length_str, sizeof(length_str), "%d", (int)res->content_length);
            add_response_header(res, "Content-Length", length_str);
        }
    }

    // 6. 添加服务器标识
    add_response_header(res, "Server", "PokerServer/1.0");
}