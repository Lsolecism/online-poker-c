//
// Created by yiyu on 2025/12/28.
//
// WebSocket 消息处理函数声明

#ifndef PUKER_WEBSOCKET_SERVICE_H
#define PUKER_WEBSOCKET_SERVICE_H

#include <stdint.h>

// WebSocket 消息处理函数
// 这些函数由 router 层调用，处理不同类型的 WebSocket 消息

// 通用游戏操作
void handle_websocket_game_action(uint64_t uid, uint64_t room_id, const char *json_payload);

// 游戏操作相关
void handle_websocket_game_bet(uint64_t uid, uint64_t room_id, const char *json_payload);
void handle_websocket_game_call(uint64_t uid, uint64_t room_id, const char *json_payload);
void handle_websocket_game_raise(uint64_t uid, uint64_t room_id, const char *json_payload);
void handle_websocket_game_fold(uint64_t uid, uint64_t room_id, const char *json_payload);
void handle_websocket_game_check(uint64_t uid, uint64_t room_id, const char *json_payload);

// 叫地主相关
void handle_websocket_call_landlord(uint64_t uid, uint64_t room_id, const char *json_payload);

// 游戏状态相关
void handle_websocket_game_state(uint64_t uid, uint64_t room_id, const char *json_payload);
void handle_websocket_game_hand(uint64_t uid, uint64_t room_id, const char *json_payload);

// 手牌接收确认
void handle_websocket_hand_received_ack(uint64_t uid, uint64_t room_id, const char *json_payload);

// 聊天相关
void handle_websocket_chat(uint64_t uid, uint64_t room_id, const char *json_payload);

// 心跳相关
void handle_websocket_ping(uint64_t uid, uint64_t room_id, const char *json_payload);

#endif //PUKER_WEBSOCKET_SERVICE_H


