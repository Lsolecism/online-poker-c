//
// Created by yiyu on 2025/12/28.
//
// WebSocket 消息处理函数实现

#include "websocket_service.h"
#include "game_service.h"
#include "../core/server.h"
#include "../storage/room_store.h"
#include "../utils/log.h"
#include <cJSON.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>

// 通用游戏操作处理
void handle_websocket_game_action(uint64_t uid, uint64_t room_id, const char *json_payload) {
    if (!json_payload) {
        LOG_ERROR("handle_websocket_game_action: 无效参数");
        return;
    }
    
    cJSON *json = cJSON_Parse(json_payload);
    if (!json) {
        LOG_ERROR("handle_websocket_game_action: JSON 解析失败");
        return;
    }
    
    cJSON *action_json = cJSON_GetObjectItemCaseSensitive(json, "action");
    if (!action_json || !cJSON_IsString(action_json)) {
        LOG_ERROR("handle_websocket_game_action: 缺少 action 字段");
        cJSON_Delete(json);
        return;
    }
    
    const char *action = action_json->valuestring;
    LOG_INFO("handle_websocket_game_action: uid=%lu, room_id=%lu, action=%s", 
             uid, room_id, action);
    
    // 根据 action 调用不同的游戏服务函数
    // TODO: 实现这些游戏逻辑函数
    if (strcmp(action, "call_landlord") == 0) {
        cJSON *call_json = cJSON_GetObjectItemCaseSensitive(json, "call");
        if (call_json && cJSON_IsBool(call_json)) {
            bool call = cJSON_IsTrue(call_json);
            // game_service_call_landlord(room_id, uid, call);
            LOG_INFO("handle_websocket_game_action: call_landlord (待实现), call=%d", call);
        }
    } else if (strcmp(action, "play_cards") == 0) {
        cJSON *cards_json = cJSON_GetObjectItemCaseSensitive(json, "cards");
        if (cards_json && cJSON_IsArray(cards_json)) {
            int card_count = cJSON_GetArraySize(cards_json);
            uint8_t *cards = (uint8_t*)malloc(card_count);
            if (cards) {
                for (int i = 0; i < card_count; i++) {
                    cJSON *card_item = cJSON_GetArrayItem(cards_json, i);
                    if (card_item && cJSON_IsNumber(card_item)) {
                        cards[i] = (uint8_t)card_item->valuedouble;
                    }
                }
                // 调用游戏服务函数
                int ret = game_service_play_cards(room_id, uid, cards, card_count);
                if (ret == 0) {
                    LOG_INFO("handle_websocket_game_action: play_cards 成功, card_count=%d", card_count);
                } else {
                    LOG_ERROR("handle_websocket_game_action: play_cards 失败, card_count=%d", card_count);
                    // 发送失败消息给玩家
                    cJSON *fail_json = cJSON_CreateObject();
                    if (fail_json) {
                        cJSON_AddStringToObject(fail_json, "type", "play_cards_failed");
                        cJSON_AddNumberToObject(fail_json, "room_id", (double)room_id);
                        cJSON_AddNumberToObject(fail_json, "uid", (double)uid);
                        
                        // 根据不同的错误原因返回不同的消息
                        // 注意：game_service_play_cards 返回 -1 可能有多种原因
                        // 这里统一返回一个通用消息，如果需要更详细，可以修改 game_service_play_cards 返回错误码
                        cJSON_AddStringToObject(fail_json, "message", "出牌失败：牌型无效、不能压过上家的牌或牌不在手牌中");
                        
                        char *fail_json_str = cJSON_Print(fail_json);
                        if (fail_json_str) {
                            // 只发送给出牌的玩家（使用 server_send_game_message_to_user）
                            server_send_game_message_to_user(uid, fail_json_str);
                            free(fail_json_str);
                        }
                        cJSON_Delete(fail_json);
                    }
                }
                free(cards);
            }
        }
    } else if (strcmp(action, "continue_game") == 0) {
        // 玩家投票继续游戏
        LOG_INFO("handle_websocket_game_action: 收到继续游戏投票, room_id=%lu, uid=%lu", room_id, uid);
        int ret = game_service_vote_continue_game(room_id, uid);
        if (ret == 0) {
            LOG_INFO("handle_websocket_game_action: continue_game 投票成功");
        } else {
            LOG_ERROR("handle_websocket_game_action: continue_game 投票失败");
            // 发送失败消息
            cJSON *fail_json = cJSON_CreateObject();
            if (fail_json) {
                cJSON_AddStringToObject(fail_json, "type", "continue_game_failed");
                cJSON_AddNumberToObject(fail_json, "room_id", (double)room_id);
                cJSON_AddStringToObject(fail_json, "message", "投票继续游戏失败");
                char *fail_json_str = cJSON_Print(fail_json);
                if (fail_json_str) {
                    server_send_game_message_to_user(uid, fail_json_str);
                    free(fail_json_str);
                }
                cJSON_Delete(fail_json);
            }
        }
    } else if (strcmp(action, "exit_game") == 0) {
        // 玩家退出游戏（游戏结束后）
        LOG_INFO("handle_websocket_game_action: 收到退出游戏请求, room_id=%lu, uid=%lu", room_id, uid);
        int ret = game_service_exit_game(room_id, uid);
        if (ret == 0) {
            LOG_INFO("handle_websocket_game_action: exit_game 成功");
        } else {
            LOG_ERROR("handle_websocket_game_action: exit_game 失败");
            // 发送失败消息
            cJSON *fail_json = cJSON_CreateObject();
            if (fail_json) {
                cJSON_AddStringToObject(fail_json, "type", "exit_game_failed");
                cJSON_AddNumberToObject(fail_json, "room_id", (double)room_id);
                cJSON_AddStringToObject(fail_json, "message", "退出游戏失败");
                char *fail_json_str = cJSON_Print(fail_json);
                if (fail_json_str) {
                    server_send_game_message_to_user(uid, fail_json_str);
                    free(fail_json_str);
                }
                cJSON_Delete(fail_json);
            }
        }
    } else if (strcmp(action, "pass") == 0) {
        // 调用游戏服务函数处理"不要"操作
        int ret = game_service_player_pass(room_id, uid);
        if (ret == 0) {
            LOG_INFO("handle_websocket_game_action: pass 成功");
        } else {
            LOG_ERROR("handle_websocket_game_action: pass 失败");
        }
    } else if (strcmp(action, "set_test_cards") == 0) {
        // 设置测试牌（用于测试出牌逻辑）
        // 消息格式：
        // {
        //   "action": "set_test_cards",
        //   "player_cards": [[...], [...], [...]],  // 三个玩家的手牌数组
        //   "player_card_counts": [17, 17, 17],     // 三个玩家的手牌数量
        //   "bottom_cards": [1, 2, 3]               // 底牌（3张）
        // }
        LOG_INFO("handle_websocket_game_action: 收到设置测试牌请求, room_id=%lu, uid=%lu", room_id, uid);
        
        cJSON *player_cards_json = cJSON_GetObjectItemCaseSensitive(json, "player_cards");
        cJSON *player_card_counts_json = cJSON_GetObjectItemCaseSensitive(json, "player_card_counts");
        cJSON *bottom_cards_json = cJSON_GetObjectItemCaseSensitive(json, "bottom_cards");
        
        if (!player_cards_json || !cJSON_IsArray(player_cards_json) ||
            !player_card_counts_json || !cJSON_IsArray(player_card_counts_json) ||
            !bottom_cards_json || !cJSON_IsArray(bottom_cards_json)) {
            LOG_ERROR("handle_websocket_game_action: set_test_cards 参数无效");
            cJSON_Delete(json);
            return;
        }
        
        if (cJSON_GetArraySize(player_cards_json) != 3 ||
            cJSON_GetArraySize(player_card_counts_json) != 3 ||
            cJSON_GetArraySize(bottom_cards_json) != 3) {
            LOG_ERROR("handle_websocket_game_action: set_test_cards 数组大小不正确");
            cJSON_Delete(json);
            return;
        }
        
        // 解析三个玩家的手牌
        uint8_t player_cards[3][17] = {0};
        int player_card_counts[3] = {0};
        uint8_t bottom_cards[3] = {0};
        
        for (int player = 0; player < 3; player++) {
            cJSON *player_cards_array = cJSON_GetArrayItem(player_cards_json, player);
            cJSON *count_item = cJSON_GetArrayItem(player_card_counts_json, player);
            
            if (!player_cards_array || !cJSON_IsArray(player_cards_array) ||
                !count_item || !cJSON_IsNumber(count_item)) {
                LOG_ERROR("handle_websocket_game_action: set_test_cards 玩家%d数据无效", player);
                cJSON_Delete(json);
                return;
            }
            
            int count = (int)count_item->valuedouble;
            if (count < 0 || count > 17) {
                LOG_ERROR("handle_websocket_game_action: set_test_cards 玩家%d手牌数量无效, count=%d", player, count);
                cJSON_Delete(json);
                return;
            }
            
            player_card_counts[player] = count;
            
            int array_size = cJSON_GetArraySize(player_cards_array);
            if (array_size < count) {
                LOG_ERROR("handle_websocket_game_action: set_test_cards 玩家%d手牌数组大小不足, size=%d, count=%d", 
                         player, array_size, count);
                cJSON_Delete(json);
                return;
            }
            
            for (int i = 0; i < count; i++) {
                cJSON *card_item = cJSON_GetArrayItem(player_cards_array, i);
                if (!card_item || !cJSON_IsNumber(card_item)) {
                    LOG_ERROR("handle_websocket_game_action: set_test_cards 玩家%d手牌%d无效", player, i);
                    cJSON_Delete(json);
                    return;
                }
                player_cards[player][i] = (uint8_t)card_item->valuedouble;
            }
        }
        
        // 解析底牌
        for (int i = 0; i < 3; i++) {
            cJSON *card_item = cJSON_GetArrayItem(bottom_cards_json, i);
            if (!card_item || !cJSON_IsNumber(card_item)) {
                LOG_ERROR("handle_websocket_game_action: set_test_cards 底牌%d无效", i);
                cJSON_Delete(json);
                return;
            }
            bottom_cards[i] = (uint8_t)card_item->valuedouble;
        }
        
        // 调用游戏服务函数设置测试牌
        int ret = game_service_set_test_cards(room_id, player_cards, player_card_counts, bottom_cards);
        if (ret == 0) {
            LOG_INFO("handle_websocket_game_action: set_test_cards 成功");
            
            // 发送成功消息
            cJSON *success_json = cJSON_CreateObject();
            if (success_json) {
                cJSON_AddStringToObject(success_json, "type", "set_test_cards_success");
                cJSON_AddNumberToObject(success_json, "room_id", (double)room_id);
                char *success_str = cJSON_Print(success_json);
                if (success_str) {
                    server_send_game_message_to_user(uid, success_str);
                    free(success_str);
                }
                cJSON_Delete(success_json);
            }
            
            // 重新发送手牌给所有玩家
            Room room = {0};
            if (room_store_get(room_id, &room) == 0) {
                for (int i = 0; i < room.player_count; i++) {
                    game_service_send_hand_cards(room_id, room.player_ids[i]);
                }
            }
        } else {
            LOG_ERROR("handle_websocket_game_action: set_test_cards 失败");
            
            // 发送失败消息
            cJSON *fail_json = cJSON_CreateObject();
            if (fail_json) {
                cJSON_AddStringToObject(fail_json, "type", "set_test_cards_failed");
                cJSON_AddNumberToObject(fail_json, "room_id", (double)room_id);
                cJSON_AddStringToObject(fail_json, "message", "设置测试牌失败");
                char *fail_str = cJSON_Print(fail_json);
                if (fail_str) {
                    server_send_game_message_to_user(uid, fail_str);
                    free(fail_str);
                }
                cJSON_Delete(fail_json);
            }
        }
    } else if (strcmp(action, "bid_score") == 0) {
        cJSON *score_json = cJSON_GetObjectItemCaseSensitive(json, "score");
        if (score_json && cJSON_IsNumber(score_json)) {
            int score = (int)score_json->valuedouble;
            // game_service_bid_score(room_id, uid, score);
            LOG_INFO("handle_websocket_game_action: bid_score (待实现), score=%d", score);
        }
    } else {
        LOG_WARN("handle_websocket_game_action: 未知的 action: %s", action);
    }
    
    cJSON_Delete(json);
}

// 下注处理
void handle_websocket_game_bet(uint64_t uid, uint64_t room_id, const char *json_payload) {
    if (!json_payload) {
        LOG_ERROR("handle_websocket_game_bet: 无效参数");
        return;
    }
    
    cJSON *json = cJSON_Parse(json_payload);
    if (!json) {
        LOG_ERROR("handle_websocket_game_bet: JSON 解析失败");
        return;
    }
    
    cJSON *amount_json = cJSON_GetObjectItemCaseSensitive(json, "amount");
    if (amount_json && cJSON_IsNumber(amount_json)) {
        int amount = (int)amount_json->valuedouble;
        LOG_INFO("handle_websocket_game_bet: uid=%lu, room_id=%lu, amount=%d", 
                 uid, room_id, amount);
        
        // TODO: 调用游戏服务函数
        // game_service_bet(room_id, uid, amount);
        
        // 可选：广播游戏状态更新
        // char *state_json = ...;
        // server_send_game_message(room_id, uid, state_json);
    } else {
        LOG_ERROR("handle_websocket_game_bet: 缺少 amount 字段");
    }
    
    cJSON_Delete(json);
}

// 跟注处理
void handle_websocket_game_call(uint64_t uid, uint64_t room_id, const char *json_payload) {
    LOG_INFO("handle_websocket_game_call: uid=%lu, room_id=%lu", uid, room_id);
    // TODO: 实现跟注逻辑
    // game_service_call(room_id, uid);
}

// 加注处理
void handle_websocket_game_raise(uint64_t uid, uint64_t room_id, const char *json_payload) {
    if (!json_payload) {
        LOG_ERROR("handle_websocket_game_raise: 无效参数");
        return;
    }
    
    cJSON *json = cJSON_Parse(json_payload);
    if (!json) {
        LOG_ERROR("handle_websocket_game_raise: JSON 解析失败");
        return;
    }
    
    cJSON *amount_json = cJSON_GetObjectItemCaseSensitive(json, "amount");
    if (amount_json && cJSON_IsNumber(amount_json)) {
        int amount = (int)amount_json->valuedouble;
        LOG_INFO("handle_websocket_game_raise: uid=%lu, room_id=%lu, amount=%d", 
                 uid, room_id, amount);
        // TODO: 实现加注逻辑
        // game_service_raise(room_id, uid, amount);
    }
    
    cJSON_Delete(json);
}

// 弃牌处理
void handle_websocket_game_fold(uint64_t uid, uint64_t room_id, const char *json_payload) {
    LOG_INFO("handle_websocket_game_fold: uid=%lu, room_id=%lu", uid, room_id);
    // TODO: 实现弃牌逻辑
    // game_service_fold(room_id, uid);
}

// 过牌处理
void handle_websocket_game_check(uint64_t uid, uint64_t room_id, const char *json_payload) {
    LOG_INFO("handle_websocket_game_check: uid=%lu, room_id=%lu", uid, room_id);
    // TODO: 实现过牌逻辑
    // game_service_check(room_id, uid);
}

// 获取游戏状态
void handle_websocket_game_state(uint64_t uid, uint64_t room_id, const char *json_payload) {
    LOG_INFO("handle_websocket_game_state: uid=%lu, room_id=%lu", uid, room_id);
    
    // TODO: 实现游戏状态获取
    // GameState state = {0};
    // if (game_service_get_state(room_id, &state) == 0) {
        // 构建响应 JSON
        cJSON *response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "type", "game_state");
        cJSON_AddNumberToObject(response, "room_id", (double)room_id);
        // TODO: 添加游戏状态字段
        
        char *response_json = cJSON_Print(response);
        if (response_json) {
            // 发送给请求的玩家
            server_send_game_message_to_user(uid, response_json);
            free(response_json);
        }
        cJSON_Delete(response);
    // }
}

// 获取手牌
void handle_websocket_game_hand(uint64_t uid, uint64_t room_id, const char *json_payload) {
    LOG_INFO("handle_websocket_game_hand: uid=%lu, room_id=%lu", uid, room_id);
    
    // 获取玩家手牌
    uint8_t *cards = NULL;
    int count = 0;
    if (game_service_get_hand_cards(room_id, uid, &cards, &count) == 0 && cards) {
        // 构建响应 JSON
        cJSON *response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "type", "game_hand");
        cJSON_AddNumberToObject(response, "room_id", (double)room_id);
        
        cJSON *cards_array = cJSON_CreateArray();
        for (int i = 0; i < count; i++) {
            cJSON_AddItemToArray(cards_array, cJSON_CreateNumber(cards[i]));
        }
        cJSON_AddItemToObject(response, "cards", cards_array);
        
        char *response_json = cJSON_Print(response);
        if (response_json) {
            // 发送给请求的玩家（手牌是私密的，只发送给玩家自己）
            server_send_game_message_to_user(uid, response_json);
            free(response_json);
        }
        cJSON_Delete(response);
        
        // 释放手牌数组
        if (cards) {
            free(cards);
        }
    }
}

// 聊天消息处理
void handle_websocket_chat(uint64_t uid, uint64_t room_id, const char *json_payload) {
    if (!json_payload) {
        LOG_ERROR("handle_websocket_chat: 无效参数");
        return;
    }
    
    cJSON *json = cJSON_Parse(json_payload);
    if (!json) {
        LOG_ERROR("handle_websocket_chat: JSON 解析失败");
        return;
    }
    
    cJSON *message_json = cJSON_GetObjectItemCaseSensitive(json, "message");
    if (message_json && cJSON_IsString(message_json)) {
        const char *message = message_json->valuestring;
        LOG_INFO("handle_websocket_chat: uid=%lu, room_id=%lu, message=%s", 
                 uid, room_id, message);
        
        // 构建聊天消息响应
        cJSON *response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "type", "chat");
        cJSON_AddNumberToObject(response, "uid", (double)uid);
        cJSON_AddStringToObject(response, "message", message);
        cJSON_AddNumberToObject(response, "timestamp", (double)time(NULL));
        
        char *response_json = cJSON_Print(response);
        if (response_json) {
            // 广播给房间内所有玩家（包括发送者，使用 sender_uid = 0 表示发送给所有人）
            server_send_game_message(room_id, 0, response_json);
            free(response_json);
        }
        cJSON_Delete(response);
    }
    
    cJSON_Delete(json);
}

// 心跳处理
void handle_websocket_ping(uint64_t uid, uint64_t room_id, const char *json_payload) {
    // 心跳消息，可以发送 pong 响应
    LOG_DEBUG("handle_websocket_ping: uid=%lu, room_id=%lu", uid, room_id);
    
    cJSON *response = cJSON_CreateObject();
    cJSON_AddStringToObject(response, "type", "pong");
    cJSON_AddNumberToObject(response, "timestamp", (double)time(NULL));
    
    char *response_json = cJSON_Print(response);
    if (response_json) {
        server_send_game_message_to_user(uid, response_json);
        free(response_json);
    }
    cJSON_Delete(response);
}

// 叫地主处理
void handle_websocket_call_landlord(uint64_t uid, uint64_t room_id, const char *json_payload) {
    if (!json_payload) {
        LOG_ERROR("handle_websocket_call_landlord: 无效参数");
        return;
    }
    
    cJSON *json = cJSON_Parse(json_payload);
    if (!json) {
        LOG_ERROR("handle_websocket_call_landlord: JSON 解析失败");
        return;
    }
    
    cJSON *score_json = cJSON_GetObjectItemCaseSensitive(json, "score");
    if (!score_json || !cJSON_IsNumber(score_json)) {
        LOG_ERROR("handle_websocket_call_landlord: 缺少 score 字段或格式错误");
        cJSON_Delete(json);
        return;
    }
    
    int score = (int)score_json->valuedouble;
    LOG_INFO("handle_websocket_call_landlord: uid=%lu, room_id=%lu, score=%d", uid, room_id, score);
    
    // 调用游戏服务函数
    game_service_call_landlord(room_id, uid, score);
    
    cJSON_Delete(json);
}

// 手牌接收确认
void handle_websocket_hand_received_ack(uint64_t uid, uint64_t room_id, const char *json_payload) {
    LOG_INFO("handle_websocket_hand_received_ack: uid=%lu, room_id=%lu", uid, room_id);
    // 直接调用游戏服务标记ACK
    game_service_on_hand_ack(room_id, uid);
}

