//
// Created by yiyu on 2025/12/15.
//

#ifndef PUKER_ROUTER_H
#define PUKER_ROUTER_H
#include "../network/http_handler.h"
#include <stdint.h>

// HTTP 路由处理函数类型定义（使用你的HttpRequest/HttpResponse）
typedef void (*RouteHandler)(HttpRequest *req, HttpResponse *res);

// WebSocket 消息路由处理函数类型（新增）
// uid: 用户ID（从连接中获取）
// room_id: 房间ID（从连接中获取）
// json_payload: JSON格式的消息数据（需要解析）
typedef void (*WebSocketMessageHandler)(uint64_t uid, uint64_t room_id, 
                                       const char *json_payload);

// HTTP 路由函数声明
void route_request(HttpRequest *req, HttpResponse *res);
RouteHandler find_route_handler(const char *method, const char *path);

// WebSocket 消息路由函数声明（新增）
// json_payload: JSON格式的消息，必须包含 "type" 字段
// 返回 0 表示成功，-1 表示失败（未找到路由或解析错误）
int route_websocket_message(uint64_t uid, uint64_t room_id, 
                            const char *json_payload);

#endif //PUKER_ROUTER_H