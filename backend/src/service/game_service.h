//
// Created by yiyu on 2025/12/15.
//

#ifndef PUKER_GAME_SERVICE_H
#define PUKER_GAME_SERVICE_H
#include <stdbool.h>
#include <stdint.h>

//=============系统的操作===========
// 初始化牌（创建54张牌）
int game_service_init_cards(uint64_t room_id);

// 洗牌
int game_service_shuffle_cards(uint64_t room_id);

// 发牌,留下3张底牌
int game_service_deal_cards(uint64_t room_id);

// 开始游戏（初始化+洗牌+发牌）
int game_service_start(uint64_t room_id);

// 获取玩家手牌（仅玩家自己可见）
// cards: 输出参数，需要调用者释放
// count: 输出参数，手牌数量
int game_service_get_hand_cards(uint64_t room_id, uint64_t uid, uint8_t **cards, int *count);

// 获取底牌（所有玩家可见）
// cards: 输出参数，需要调用者释放
// count: 输出参数，底牌数量（固定为3）
int game_service_get_bottom_cards(uint64_t room_id, uint8_t **cards, int *count);

// 发送手牌给玩家（WebSocket升级后调用）
// room_id: 房间ID
// uid: 玩家ID
// 返回0表示成功，-1表示失败
int game_service_send_hand_cards(uint64_t room_id, uint64_t uid);

// 叫地主
// room_id: 房间ID
// uid: 玩家ID
// score: 叫分（1-3，0表示不叫）
// 返回0表示成功，-1表示失败
int game_service_call_landlord(uint64_t room_id, uint64_t uid, int score);

// 抢地主
// room_id: 房间ID
// uid: 玩家ID
// score: 抢分（1-3，0表示不抢）
// 返回0表示成功，-1表示失败
int game_service_rob_landlord(uint64_t room_id, uint64_t uid, int score);

// 启动玩家操作计时器
// room_id: 房间ID
// player_index: 玩家索引（0-2）
// 返回0表示成功，-1表示失败
int game_service_start_timer(uint64_t room_id, int player_index);

// 停止玩家操作计时器
// room_id: 房间ID
// 返回0表示成功，-1表示失败
int game_service_stop_timer(uint64_t room_id);

// 检查并处理超时的玩家（需要在主循环中定期调用）
// 返回处理的房间数量
int game_service_check_timeouts(void);

// 玩家跳过操作（超时或主动跳过）
// room_id: 房间ID
// uid: 玩家ID
// 返回0表示成功，-1表示失败
int game_service_player_pass(uint64_t room_id, uint64_t uid);

// 广播倒计时给所有正在游戏的房间（需要在主循环中定期调用）
// 返回广播的房间数量
int game_service_broadcast_timers(void);

// 玩家确认已收到手牌（用于重发牌后等待全部确认再开始叫地主）
int game_service_on_hand_ack(uint64_t room_id, uint64_t uid);

// 玩家出牌
// room_id: 房间ID
// uid: 玩家ID
// cards: 要出的牌数组
// card_count: 牌的数量
// 返回0表示成功，-1表示失败
int game_service_play_cards(uint64_t room_id, uint64_t uid, const uint8_t *cards, int card_count);

// 处理玩家断开连接（WebSocket断开时调用）
// room_id: 房间ID
// uid: 玩家ID
// 返回0表示成功，-1表示失败
int game_service_on_player_disconnect(uint64_t room_id, uint64_t uid);

// 设置测试牌（用于测试出牌逻辑）
// room_id: 房间ID
// player_cards: 三个玩家的手牌数组，每个玩家最多17张牌
// player_card_counts: 三个玩家的手牌数量数组
// bottom_cards: 底牌数组（3张）
// 返回0表示成功，-1表示失败
int game_service_set_test_cards(uint64_t room_id, 
                                 const uint8_t player_cards[3][17],
                                 const int player_card_counts[3],
                                 const uint8_t bottom_cards[3]);

// 玩家投票继续游戏（需要3个人都投票才能开始）
// room_id: 房间ID
// uid: 玩家ID
// 返回0表示成功，-1表示失败
int game_service_vote_continue_game(uint64_t room_id, uint64_t uid);

// 玩家退出游戏（游戏结束后退出）
// room_id: 房间ID
// uid: 玩家ID
// 返回0表示成功，-1表示失败
int game_service_exit_game(uint64_t room_id, uint64_t uid);

#endif //PUKER_GAME_SERVICE_H