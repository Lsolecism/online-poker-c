//
// Created by yiyu on 2025/12/15.
//

#include "game_service.h"
#include "../storage/room_store.h"
#include "../core/server.h"
#include "../utils/log.h"
#include "user_service.h"
#include "room_service.h"
#include <cJSON.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <pthread.h>

// 游戏阶段枚举
typedef enum {
    GAME_PHASE_WAITING = 0,      // 等待开始
    GAME_PHASE_CALL_LANDLORD,    // 叫地主阶段
    GAME_PHASE_ROB_LANDLORD,     // 抢地主阶段
    GAME_PHASE_PLAYING           // 出牌阶段
} GamePhase;

// 牌型枚举
typedef enum {
    CARD_TYPE_INVALID = 0,       // 无效牌型
    CARD_TYPE_SINGLE,            // 单张
    CARD_TYPE_PAIR,              // 对子
    CARD_TYPE_TRIPLE,            // 三张
    CARD_TYPE_STRAIGHT,          // 顺子
    CARD_TYPE_PAIR_SEQUENCE,     // 连对
    CARD_TYPE_TRIPLE_SEQUENCE,   // 飞机（三顺）
    CARD_TYPE_TRIPLE_WITH_ONE,   // 三带一
    CARD_TYPE_TRIPLE_WITH_PAIR,  // 三带一对
    CARD_TYPE_BOMB,              // 炸弹
    CARD_TYPE_ROCKET,            // 火箭（大王+小王）
    CARD_TYPE_TRIPLE_SEQUENCE_WITH_ONE,  // 飞机带单张
    CARD_TYPE_TRIPLE_SEQUENCE_WITH_PAIR  // 飞机带对子
} CardType;

// 牌型信息结构
typedef struct {
    CardType type;               // 牌型
    int main_rank;               // 主牌点数（用于比较）
    int card_count;              // 牌数
    int triple_count;            // 三张的数量（用于飞机）
} CardPattern;

// 游戏状态存储（房间ID -> 游戏状态）
#define MAX_GAME_ROOMS 1000
#define PLAYER_TIMEOUT_SECONDS 20  // 玩家操作超时时间（秒）

typedef struct {
    uint64_t room_id;
    uint8_t deck[54];           // 完整牌堆（54张）
    uint8_t player_cards[3][17]; // 三个玩家的手牌（每人17张）
    uint8_t bottom_cards[3];     // 3张底牌
    int player_card_count[3];   // 每个玩家的手牌数量
    int deck_pos;               // 当前发牌位置
    bool initialized;           // 是否已初始化
    
    // 游戏阶段和计时器
    GamePhase phase;            // 当前游戏阶段
    int current_player_index;   // 当前操作的玩家索引（0-2）
    time_t timer_start_time;    // 计时器开始时间（0表示未启动）
    bool timer_active;          // 计时器是否激活
    
    // 叫地主阶段相关
    int call_start_player_index; // 叫地主起始玩家索引（随机选择）
    int call_round;              // 当前叫分轮次（1-4，对应1-4分）
    int player_scores[3];        // 每个玩家的累计分数
    int player_first_score_round[3]; // 每个玩家首次达到当前最高分的轮次（用于同分判断）
    int landlord_index;          // 地主玩家索引（-1表示未确定）
    int landlord_score;          // 地主的叫分（用于计算倍率，1-4分）
    bool call_phase_finished;   // 叫地主阶段是否结束
    bool game_finished;          // 游戏是否已结束
    // 手牌ACK
    bool waiting_hand_ack;       // 是否等待所有玩家确认收到手牌
    int hand_ack_bitmap;         // 3位位图，bit0-2分别代表玩家0-2
    int hand_ack_count;          // 已收到ACK的玩家数量
    
    // 出牌阶段相关
    uint8_t last_played_cards[20]; // 上次出的牌（最多20张）
    int last_played_count;         // 上次出的牌数量
    uint64_t last_played_uid;      // 上次出牌的玩家UID
    CardPattern last_played_pattern; // 上次出的牌的牌型
    int consecutive_pass_count;    // 连续"不要"的次数（当达到2时，清除上次出牌限制）
    
    // 玩家在线状态（3位位图，bit0-2分别代表玩家0-2，1表示在线，0表示离线）
    int player_online_bitmap;      // 玩家在线状态位图
    
    // 继续游戏投票（3位位图，bit0-2分别代表玩家0-2，1表示已投票继续，0表示未投票）
    int continue_game_bitmap;      // 继续游戏投票位图
    int continue_game_count;       // 已投票继续的玩家数量
} GameRoomState;

static GameRoomState g_game_rooms[MAX_GAME_ROOMS] = {0};
static pthread_mutex_t g_game_rooms_mutex = PTHREAD_MUTEX_INITIALIZER;

// 前置声明（避免 C 的隐式声明导致编译错误）
static GameRoomState* get_game_state(uint64_t room_id);
static int start_call_landlord_phase(uint64_t room_id);
static int game_service_continue_game_internal(uint64_t room_id);
int game_service_on_hand_ack(uint64_t room_id, uint64_t uid);

// 三人都不叫：重新洗牌发牌并重启叫地主阶段
static int restart_call_landlord_due_to_all_pass(uint64_t room_id) {
    GameRoomState *state = get_game_state(room_id);
    if (!state || !state->initialized) {
        return -1;
    }

    // 停止计时器
    game_service_stop_timer(room_id);

    LOG_INFO("restart_call_landlord_due_to_all_pass: 三人都不叫，重新洗牌发牌并重启叫地主阶段, room_id=%lu", room_id);

    // 重新洗牌和发牌
    if (game_service_shuffle_cards(room_id) != 0 || game_service_deal_cards(room_id) != 0) {
        LOG_ERROR("restart_call_landlord_due_to_all_pass: 洗牌/发牌失败, room_id=%lu", room_id);
        return -1;
    }

    // 广播重新洗牌消息
    cJSON *json = cJSON_CreateObject();
    if (json) {
        cJSON_AddStringToObject(json, "type", "reshuffle_cards");
        cJSON_AddNumberToObject(json, "room_id", (double)room_id);
        char *json_str = cJSON_Print(json);
        if (json_str) {
            server_send_game_message(room_id, 0, json_str);
            free(json_str);
        }
        cJSON_Delete(json);
    }

    // 重新发送手牌给所有玩家
    Room room = {0};
    if (room_store_get(room_id, &room) == 0) {
        for (int i = 0; i < room.player_count; i++) {
            game_service_send_hand_cards(room_id, room.player_ids[i]);
        }
    } else {
        LOG_ERROR("restart_call_landlord_due_to_all_pass: 获取房间信息失败, room_id=%lu", room_id);
        return -1;
    }

    // 设置等待手牌ACK标志，待全部收到后再开始叫地主阶段
    pthread_mutex_lock(&g_game_rooms_mutex);
    state->waiting_hand_ack = true;
    state->hand_ack_bitmap = 0;
    state->hand_ack_count = 0;
    pthread_mutex_unlock(&g_game_rooms_mutex);
    return 0;
}

// 初始化54张牌（1-52是普通牌，53是小王，54是大王）
static void init_deck(uint8_t *deck) {
    for (int i = 0; i < 52; i++) {
        deck[i] = i + 1;  // 1-52
    }
    deck[52] = 53;  // 小王
    deck[53] = 54;  // 大王
}

// 洗牌（Fisher-Yates算法）
static void shuffle_deck(uint8_t *deck, int size) {
    for (int i = size - 1; i > 0; i--) {
        int j = rand() % (i + 1);
        uint8_t temp = deck[i];
        deck[i] = deck[j];
        deck[j] = temp;
    }
}

// 获取牌的点数（rank）
// 牌编码：1-52是普通牌（每4张是同一个点数，不同花色），53是小王，54是大王
// 点数映射（用于比较大小）：3=1, 4=2, 5=3, 6=4, 7=5, 8=6, 9=7, 10=8, J=9, Q=10, K=11, A=12, 2=13, 小王=14, 大王=15
// 大小顺序：大王(15) > 小王(14) > 2(13) > A(12) > K(11) > Q(10) > J(9) > 10(8) > 9(7) > 8(6) > 7(5) > 6(4) > 5(3) > 4(2) > 3(1)
// 假设1-52的编码：1-4=3, 5-8=4, 9-12=5, 13-16=6, 17-20=7, 21-24=8, 25-28=9, 29-32=10, 33-36=J, 37-40=Q, 41-44=K, 45-48=A, 49-52=2
static int get_card_rank(uint8_t card) {
    if (card == 53) return 14;  // 小王
    if (card == 54) return 15;  // 大王
    if (card < 1 || card > 52) return 0;  // 无效
    
    // 1-52: 每4张是同一个点数
    // (card - 1) / 4 得到点数索引 (0-12)
    // 0->3(rank=1), 1->4(rank=2), 2->5(rank=3), ..., 10->K(rank=11), 11->A(rank=12), 12->2(rank=13)
    int index = (card - 1) / 4;  // 0-12
    return index + 1;  // 1-13 对应 3(最小)到2(较大)
}

// 比较两个点数（用于排序）
static int compare_rank(const void *a, const void *b) {
    int rank_a = get_card_rank(*(uint8_t*)a);
    int rank_b = get_card_rank(*(uint8_t*)b);
    return rank_a - rank_b;
}

// 统计每个点数的数量
static void count_ranks(const uint8_t *cards, int count, int *rank_count) {
    for (int i = 0; i < 16; i++) rank_count[i] = 0;  // 0-15，实际使用1-15
    for (int i = 0; i < count; i++) {
        int rank = get_card_rank(cards[i]);
        if (rank > 0 && rank <= 15) {
            rank_count[rank]++;
        }
    }
}

// 识别牌型
// 注意：按照优先级顺序检查，避免误判
static CardPattern identify_card_pattern(const uint8_t *cards, int count) {
    CardPattern pattern = {CARD_TYPE_INVALID, 0, count, 0};
    
    if (count <= 0 || !cards || count > 20) {
        return pattern;
    }
    
    // 统计每个点数的数量
    int rank_count[16] = {0};  // 0-15，实际使用1-15
    count_ranks(cards, count, rank_count);
    
    LOG_DEBUG("identify_card_pattern: 开始识别牌型, count=%d", count);
    
    // 1. 火箭（大王+小王）- 最高优先级，必须先检查
    // 火箭是最大的牌型，可以压过包括炸弹在内的一切
    if (count == 2) {
        int rank1 = get_card_rank(cards[0]);
        int rank2 = get_card_rank(cards[1]);
        if ((rank1 == 14 && rank2 == 15) || (rank1 == 15 && rank2 == 14)) {
            pattern.type = CARD_TYPE_ROCKET;
            pattern.main_rank = 15;  // 火箭的main_rank设为15（最大）
            LOG_DEBUG("identify_card_pattern: 识别为火箭（大王+小王，最大牌型）");
            return pattern;
        }
    }
    
    // 2. 炸弹（四张相同点数）- 第二优先级
    // 炸弹可以压过除火箭外的一切牌型
    for (int i = 1; i <= 13; i++) {
        if (rank_count[i] == 4) {
            pattern.type = CARD_TYPE_BOMB;
            pattern.main_rank = i;  // 炸弹的main_rank是点数，用于炸弹之间比较大小
            LOG_DEBUG("identify_card_pattern: 识别为炸弹, rank=%d (对应点数: %s)", i,
                     i == 1 ? "3" : i == 2 ? "4" : i == 3 ? "5" : i == 4 ? "6" : 
                     i == 5 ? "7" : i == 6 ? "8" : i == 7 ? "9" : i == 8 ? "10" : 
                     i == 9 ? "J" : i == 10 ? "Q" : i == 11 ? "K" : i == 12 ? "A" : "2");
            return pattern;
        }
    }
    
    // 3. 单张
    if (count == 1) {
        pattern.type = CARD_TYPE_SINGLE;
        pattern.main_rank = get_card_rank(cards[0]);
        return pattern;
    }
    
    // 4. 对子
    if (count == 2) {
        // 打印调试信息
        LOG_DEBUG("identify_card_pattern: 检查对子, cards[0]=%d (rank=%d), cards[1]=%d (rank=%d)", 
                 cards[0], get_card_rank(cards[0]), cards[1], get_card_rank(cards[1]));
        // 打印rank_count数组用于调试
        char rank_count_str[200] = {0};
        for (int i = 1; i <= 13; i++) {
            if (rank_count[i] > 0) {
                char buf[20];
                snprintf(buf, sizeof(buf), "rank[%d]=%d ", i, rank_count[i]);
                strncat(rank_count_str, buf, sizeof(rank_count_str) - strlen(rank_count_str) - 1);
            }
        }
        LOG_DEBUG("identify_card_pattern: rank_count数组: %s", rank_count_str);
        // 使用 rank_count 数组来识别对子，更可靠
        for (int i = 1; i <= 13; i++) {  // 不能是大小王（14-15）
            if (rank_count[i] == 2) {
                pattern.type = CARD_TYPE_PAIR;
                pattern.main_rank = i;
                LOG_DEBUG("identify_card_pattern: 识别为对子, rank=%d (对应点数: %s)", i, 
                         i == 1 ? "3" : i == 2 ? "4" : i == 3 ? "5" : i == 4 ? "6" : 
                         i == 5 ? "7" : i == 6 ? "8" : i == 7 ? "9" : i == 8 ? "10" : 
                         i == 9 ? "J" : i == 10 ? "Q" : i == 11 ? "K" : i == 12 ? "A" : "2");
                return pattern;
            }
        }
        LOG_DEBUG("identify_card_pattern: 两张牌但不是对子, rank_count检查失败");
    }
    
    // 5. 三张
    if (count == 3) {
        int rank1 = get_card_rank(cards[0]);
        int rank2 = get_card_rank(cards[1]);
        int rank3 = get_card_rank(cards[2]);
        if (rank1 == rank2 && rank2 == rank3 && rank1 >= 1 && rank1 <= 13) {
            pattern.type = CARD_TYPE_TRIPLE;
            pattern.main_rank = rank1;
            return pattern;
        }
    }
    
    // 6. 三带一（4张牌：3张相同 + 1张不同）
    if (count == 4) {
        // 先检查是否是炸弹（4张相同）
        bool is_bomb = false;
        for (int i = 1; i <= 13; i++) {
            if (rank_count[i] == 4) {
                is_bomb = true;
                break;
            }
        }
        // 如果不是炸弹，检查是否是三带一
        if (!is_bomb) {
            for (int i = 1; i <= 15; i++) {  // 包括大小王（14-15）
                if (rank_count[i] == 3) {
                    // 确保还有一张不同的牌
                    bool has_single = false;
                    for (int j = 1; j <= 15; j++) {
                        if (j != i && rank_count[j] == 1) {
                            has_single = true;
                            break;
                        }
                    }
                    if (has_single) {
                        pattern.type = CARD_TYPE_TRIPLE_WITH_ONE;
                        pattern.main_rank = i;
                        return pattern;
                    }
                }
            }
        }
    }
    
    // 7. 三带一对
    if (count == 5) {
        for (int i = 1; i <= 13; i++) {
            if (rank_count[i] == 3) {
                for (int j = 1; j <= 13; j++) {
                    if (j != i && rank_count[j] == 2) {
                        pattern.type = CARD_TYPE_TRIPLE_WITH_PAIR;
                        pattern.main_rank = i;
                        return pattern;
                    }
                }
            }
        }
    }
    
    // 8. 顺子（至少5张连续单牌，2和大小王不能加入）
    // 顺子只能从3开始，到A结束（rank 1-12），不能包含2（rank 13）
    // 注意：需要在飞机带单张之前检查，避免误判
    if (count >= 5 && count <= 12) {  // 顺子最多12张（3到A）
        // 首先检查是否都不超过A（rank 12），且没有2（rank 13）和大小王（rank 14-15）
        bool all_valid = true;
        for (int i = 0; i < count; i++) {
            int rank = get_card_rank(cards[i]);
            if (rank < 1 || rank > 12) {  // 只能包含 3-A（rank 1-12）
                all_valid = false;
                break;
            }
        }
        
        if (all_valid) {
            // 检查是否每个点数只有一张
            bool all_single = true;
            for (int i = 1; i <= 12; i++) {
                if (rank_count[i] > 1) {
                    all_single = false;
                    break;
                }
            }
            
            if (all_single) {
                // 找出最小和最大的rank
                int min_rank = 20, max_rank = 0;
                for (int i = 1; i <= 12; i++) {
                    if (rank_count[i] > 0) {
                        if (i < min_rank) min_rank = i;
                        if (i > max_rank) max_rank = i;
                    }
                }
                
                // 检查是否连续（max_rank - min_rank + 1 应该等于 count）
                if (max_rank - min_rank + 1 == count && max_rank - min_rank >= 4) {  // 至少5张
                    pattern.type = CARD_TYPE_STRAIGHT;
                    pattern.main_rank = max_rank;
                    LOG_DEBUG("identify_card_pattern: 识别为顺子, min_rank=%d, max_rank=%d, count=%d", 
                             min_rank, max_rank, count);
                    return pattern;
                }
            }
        }
    }
    
    // 9. 连对（至少3对连续对子）
    if (count >= 6 && count % 2 == 0) {
        int pair_count = 0;
        int min_pair_rank = 20, max_pair_rank = 0;
        for (int i = 1; i <= 13; i++) {
            if (rank_count[i] == 2) {
                pair_count++;
                if (i < min_pair_rank) min_pair_rank = i;
                if (i > max_pair_rank) max_pair_rank = i;
            } else if (rank_count[i] > 0) {
                pair_count = -1;  // 标记失败
                break;
            }
        }
        // 连对不能包含2（rank 13），只能从3到A（rank 1-12）
        if (pair_count >= 3 && max_pair_rank - min_pair_rank == pair_count - 1 && 
            max_pair_rank <= 12) {  // 不能包含2（rank 13）
            pattern.type = CARD_TYPE_PAIR_SEQUENCE;
            pattern.main_rank = max_pair_rank;
            return pattern;
        }
    }
    
    // 10. 飞机（三顺，至少2组连续三张）
    if (count >= 6 && count % 3 == 0) {
        int triple_count = 0;
        int min_triple_rank = 20, max_triple_rank = 0;
        for (int i = 1; i <= 13; i++) {
            if (rank_count[i] == 3) {
                triple_count++;
                if (i < min_triple_rank) min_triple_rank = i;
                if (i > max_triple_rank) max_triple_rank = i;
            } else if (rank_count[i] > 0) {
                triple_count = -1;
                break;
            }
        }
        // 飞机不能包含2（rank 13），只能从3到A（rank 1-12）
        if (triple_count >= 2 && max_triple_rank - min_triple_rank == triple_count - 1 && 
            max_triple_rank <= 12) {  // 不能包含2（rank 13）
            pattern.type = CARD_TYPE_TRIPLE_SEQUENCE;
            pattern.main_rank = max_triple_rank;
            pattern.triple_count = triple_count;
            return pattern;
        }
    }
    
    // 11. 飞机带单张（必须在检查顺子之后，避免误判）
    if (count >= 8 && count % 4 == 0) {
        int triple_count = count / 4;
        if (triple_count >= 2 && triple_count <= 5) {  // 飞机最多5组
            // 找出所有三张的点数
            int triple_ranks[10];
            int triple_idx = 0;
            for (int i = 1; i <= 13; i++) {
                if (rank_count[i] == 3) {
                    if (triple_idx >= 10) {
                        triple_idx = -1;  // 超出范围
                        break;
                    }
                    triple_ranks[triple_idx++] = i;
                }
            }
            if (triple_idx == triple_count) {
                // 对三张的点数排序（冒泡排序）
                for (int i = 0; i < triple_count - 1; i++) {
                    for (int j = i + 1; j < triple_count; j++) {
                        if (triple_ranks[i] > triple_ranks[j]) {
                            int temp = triple_ranks[i];
                            triple_ranks[i] = triple_ranks[j];
                            triple_ranks[j] = temp;
                        }
                    }
                }
                // 检查是否连续且不包含2（rank 13），只能从3到A（rank 1-12）
                bool is_continuous = true;
                if (triple_ranks[0] < 1 || triple_ranks[triple_count - 1] > 12) {
                    is_continuous = false;  // 超出范围
                } else {
                    for (int i = 1; i < triple_count; i++) {
                        if (triple_ranks[i] - triple_ranks[i-1] != 1) {
                            is_continuous = false;
                            break;
                        }
                    }
                }
                if (is_continuous) {
                    // 检查剩余的是否都是单张（包括大小王）
                    int single_count = 0;
                    bool valid = true;
                    for (int i = 1; i <= 15; i++) {  // 包括大小王（rank 14-15）
                        if (rank_count[i] == 3) continue;
                        if (rank_count[i] == 1) {
                            single_count++;
                        } else if (rank_count[i] > 0) {
                            valid = false;
                            break;
                        }
                    }
                    if (valid && single_count == triple_count) {
                        pattern.type = CARD_TYPE_TRIPLE_SEQUENCE_WITH_ONE;
                        pattern.main_rank = triple_ranks[triple_count - 1];
                        pattern.triple_count = triple_count;
                        LOG_DEBUG("identify_card_pattern: 识别为飞机带单张, triple_count=%d, main_rank=%d", 
                                 triple_count, pattern.main_rank);
                        return pattern;
                    }
                }
            }
        }
    }
    
    // 12. 飞机带对子（必须在检查飞机带单张之后）
    if (count >= 10 && count % 5 == 0) {
        int triple_count = count / 5;
        if (triple_count >= 2 && triple_count <= 4) {  // 飞机带对子最多4组（因为对子不能包含大小王）
            // 找出所有三张的点数
            int triple_ranks[10];
            int triple_idx = 0;
            for (int i = 1; i <= 13; i++) {
                if (rank_count[i] == 3) {
                    if (triple_idx >= 10) {
                        triple_idx = -1;  // 超出范围
                        break;
                    }
                    triple_ranks[triple_idx++] = i;
                }
            }
            if (triple_idx == triple_count) {
                // 对三张的点数排序（冒泡排序）
                for (int i = 0; i < triple_count - 1; i++) {
                    for (int j = i + 1; j < triple_count; j++) {
                        if (triple_ranks[i] > triple_ranks[j]) {
                            int temp = triple_ranks[i];
                            triple_ranks[i] = triple_ranks[j];
                            triple_ranks[j] = temp;
                        }
                    }
                }
                // 检查是否连续且不包含2（rank 13），只能从3到A（rank 1-12）
                bool is_continuous = true;
                if (triple_ranks[0] < 1 || triple_ranks[triple_count - 1] > 12) {
                    is_continuous = false;  // 超出范围
                } else {
                    for (int i = 1; i < triple_count; i++) {
                        if (triple_ranks[i] - triple_ranks[i-1] != 1) {
                            is_continuous = false;
                            break;
                        }
                    }
                }
                if (is_continuous) {
                    // 检查剩余的是否都是对子（不能包含大小王，因为对子必须是两张相同点数的牌）
                    int pair_count = 0;
                    bool valid = true;
                    for (int i = 1; i <= 13; i++) {  // 只检查1-13（3到2），不包括大小王（14-15）
                        if (rank_count[i] == 3) continue;
                        if (rank_count[i] == 2) {
                            pair_count++;
                        } else if (rank_count[i] > 0) {
                            valid = false;
                            break;
                        }
                    }
                    // 检查是否有大小王（不应该有）
                    if (rank_count[14] > 0 || rank_count[15] > 0) {
                        valid = false;
                    }
                    if (valid && pair_count == triple_count) {
                        pattern.type = CARD_TYPE_TRIPLE_SEQUENCE_WITH_PAIR;
                        pattern.main_rank = triple_ranks[triple_count - 1];
                        pattern.triple_count = triple_count;
                        LOG_DEBUG("identify_card_pattern: 识别为飞机带对子, triple_count=%d, main_rank=%d", 
                                 triple_count, pattern.main_rank);
                        return pattern;
                    }
                }
            }
        }
    }
    
    LOG_DEBUG("identify_card_pattern: 无法识别牌型, count=%d", count);
    return pattern;  // 无效牌型
}

// 比较两个牌型，判断新牌型是否能压过旧牌型
// 返回1表示可以压过，0表示不能压过，-1表示错误
static int compare_card_patterns(const CardPattern *new_pattern, const CardPattern *old_pattern) {
    if (!new_pattern || !old_pattern) {
        LOG_WARN("compare_card_patterns: 无效参数");
        return -1;
    }
    
    LOG_DEBUG("compare_card_patterns: 开始比较, new_type=%d main_rank=%d, old_type=%d main_rank=%d", 
             new_pattern->type, new_pattern->main_rank, old_pattern->type, old_pattern->main_rank);
    
    // 1. 火箭可以压过一切（包括炸弹）
    // 火箭是最大的牌型，可以压过包括炸弹在内的任何牌型
    if (new_pattern->type == CARD_TYPE_ROCKET) {
        LOG_DEBUG("compare_card_patterns: 新牌型是火箭（最大牌型），可以压过一切");
        return 1;
    }
    
    // 2. 炸弹可以压过除火箭外的一切
    // 炸弹可以压过除火箭外的所有牌型（包括其他炸弹，通过点数比较）
    if (new_pattern->type == CARD_TYPE_BOMB) {
        if (old_pattern->type == CARD_TYPE_ROCKET) {
            LOG_DEBUG("compare_card_patterns: 炸弹不能压过火箭（火箭是最大牌型）");
            return 0;  // 炸弹不能压过火箭
        }
        if (old_pattern->type == CARD_TYPE_BOMB) {
            // 炸弹之间比较点数（rank值越大，炸弹越大）
            // 例如：四个2(rank=13) > 四个A(rank=12) > 四个K(rank=11) > ... > 四个3(rank=1)
            int result = new_pattern->main_rank > old_pattern->main_rank ? 1 : 0;
            LOG_DEBUG("compare_card_patterns: 炸弹之间比较, new_rank=%d, old_rank=%d, result=%d", 
                     new_pattern->main_rank, old_pattern->main_rank, result);
            return result;
        }
        // 炸弹可以压过除火箭外的所有其他牌型（单张、对子、三张、顺子、连对、飞机、三带一等）
        LOG_DEBUG("compare_card_patterns: 炸弹可以压过非炸弹/火箭牌型");
        return 1;  // 炸弹可以压过其他所有牌型
    }
    
    // 3. 如果旧牌型是火箭或炸弹，新牌型（非火箭/炸弹）不能压过
    // 只有火箭和炸弹可以压过炸弹，其他牌型都不能压过炸弹
    if (old_pattern->type == CARD_TYPE_ROCKET || old_pattern->type == CARD_TYPE_BOMB) {
        LOG_DEBUG("compare_card_patterns: 旧牌型是火箭/炸弹，新牌型（非火箭/炸弹）不能压过");
        return 0;
    }
    
    // 4. 同类牌型比较（必须相同牌型）
    if (new_pattern->type == old_pattern->type) {
        // 4.1 飞机类需要比较三张的数量
        if (new_pattern->type == CARD_TYPE_TRIPLE_SEQUENCE ||
            new_pattern->type == CARD_TYPE_TRIPLE_SEQUENCE_WITH_ONE ||
            new_pattern->type == CARD_TYPE_TRIPLE_SEQUENCE_WITH_PAIR) {
            if (new_pattern->triple_count != old_pattern->triple_count) {
                LOG_DEBUG("compare_card_patterns: 飞机类三张数量不同, new=%d, old=%d", 
                         new_pattern->triple_count, old_pattern->triple_count);
                return 0;  // 三张数量不同，不能比较
            }
        }
        
        // 4.2 顺子、连对需要比较牌数是否相同
        if (new_pattern->type == CARD_TYPE_STRAIGHT || 
            new_pattern->type == CARD_TYPE_PAIR_SEQUENCE) {
            if (new_pattern->card_count != old_pattern->card_count) {
                LOG_DEBUG("compare_card_patterns: 顺子/连对牌数不同, new=%d, old=%d", 
                         new_pattern->card_count, old_pattern->card_count);
                return 0;  // 牌数不同，不能比较
            }
        }
        
        // 4.3 比较主牌点数（rank 值越大，牌越大）
        // 大王(15) > 小王(14) > 2(13) > A(12) > K(11) > ... > 3(1)
        int new_rank = new_pattern->main_rank;
        int old_rank = old_pattern->main_rank;
        int result = new_rank > old_rank ? 1 : 0;
        LOG_DEBUG("compare_card_patterns: 同类牌型比较, new_rank=%d, old_rank=%d, result=%d", 
                 new_rank, old_rank, result);
        return result;
    }
    
    // 5. 不同牌型不能比较（除非是炸弹/火箭，已在上面处理）
    LOG_DEBUG("compare_card_patterns: 不同牌型，不能比较");
    return 0;
}

// 验证玩家手牌中是否包含要出的牌
static bool verify_cards_in_hand(const uint8_t *hand_cards, int hand_count, 
                                  const uint8_t *play_cards, int play_count) {
    if (!hand_cards || !play_cards) {
        LOG_WARN("verify_cards_in_hand: 空指针, hand_cards=%p, play_cards=%p", hand_cards, play_cards);
        return false;
    }
    
    if (play_count <= 0) {
        LOG_WARN("verify_cards_in_hand: 出牌数量无效, play_count=%d", play_count);
        return false;
    }
    
    if (play_count > hand_count) {
        LOG_WARN("verify_cards_in_hand: 出牌数量超过手牌数量, play_count=%d, hand_count=%d", 
                 play_count, hand_count);
        return false;
    }
    
    // 统计手牌中每个牌的数量
    int hand_count_map[55] = {0};  // 1-54
    for (int i = 0; i < hand_count; i++) {
        if (hand_cards[i] >= 1 && hand_cards[i] <= 54) {
            hand_count_map[hand_cards[i]]++;
        } else if (hand_cards[i] != 0) {
            // 0 表示已移除的牌，忽略；其他值表示异常
            LOG_WARN("verify_cards_in_hand: 手牌中有异常值, hand_cards[%d]=%d", i, hand_cards[i]);
        }
    }
    
    // 检查要出的牌是否都在手牌中
    for (int i = 0; i < play_count; i++) {
        if (play_cards[i] < 1 || play_cards[i] > 54) {
            LOG_WARN("verify_cards_in_hand: 要出的牌值无效, play_cards[%d]=%d", i, play_cards[i]);
            return false;
        }
        if (hand_count_map[play_cards[i]] <= 0) {
            LOG_WARN("verify_cards_in_hand: 手牌中没有这张牌, card=%d, hand_count_map[%d]=%d", 
                     play_cards[i], play_cards[i], hand_count_map[play_cards[i]]);
            // 打印手牌统计信息用于调试
            LOG_DEBUG("verify_cards_in_hand: 手牌统计信息 (非零值):");
            for (int j = 1; j <= 54; j++) {
                if (hand_count_map[j] > 0) {
                    LOG_DEBUG("  card=%d, count=%d", j, hand_count_map[j]);
                }
            }
            return false;  // 手牌中没有这张牌
        }
        hand_count_map[play_cards[i]]--;  // 消耗一张
    }
    
    return true;
}

// 获取游戏状态（根据房间ID）
static GameRoomState* get_game_state(uint64_t room_id) {
    if (room_id == 0 || room_id >= MAX_GAME_ROOMS) {
        return NULL;
    }
    
    pthread_mutex_lock(&g_game_rooms_mutex);
    GameRoomState *state = &g_game_rooms[room_id % MAX_GAME_ROOMS];
    
    // 检查是否是同一个房间
    if (state->room_id != room_id) {
        // 新房间，初始化
        memset(state, 0, sizeof(GameRoomState));
        state->room_id = room_id;
        state->phase = GAME_PHASE_WAITING;
        state->current_player_index = -1;
        state->timer_start_time = 0;
        state->timer_active = false;
        state->call_start_player_index = -1;
        state->call_round = 0;
        state->landlord_index = -1;
        state->landlord_score = 0;
        state->call_phase_finished = false;
        state->game_finished = false;
        state->waiting_hand_ack = false;
        state->hand_ack_bitmap = 0;
        state->hand_ack_count = 0;
        state->last_played_count = 0;
        state->last_played_uid = 0;
        state->consecutive_pass_count = 0;
        state->player_online_bitmap = 0;  // 初始所有玩家离线
        state->continue_game_bitmap = 0;
        state->continue_game_count = 0;
        memset(&state->last_played_pattern, 0, sizeof(CardPattern));
        for (int i = 0; i < 3; i++) {
            state->player_scores[i] = 0;
            state->player_first_score_round[i] = -1;
        }
    }
    
    pthread_mutex_unlock(&g_game_rooms_mutex);
    return state;
}

// 初始化牌
int game_service_init_cards(uint64_t room_id) {
    GameRoomState *state = get_game_state(room_id);
    if (!state) {
        LOG_ERROR("game_service_init_cards: 获取游戏状态失败, room_id=%lu", room_id);
        return -1;
    }
    
    init_deck(state->deck);
    state->deck_pos = 0;
    state->initialized = true;
    
    LOG_INFO("game_service_init_cards: 房间%lu初始化牌堆成功", room_id);
    return 0;
}

// 洗牌
int game_service_shuffle_cards(uint64_t room_id) {
    GameRoomState *state = get_game_state(room_id);
    if (!state || !state->initialized) {
        LOG_ERROR("game_service_shuffle_cards: 游戏状态无效, room_id=%lu", room_id);
        return -1;
    }
    
    shuffle_deck(state->deck, 54);
    state->deck_pos = 0;
    
    LOG_INFO("game_service_shuffle_cards: 房间%lu洗牌成功", room_id);
    return 0;
}

// 发牌,留下3张底牌
int game_service_deal_cards(uint64_t room_id) {
    GameRoomState *state = get_game_state(room_id);
    if (!state || !state->initialized) {
        LOG_ERROR("game_service_deal_cards: 游戏状态无效, room_id=%lu", room_id);
        return -1;
    }
    
    // 重置发牌位置
    state->deck_pos = 0;
    
    // 给三个玩家发牌，每人17张
    for (int player = 0; player < 3; player++) {
        for (int i = 0; i < 17; i++) {
            state->player_cards[player][i] = state->deck[state->deck_pos++];
        }
        state->player_card_count[player] = 17;
    }
    
    // 留下3张底牌
    for (int i = 0; i < 3; i++) {
        state->bottom_cards[i] = state->deck[state->deck_pos++];
    }
    
    LOG_INFO("game_service_deal_cards: 房间%lu发牌完成，每人17张，底牌3张", room_id);
    return 0;
}

// 设置测试牌（用于测试出牌逻辑）
int game_service_set_test_cards(uint64_t room_id, 
                                 const uint8_t player_cards[3][17],
                                 const int player_card_counts[3],
                                 const uint8_t bottom_cards[3]) {
    GameRoomState *state = get_game_state(room_id);
    if (!state) {
        LOG_ERROR("game_service_set_test_cards: 获取游戏状态失败, room_id=%lu", room_id);
        return -1;
    }
    
    // 获取房间信息
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("game_service_set_test_cards: 获取房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    if (room.player_count != 3) {
        LOG_ERROR("game_service_set_test_cards: 房间玩家数量不正确, room_id=%lu, count=%d", room_id, room.player_count);
        return -1;
    }
    
    pthread_mutex_lock(&g_game_rooms_mutex);
    
    // 初始化牌堆（标记为已初始化）
    state->initialized = true;
    state->deck_pos = 54;  // 标记为已发完
    
    // 设置三个玩家的手牌
    for (int player = 0; player < 3; player++) {
        int card_count = player_card_counts[player];
        if (card_count < 0 || card_count > 17) {
            pthread_mutex_unlock(&g_game_rooms_mutex);
            LOG_ERROR("game_service_set_test_cards: 玩家%d手牌数量无效, count=%d", player, card_count);
            return -1;
        }
        
        // 清空手牌
        memset(state->player_cards[player], 0, sizeof(state->player_cards[player]));
        state->player_card_count[player] = 0;
        
        // 复制手牌
        for (int i = 0; i < card_count; i++) {
            if (player_cards[player][i] < 1 || player_cards[player][i] > 54) {
                pthread_mutex_unlock(&g_game_rooms_mutex);
                LOG_ERROR("game_service_set_test_cards: 玩家%d手牌%d无效, card=%d", player, i, player_cards[player][i]);
                return -1;
            }
            state->player_cards[player][i] = player_cards[player][i];
        }
        state->player_card_count[player] = card_count;
        
        LOG_INFO("game_service_set_test_cards: 玩家%d手牌设置完成, count=%d", player, card_count);
    }
    
    // 设置底牌
    for (int i = 0; i < 3; i++) {
        if (bottom_cards[i] < 1 || bottom_cards[i] > 54) {
            pthread_mutex_unlock(&g_game_rooms_mutex);
            LOG_ERROR("game_service_set_test_cards: 底牌%d无效, card=%d", i, bottom_cards[i]);
            return -1;
        }
        state->bottom_cards[i] = bottom_cards[i];
    }
    
    pthread_mutex_unlock(&g_game_rooms_mutex);
    
    LOG_INFO("game_service_set_test_cards: 房间%lu测试牌设置完成", room_id);
    return 0;
}

// 开始叫地主阶段
static int start_call_landlord_phase(uint64_t room_id) {
    GameRoomState *state = get_game_state(room_id);
    if (!state || !state->initialized) {
        return -1;
    }
    
    // 获取房间信息
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("start_call_landlord_phase: 获取房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    if (room.player_count != 3) {
        LOG_ERROR("start_call_landlord_phase: 房间玩家数量不正确, room_id=%lu, count=%d", room_id, room.player_count);
        return -1;
    }
    
    pthread_mutex_lock(&g_game_rooms_mutex);
    
    // 随机选择起始玩家（0-2）
    srand((unsigned int)time(NULL) + (unsigned int)room_id);
    state->call_start_player_index = rand() % 3;
    state->current_player_index = state->call_start_player_index;
    state->call_round = 1;  // 第一轮叫分（1分）
    state->phase = GAME_PHASE_CALL_LANDLORD;
    state->call_phase_finished = false;
    
    // 重置所有玩家分数
    for (int i = 0; i < 3; i++) {
        state->player_scores[i] = 0;
        state->player_first_score_round[i] = -1;
    }
    
    pthread_mutex_unlock(&g_game_rooms_mutex);
    
    // 启动第一个玩家的计时器
    game_service_start_timer(room_id, state->call_start_player_index);
    
    // 广播叫地主阶段开始消息
    cJSON *json = cJSON_CreateObject();
    if (json) {
        cJSON_AddStringToObject(json, "type", "call_landlord_phase_start");
        cJSON_AddNumberToObject(json, "room_id", (double)room_id);
        cJSON_AddNumberToObject(json, "start_player_index", state->call_start_player_index);
        cJSON_AddNumberToObject(json, "start_player_uid", (double)room.player_ids[state->call_start_player_index]);
        cJSON_AddNumberToObject(json, "current_round", 1);
        cJSON_AddNumberToObject(json, "current_score", 1);
        cJSON_AddNumberToObject(json, "remaining_seconds", PLAYER_TIMEOUT_SECONDS);
        
        // 添加所有玩家的分数（初始为0）
        cJSON *scores_array = cJSON_CreateArray();
        for (int i = 0; i < 3; i++) {
            cJSON_AddItemToArray(scores_array, cJSON_CreateNumber(0));
        }
        cJSON_AddItemToObject(json, "player_scores", scores_array);
        
        char *json_str = cJSON_Print(json);
        if (json_str) {
            server_send_game_message(room_id, 0, json_str);  // 发送给所有人
            free(json_str);
        }
        cJSON_Delete(json);
    }
    
    LOG_INFO("start_call_landlord_phase: 房间%lu叫地主阶段开始, 起始玩家索引=%d", room_id, state->call_start_player_index);
    return 0;
}

// 开始游戏（初始化+洗牌+发牌+进入叫地主阶段）
int game_service_start(uint64_t room_id) {
    if (game_service_init_cards(room_id) != 0) {
        return -1;
    }
    
    if (game_service_shuffle_cards(room_id) != 0) {
        return -1;
    }
    
    if (game_service_deal_cards(room_id) != 0) {
        return -1;
    }
    
    // 进入叫地主阶段
    if (start_call_landlord_phase(room_id) != 0) {
        LOG_ERROR("game_service_start: 进入叫地主阶段失败, room_id=%lu", room_id);
        return -1;
    }
    
    LOG_INFO("game_service_start: 房间%lu游戏开始成功", room_id);
    return 0;
}

// 获取玩家手牌
int game_service_get_hand_cards(uint64_t room_id, uint64_t uid, uint8_t **cards, int *count) {
    LOG_DEBUG("game_service_get_hand_cards: 开始, room_id=%lu, uid=%lu", room_id, uid);
    GameRoomState *state = get_game_state(room_id);
    if (!state) {
        LOG_WARN("game_service_get_hand_cards: 获取游戏状态失败, room_id=%lu", room_id);
        return -1;
    }
    if (!state->initialized) {
        LOG_WARN("game_service_get_hand_cards: 游戏未初始化, room_id=%lu, initialized=%d", room_id, state->initialized);
        return -1;
    }
    
    // 获取房间信息，找到玩家在房间中的位置
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_WARN("game_service_get_hand_cards: 获取房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    int player_index = -1;
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == uid) {
            player_index = i;
            break;
        }
    }
    
    if (player_index < 0 || player_index >= 3) {
        LOG_WARN("game_service_get_hand_cards: 玩家不在房间中, room_id=%lu, uid=%lu, player_index=%d", room_id, uid, player_index);
        return -1;
    }
    
    // 分配内存并复制手牌
    *count = state->player_card_count[player_index];
    LOG_DEBUG("game_service_get_hand_cards: 玩家手牌数=%d, room_id=%lu, uid=%lu, player_index=%d", *count, room_id, uid, player_index);
    *cards = (uint8_t*)malloc(*count);
    if (!*cards) {
        LOG_ERROR("game_service_get_hand_cards: 分配内存失败, room_id=%lu, uid=%lu, count=%d", room_id, uid, *count);
        return -1;
    }
    
    memcpy(*cards, state->player_cards[player_index], *count);
    
    return 0;
}

// 获取底牌（所有玩家可见）
int game_service_get_bottom_cards(uint64_t room_id, uint8_t **cards, int *count) {
    GameRoomState *state = get_game_state(room_id);
    if (!state || !state->initialized) {
        return -1;
    }
    
    *count = 3;
    *cards = (uint8_t*)malloc(3);
    if (!*cards) {
        return -1;
    }
    
    memcpy(*cards, state->bottom_cards, 3);
    return 0;
}

// 发送手牌给玩家（WebSocket升级后调用）
int game_service_send_hand_cards(uint64_t room_id, uint64_t uid) {
    if (room_id == 0 || uid == 0) {
        LOG_ERROR("game_service_send_hand_cards: 无效参数, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    GameRoomState *state = get_game_state(room_id);
    if (!state) {
        LOG_ERROR("game_service_send_hand_cards: 获取游戏状态失败, room_id=%lu", room_id);
        return -1;
    }
    
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("game_service_send_hand_cards: 获取房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    // 找到玩家索引
    int player_index = -1;
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == uid) {
            player_index = i;
            break;
        }
    }
    
    if (player_index < 0) {
        LOG_WARN("game_service_send_hand_cards: 玩家不在房间中, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    // 标记玩家为在线
    pthread_mutex_lock(&g_game_rooms_mutex);
    state->player_online_bitmap |= (1 << player_index);
    LOG_INFO("game_service_send_hand_cards: 标记玩家在线, room_id=%lu, uid=%lu, player_index=%d, online_bitmap=0x%x",
             room_id, uid, player_index, state->player_online_bitmap);
    pthread_mutex_unlock(&g_game_rooms_mutex);
    
    uint8_t *hand_cards = NULL;
    int card_count = 0;
    
    LOG_DEBUG("game_service_send_hand_cards: 准备获取手牌, room_id=%lu, uid=%lu", room_id, uid);
    int get_hand_ret = game_service_get_hand_cards(room_id, uid, &hand_cards, &card_count);
    if (get_hand_ret != 0) {
        LOG_WARN("game_service_send_hand_cards: 获取手牌失败 (ret=%d), room_id=%lu, uid=%lu", get_hand_ret, room_id, uid);
        return -1;
    }
    if (!hand_cards) {
        LOG_WARN("game_service_send_hand_cards: 获取手牌返回NULL, room_id=%lu, uid=%lu, card_count=%d", room_id, uid, card_count);
        return -1;
    }
    LOG_DEBUG("game_service_send_hand_cards: 获取手牌成功, room_id=%lu, uid=%lu, card_count=%d", room_id, uid, card_count);
    
    // 构建手牌JSON消息
    cJSON *json = cJSON_CreateObject();
    if (!json) {
        LOG_ERROR("game_service_send_hand_cards: 创建JSON对象失败");
        free(hand_cards);
        return -1;
    }
    
    cJSON_AddStringToObject(json, "type", "game_hand");
    cJSON_AddNumberToObject(json, "room_id", (double)room_id);
    cJSON_AddNumberToObject(json, "uid", (double)uid);
    
    // 添加手牌数组
    cJSON *cards_array = cJSON_CreateArray();
    if (!cards_array) {
        LOG_ERROR("game_service_send_hand_cards: 创建手牌数组失败");
        cJSON_Delete(json);
        free(hand_cards);
        return -1;
    }
    
    for (int i = 0; i < card_count; i++) {
        cJSON_AddItemToArray(cards_array, cJSON_CreateNumber(hand_cards[i]));
    }
    cJSON_AddItemToObject(json, "cards", cards_array);
    
    // 发送所有玩家的金币信息（无论游戏是否开始）
    cJSON *player_uids_array = cJSON_CreateArray();
    cJSON *player_moneys_array = cJSON_CreateArray();
    if (player_uids_array && player_moneys_array) {
        for (int i = 0; i < room.player_count; i++) {
            uint64_t player_uid = room.player_ids[i];
            User user = {0};
            if (user_service_get(player_uid, &user) == 0) {
                cJSON_AddItemToArray(player_uids_array, cJSON_CreateNumber((double)player_uid));
                // 使用字符串表示金币，避免精度丢失
                char money_str[32];
                snprintf(money_str, sizeof(money_str), "%lld", (long long)user.money);
                cJSON_AddItemToArray(player_moneys_array, cJSON_CreateString(money_str));
            } else {
                LOG_WARN("game_service_send_hand_cards: 获取玩家金币失败, uid=%lu", player_uid);
                cJSON_AddItemToArray(player_uids_array, cJSON_CreateNumber((double)player_uid));
                cJSON_AddItemToArray(player_moneys_array, cJSON_CreateString("0"));
            }
        }
        cJSON_AddItemToObject(json, "player_uids", player_uids_array);
        cJSON_AddItemToObject(json, "player_moneys", player_moneys_array);
    }
    
    // 如果游戏已开始，发送完整的游戏状态
    LOG_DEBUG("game_service_send_hand_cards: 检查游戏状态, initialized=%d", state->initialized);
    if (state->initialized) {
        LOG_DEBUG("game_service_send_hand_cards: 游戏已初始化，加锁准备读取游戏状态");
        pthread_mutex_lock(&g_game_rooms_mutex);
        LOG_DEBUG("game_service_send_hand_cards: 已获取锁，phase=%d", state->phase);
        
        // 发送游戏阶段信息
        if (state->phase == GAME_PHASE_CALL_LANDLORD || state->phase == GAME_PHASE_ROB_LANDLORD) {
            cJSON_AddStringToObject(json, "phase", "call_landlord");
            cJSON_AddNumberToObject(json, "current_round", state->call_round);
            cJSON_AddNumberToObject(json, "current_score", state->call_round);  // 当前最高分
            cJSON_AddNumberToObject(json, "current_player_index", state->current_player_index);
            if (state->current_player_index >= 0 && state->current_player_index < room.player_count) {
                cJSON_AddNumberToObject(json, "current_player_uid", (double)room.player_ids[state->current_player_index]);
            }
            
            // 发送玩家分数
            cJSON *scores_array = cJSON_CreateArray();
            for (int i = 0; i < 3; i++) {
                cJSON_AddItemToArray(scores_array, cJSON_CreateNumber(state->player_scores[i]));
            }
            cJSON_AddItemToObject(json, "player_scores", scores_array);
            
            // 发送倒计时信息
            if (state->timer_active && state->timer_start_time > 0) {
                time_t now = time(NULL);
                int elapsed = (int)(now - state->timer_start_time);
                int remaining = PLAYER_TIMEOUT_SECONDS - elapsed;
                if (remaining < 0) remaining = 0;
                cJSON_AddNumberToObject(json, "remaining_seconds", remaining);
                cJSON_AddNumberToObject(json, "total_seconds", PLAYER_TIMEOUT_SECONDS);
            }
        } else if (state->phase == GAME_PHASE_PLAYING) {
            cJSON_AddStringToObject(json, "phase", "playing");
            cJSON_AddNumberToObject(json, "current_player_index", state->current_player_index);
            if (state->current_player_index >= 0 && state->current_player_index < room.player_count) {
                cJSON_AddNumberToObject(json, "current_player_uid", (double)room.player_ids[state->current_player_index]);
            }
            
            // 发送上次出牌信息
            if (state->last_played_count > 0) {
                cJSON *last_cards_array = cJSON_CreateArray();
                for (int i = 0; i < state->last_played_count; i++) {
                    cJSON_AddItemToArray(last_cards_array, cJSON_CreateNumber(state->last_played_cards[i]));
                }
                cJSON_AddItemToObject(json, "last_played_cards", last_cards_array);
                cJSON_AddNumberToObject(json, "last_played_uid", (double)state->last_played_uid);
            }
            
            // 发送底牌信息（如果已确定地主）
            if (state->landlord_index >= 0) {
                cJSON_AddNumberToObject(json, "landlord_uid", (double)room.player_ids[state->landlord_index]);
                cJSON_AddNumberToObject(json, "landlord_index", state->landlord_index);
                
                // 直接在锁内读取底牌，避免调用 game_service_get_bottom_cards（它会再次加锁导致死锁）
                cJSON *bottom_array = cJSON_CreateArray();
                if (bottom_array) {
                    for (int i = 0; i < 3; i++) {
                        cJSON_AddItemToArray(bottom_array, cJSON_CreateNumber(state->bottom_cards[i]));
                    }
                    cJSON_AddItemToObject(json, "bottom_cards", bottom_array);
                }
            }
            
            // 发送倒计时信息
            if (state->timer_active && state->timer_start_time > 0) {
                time_t now = time(NULL);
                int elapsed = (int)(now - state->timer_start_time);
                int remaining = PLAYER_TIMEOUT_SECONDS - elapsed;
                if (remaining < 0) remaining = 0;
                cJSON_AddNumberToObject(json, "remaining_seconds", remaining);
                cJSON_AddNumberToObject(json, "total_seconds", PLAYER_TIMEOUT_SECONDS);
            }
            
            // 发送每个玩家的剩余手牌数
            cJSON *card_counts_obj = cJSON_CreateObject();
            for (int i = 0; i < room.player_count; i++) {
                char uid_str[32];
                snprintf(uid_str, sizeof(uid_str), "%lu", (unsigned long)room.player_ids[i]);
                cJSON_AddNumberToObject(card_counts_obj, uid_str, state->player_card_count[i]);
            }
            cJSON_AddItemToObject(json, "player_card_counts", card_counts_obj);
        }
        
        pthread_mutex_unlock(&g_game_rooms_mutex);
        LOG_DEBUG("game_service_send_hand_cards: 已释放锁，游戏状态信息已添加到JSON");
    }
    
    LOG_DEBUG("game_service_send_hand_cards: 开始序列化JSON");
    char *json_str = cJSON_Print(json);
    if (!json_str) {
        LOG_ERROR("game_service_send_hand_cards: 序列化JSON失败");
        cJSON_Delete(json);
        free(hand_cards);
        return -1;
    }
    
    // 通过 server 发送消息
    LOG_DEBUG("game_service_send_hand_cards: JSON序列化完成，开始发送消息, json_str_len=%zu", json_str ? strlen(json_str) : 0);
    int ret = server_send_game_message_to_user(uid, json_str);
    LOG_DEBUG("game_service_send_hand_cards: 消息发送完成, ret=%d", ret);
    if (ret == 0) {
        LOG_INFO("game_service_send_hand_cards: 发送手牌和游戏状态成功, room_id=%lu, uid=%lu, card_count=%d, phase=%d", 
                 room_id, uid, card_count, state->initialized ? state->phase : -1);
    } else {
        LOG_ERROR("game_service_send_hand_cards: 发送手牌失败, room_id=%lu, uid=%lu", room_id, uid);
    }
    
    free(json_str);
    cJSON_Delete(json);
    free(hand_cards);
    
    return ret;
}

// 确定地主并结束叫地主阶段
static int determine_landlord(uint64_t room_id) {
    GameRoomState *state = get_game_state(room_id);
    if (!state || !state->initialized) {
        return -1;
    }
    
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        return -1;
    }
    
    pthread_mutex_lock(&g_game_rooms_mutex);
    
    // 找到分数最高的玩家
    int max_score = -1;
    int landlord_index = -1;
    int earliest_round = 999;
    
    for (int i = 0; i < 3; i++) {
        if (state->player_scores[i] > max_score) {
            max_score = state->player_scores[i];
            landlord_index = i;
            earliest_round = state->player_first_score_round[i];
        } else if (state->player_scores[i] == max_score && max_score > 0) {
            // 同分时，选择最先达到该分数的玩家
            if (state->player_first_score_round[i] < earliest_round) {
                landlord_index = i;
                earliest_round = state->player_first_score_round[i];
            }
        }
    }
    
    if (landlord_index < 0 || max_score <= 0) {
        // 三人都不叫：重新发牌并重启叫地主阶段（不产生地主）
        pthread_mutex_unlock(&g_game_rooms_mutex);
        return restart_call_landlord_due_to_all_pass(room_id);
    }
    
    state->landlord_index = landlord_index;
    state->landlord_score = max_score;  // 保存地主的叫分（用于计算倍率）
    state->call_phase_finished = true;
    state->phase = GAME_PHASE_PLAYING;  // 进入出牌阶段
    state->current_player_index = landlord_index;  // 地主先出牌
    
    // 将底牌添加到地主的手牌中
    int current_hand_count = state->player_card_count[landlord_index];
    if (current_hand_count + 3 > 20) {
        pthread_mutex_unlock(&g_game_rooms_mutex);
        LOG_ERROR("determine_landlord: 地主手牌数量超出限制, room_id=%lu, landlord_index=%d, current_count=%d", 
                 room_id, landlord_index, current_hand_count);
        return -1;
    }
    
    // 将3张底牌添加到地主手牌
    for (int i = 0; i < 3; i++) {
        state->player_cards[landlord_index][current_hand_count + i] = state->bottom_cards[i];
    }
    state->player_card_count[landlord_index] = current_hand_count + 3;  // 从17张增加到20张
    
    LOG_INFO("determine_landlord: 已将底牌添加到地主手牌, room_id=%lu, landlord_index=%d, 手牌数: %d -> %d", 
             room_id, landlord_index, current_hand_count, state->player_card_count[landlord_index]);
    
    pthread_mutex_unlock(&g_game_rooms_mutex);
    
    // 停止之前的计时器（叫地主阶段的）
    game_service_stop_timer(room_id);
    
    // 广播底牌给所有玩家（让另外两名玩家也能看到底牌）
    uint64_t landlord_uid = room.player_ids[landlord_index];
    uint8_t *bottom_cards = NULL;
    int bottom_count = 0;
    if (game_service_get_bottom_cards(room_id, &bottom_cards, &bottom_count) == 0 && bottom_cards) {
        cJSON *json = cJSON_CreateObject();
        if (json) {
            cJSON_AddStringToObject(json, "type", "bottom_cards");
            cJSON_AddNumberToObject(json, "room_id", (double)room_id);
            cJSON_AddNumberToObject(json, "landlord_uid", (double)landlord_uid);
            cJSON_AddNumberToObject(json, "landlord_index", landlord_index);
            
            cJSON *cards_array = cJSON_CreateArray();
            for (int i = 0; i < bottom_count; i++) {
                cJSON_AddItemToArray(cards_array, cJSON_CreateNumber(bottom_cards[i]));
            }
            cJSON_AddItemToObject(json, "cards", cards_array);
            
            char *json_str = cJSON_Print(json);
            if (json_str) {
                server_send_game_message(room_id, 0, json_str);
                free(json_str);
            }
            cJSON_Delete(json);
        }
        free(bottom_cards);
    }
    
    // 广播地主确定消息
    cJSON *json = cJSON_CreateObject();
    if (json) {
        cJSON_AddStringToObject(json, "type", "landlord_determined");
        cJSON_AddNumberToObject(json, "room_id", (double)room_id);
        cJSON_AddNumberToObject(json, "landlord_uid", (double)landlord_uid);
        cJSON_AddNumberToObject(json, "landlord_index", landlord_index);
        cJSON_AddNumberToObject(json, "landlord_score", max_score);
        
        // 添加所有玩家的分数
        cJSON *scores_array = cJSON_CreateArray();
        for (int i = 0; i < 3; i++) {
            cJSON_AddItemToArray(scores_array, cJSON_CreateNumber(state->player_scores[i]));
        }
        cJSON_AddItemToObject(json, "player_scores", scores_array);
        
        char *json_str = cJSON_Print(json);
        if (json_str) {
            server_send_game_message(room_id, 0, json_str);
            free(json_str);
        }
        cJSON_Delete(json);
    }
    
    // 发送更新后的手牌给地主（包含底牌）
    game_service_send_hand_cards(room_id, landlord_uid);
    
    // 启动地主的倒计时（出牌阶段开始）
    game_service_start_timer(room_id, landlord_index);
    
    // 广播出牌阶段开始消息（地主先出牌）
    cJSON *playing_json = cJSON_CreateObject();
    if (playing_json) {
        cJSON_AddStringToObject(playing_json, "type", "playing_phase_start");
        cJSON_AddNumberToObject(playing_json, "room_id", (double)room_id);
        cJSON_AddNumberToObject(playing_json, "current_player_index", landlord_index);
        cJSON_AddNumberToObject(playing_json, "current_player_uid", (double)landlord_uid);
        cJSON_AddNumberToObject(playing_json, "remaining_seconds", PLAYER_TIMEOUT_SECONDS);
        cJSON_AddNumberToObject(playing_json, "total_seconds", PLAYER_TIMEOUT_SECONDS);
        
        char *playing_json_str = cJSON_Print(playing_json);
        if (playing_json_str) {
            server_send_game_message(room_id, 0, playing_json_str);
            free(playing_json_str);
        }
        cJSON_Delete(playing_json);
    }
    
    LOG_INFO("determine_landlord: 房间%lu确定地主, 玩家索引=%d, UID=%lu, 分数=%d, 出牌阶段开始, 手牌数=%d", 
             room_id, landlord_index, landlord_uid, max_score, state->player_card_count[landlord_index]);
    
    return 0;
}

// 移动到下一个玩家
static int move_to_next_player(uint64_t room_id) {
    GameRoomState *state = get_game_state(room_id);
    if (!state || !state->initialized) {
        return -1;
    }

    bool should_determine = false;
    bool should_restart = false;
    int next_player_index = -1;
    int next_round = 0;

    pthread_mutex_lock(&g_game_rooms_mutex);

    // 新规则：分数按“操作次数”依次递进：1 -> 2 -> 3 -> 4
    // call_round 表示“刚刚完成的第几次操作/分数”（1-4）
    // move_to_next_player 在一个玩家完成操作后被调用，决定是否进入下一次操作。

    if (state->call_round >= 4) {
        // 第4次操作后必然结束
        should_determine = true;
    } else if (state->call_round == 3) {
        // 第3次操作后：只有当第2/3位玩家中至少有人叫过分，才会进入第4次
        int p2 = (state->call_start_player_index + 1) % 3;
        int p3 = (state->call_start_player_index + 2) % 3;
        bool has_bid_in_p2_p3 = (state->player_scores[p2] > 0) || (state->player_scores[p3] > 0);
        bool any_bid = (state->player_scores[0] > 0) || (state->player_scores[1] > 0) || (state->player_scores[2] > 0);

        if (!has_bid_in_p2_p3) {
            // 如果三次都没人叫分：重新发牌并重启叫地主阶段
            if (!any_bid) {
                should_restart = true;
            } else {
                // 否则（例如起始玩家叫了1分，后两家都不叫）：只走3次，直接结算地主
                should_determine = true;
            }
        } else {
            // 进入第4次：回到起始玩家，分数=4
            next_player_index = (state->current_player_index + 1) % 3; // round3 后自然回到 start
            next_round = 4;
            state->current_player_index = next_player_index;
            state->call_round = next_round;
        }
    } else {
        // 从第1次进入第2次，从第2次进入第3次
        next_player_index = (state->current_player_index + 1) % 3;
        next_round = state->call_round + 1;
        if (next_round > 4) {
            should_determine = true;
        } else {
            state->current_player_index = next_player_index;
            state->call_round = next_round;
        }
    }

    pthread_mutex_unlock(&g_game_rooms_mutex);

    if (should_restart) {
        return restart_call_landlord_due_to_all_pass(room_id);
    }

    if (should_determine) {
        determine_landlord(room_id);
        return 0;
    }
    
    // 启动下一个玩家的计时器
    game_service_start_timer(room_id, state->current_player_index);
    
    // 广播轮到下一个玩家
    Room room = {0};
    if (room_store_get(room_id, &room) == 0) {
        cJSON *json = cJSON_CreateObject();
        if (json) {
            cJSON_AddStringToObject(json, "type", "next_player_turn");
            cJSON_AddNumberToObject(json, "room_id", (double)room_id);
            cJSON_AddNumberToObject(json, "current_player_index", state->current_player_index);
            cJSON_AddNumberToObject(json, "current_player_uid", (double)room.player_ids[state->current_player_index]);
            cJSON_AddNumberToObject(json, "current_round", state->call_round);
            cJSON_AddNumberToObject(json, "current_score", state->call_round);
            
            // 添加所有玩家的分数，用于前端判断显示"叫地主"还是"抢地主"
            cJSON *scores_array = cJSON_CreateArray();
            for (int i = 0; i < 3; i++) {
                cJSON_AddItemToArray(scores_array, cJSON_CreateNumber(state->player_scores[i]));
            }
            cJSON_AddItemToObject(json, "player_scores", scores_array);
            
            char *json_str = cJSON_Print(json);
            if (json_str) {
                server_send_game_message(room_id, 0, json_str);
                free(json_str);
            }
            cJSON_Delete(json);
        }
    }
    
    return 0;
}

// 叫地主（统一处理叫地主和抢地主）
int game_service_call_landlord(uint64_t room_id, uint64_t uid, int score) {
    if (room_id == 0 || uid == 0) {
        LOG_ERROR("game_service_call_landlord: 无效参数, room_id=%lu, uid=%lu, score=%d", room_id, uid, score);
        return -1;
    }
    
    if (score < 0 || score > 4) {
        LOG_ERROR("game_service_call_landlord: 无效分数, score=%d (应为0-4)", score);
        return -1;
    }
    
    GameRoomState *state = get_game_state(room_id);
    if (!state || !state->initialized || state->phase != GAME_PHASE_CALL_LANDLORD) {
        LOG_ERROR("game_service_call_landlord: 游戏状态无效或不在叫地主阶段, room_id=%lu", room_id);
        return -1;
    }
    
    // 获取房间信息，找到玩家索引
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("game_service_call_landlord: 获取房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    int player_index = -1;
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == uid) {
            player_index = i;
            break;
        }
    }
    
    if (player_index < 0) {
        LOG_ERROR("game_service_call_landlord: 玩家不在房间中, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    // 检查是否是该玩家的回合
    if (player_index != state->current_player_index) {
        LOG_WARN("game_service_call_landlord: 不是该玩家的回合, room_id=%lu, uid=%lu, current=%d", 
                 room_id, uid, state->current_player_index);
        return -1;
    }
    
    // 停止计时器
    game_service_stop_timer(room_id);
    
    pthread_mutex_lock(&g_game_rooms_mutex);
    
    int current_round_score = state->call_round;
    
    if (score > 0) {
        // 叫分：获得当前轮次对应的分数
        if (score != current_round_score) {
            LOG_WARN("game_service_call_landlord: 分数不匹配, room_id=%lu, uid=%lu, score=%d, expected=%d", 
                     room_id, uid, score, current_round_score);
            pthread_mutex_unlock(&g_game_rooms_mutex);
            return -1;
        }
        
        state->player_scores[player_index] = score;
        if (state->player_first_score_round[player_index] == -1) {
            state->player_first_score_round[player_index] = state->call_round;
        }
        
        LOG_INFO("game_service_call_landlord: 玩家%lu叫分, 分数=%d, 轮次=%d", uid, score, state->call_round);
        
        // 检查是否达到4分（立即成为地主）
        if (score >= 4) {
            pthread_mutex_unlock(&g_game_rooms_mutex);
            
            // 确定地主
            state->landlord_index = player_index;
            state->call_phase_finished = true;
            state->phase = GAME_PHASE_PLAYING;
            
            // 广播叫分消息
            cJSON *json = cJSON_CreateObject();
            if (json) {
                cJSON_AddStringToObject(json, "type", "call_landlord");
                cJSON_AddNumberToObject(json, "room_id", (double)room_id);
                cJSON_AddNumberToObject(json, "uid", (double)uid);
                cJSON_AddNumberToObject(json, "score", score);
                cJSON_AddNumberToObject(json, "round", state->call_round);
                
                // 添加所有玩家的分数
                cJSON *scores_array = cJSON_CreateArray();
                for (int i = 0; i < 3; i++) {
                    cJSON_AddItemToArray(scores_array, cJSON_CreateNumber(state->player_scores[i]));
                }
                cJSON_AddItemToObject(json, "player_scores", scores_array);
                
                char *json_str = cJSON_Print(json);
                if (json_str) {
                    server_send_game_message(room_id, uid, json_str);
                    free(json_str);
                }
                cJSON_Delete(json);
            }
            
            determine_landlord(room_id);
            return 0;
        }
    } else {
        // 不叫：放弃本次叫分权
        LOG_INFO("game_service_call_landlord: 玩家%lu不叫", uid);
    }
    
    pthread_mutex_unlock(&g_game_rooms_mutex);
    
    // 广播叫分消息
    cJSON *json = cJSON_CreateObject();
    if (json) {
        cJSON_AddStringToObject(json, "type", "call_landlord");
        cJSON_AddNumberToObject(json, "room_id", (double)room_id);
        cJSON_AddNumberToObject(json, "uid", (double)uid);
        cJSON_AddNumberToObject(json, "score", score);
        cJSON_AddNumberToObject(json, "round", state->call_round);
        
        // 添加所有玩家的分数
        cJSON *scores_array = cJSON_CreateArray();
        for (int i = 0; i < 3; i++) {
            cJSON_AddItemToArray(scores_array, cJSON_CreateNumber(state->player_scores[i]));
        }
        cJSON_AddItemToObject(json, "player_scores", scores_array);
        
        char *json_str = cJSON_Print(json);
        if (json_str) {
            server_send_game_message(room_id, uid, json_str);
            free(json_str);
        }
        cJSON_Delete(json);
    }
    
    // 移动到下一个玩家
    move_to_next_player(room_id);
    
    return 0;
}

// 抢地主（现在统一使用叫地主逻辑）
int game_service_rob_landlord(uint64_t room_id, uint64_t uid, int score) {
    // 抢地主和叫地主使用相同的逻辑，只是阶段不同
    // 现在统一使用 game_service_call_landlord
    return game_service_call_landlord(room_id, uid, score);
}

// 启动玩家操作计时器
int game_service_start_timer(uint64_t room_id, int player_index) {
    if (room_id == 0 || player_index < 0 || player_index >= 3) {
        LOG_ERROR("game_service_start_timer: 无效参数, room_id=%lu, player_index=%d", room_id, player_index);
        return -1;
    }
    
    GameRoomState *state = get_game_state(room_id);
    if (!state || !state->initialized) {
        LOG_ERROR("game_service_start_timer: 游戏状态无效, room_id=%lu", room_id);
        return -1;
    }
    
    pthread_mutex_lock(&g_game_rooms_mutex);
    state->current_player_index = player_index;
    state->timer_start_time = time(NULL);
    state->timer_active = true;
    pthread_mutex_unlock(&g_game_rooms_mutex);
    
    LOG_DEBUG("game_service_start_timer: 启动计时器, room_id=%lu, player_index=%d", room_id, player_index);
    return 0;
}

// 停止玩家操作计时器
int game_service_stop_timer(uint64_t room_id) {
    if (room_id == 0) {
        return -1;
    }
    
    GameRoomState *state = get_game_state(room_id);
    if (!state) {
        return -1;
    }
    
    pthread_mutex_lock(&g_game_rooms_mutex);
    state->timer_active = false;
    state->timer_start_time = 0;
    pthread_mutex_unlock(&g_game_rooms_mutex);
    
    LOG_DEBUG("game_service_stop_timer: 停止计时器, room_id=%lu", room_id);
    return 0;
}

// 自动随机出牌（超时后调用，当玩家不能跳过时）
static int auto_play_random_card(uint64_t room_id, uint64_t uid) {
    if (room_id == 0 || uid == 0) {
        LOG_ERROR("auto_play_random_card: 无效参数, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    GameRoomState *state = get_game_state(room_id);
    if (!state || !state->initialized || state->phase != GAME_PHASE_PLAYING) {
        LOG_ERROR("auto_play_random_card: 游戏状态无效, room_id=%lu", room_id);
        return -1;
    }
    
    // 获取房间信息，找到玩家索引
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("auto_play_random_card: 获取房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    int player_index = -1;
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == uid) {
            player_index = i;
            break;
        }
    }
    
    if (player_index < 0 || player_index != state->current_player_index) {
        LOG_WARN("auto_play_random_card: 玩家不在房间中或不是当前玩家, room_id=%lu, uid=%lu, player_index=%d, current=%d", 
                 room_id, uid, player_index, state->current_player_index);
        return -1;
    }
    
    pthread_mutex_lock(&g_game_rooms_mutex);
    int hand_count = state->player_card_count[player_index];
    if (hand_count <= 0) {
        pthread_mutex_unlock(&g_game_rooms_mutex);
        LOG_WARN("auto_play_random_card: 玩家没有手牌, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    // 随机选择一张牌
    uint8_t *hand_cards = state->player_cards[player_index];
    int random_index = rand() % hand_count;
    uint8_t random_card = hand_cards[random_index];
    pthread_mutex_unlock(&g_game_rooms_mutex);
    
    LOG_INFO("auto_play_random_card: 玩家%lu超时，自动随机出牌, card=%d, room_id=%lu", uid, random_card, room_id);
    
    // 调用出牌函数
    return game_service_play_cards(room_id, uid, &random_card, 1);
}

// 检查并处理超时的玩家
int game_service_check_timeouts(void) {
    time_t now = time(NULL);
    int processed_count = 0;
    
    pthread_mutex_lock(&g_game_rooms_mutex);
    
    for (int i = 0; i < MAX_GAME_ROOMS; i++) {
        GameRoomState *state = &g_game_rooms[i];
        
        // 跳过未初始化的房间
        if (state->room_id == 0 || !state->initialized || !state->timer_active) {
            continue;
        }
        
        // 检查是否超时
        if (state->timer_start_time > 0) {
            time_t elapsed = now - state->timer_start_time;
            if (elapsed >= PLAYER_TIMEOUT_SECONDS) {
                LOG_INFO("game_service_check_timeouts: 玩家超时, room_id=%lu, player_index=%d, elapsed=%ld秒",
                         state->room_id, state->current_player_index, elapsed);
                
                // 停止计时器
                state->timer_active = false;
                state->timer_start_time = 0;
                
                // 获取房间信息，找到玩家UID
                Room room = {0};
                if (room_store_get(state->room_id, &room) == 0) {
                    if (state->current_player_index >= 0 && 
                        state->current_player_index < room.player_count) {
                        uint64_t uid = room.player_ids[state->current_player_index];
                        int player_index = state->current_player_index;
                        
                        // 检查是否可以跳过
                        // 如果上一次出牌的是自己，且连续两个玩家都"不要"了，则不能跳过，必须出牌
                        bool can_pass = true;
                        if (state->last_played_uid == uid && 
                            state->last_played_count > 0 && 
                            state->consecutive_pass_count >= 2) {
                            can_pass = false;  // 不能跳过，必须出牌
                            LOG_INFO("game_service_check_timeouts: 上一次出牌的是自己且连续两个玩家都'不要'，必须出牌, room_id=%lu, uid=%lu", 
                                    state->room_id, uid);
                        }
                        
                        uint64_t room_id_to_use = state->room_id;  // 保存room_id，因为解锁后会继续使用
                        
                        // 解锁后再调用其他函数（避免死锁）
                        pthread_mutex_unlock(&g_game_rooms_mutex);
                        
                        if (can_pass) {
                            // 可以跳过，自动跳过该玩家
                            game_service_player_pass(room_id_to_use, uid);
                        } else {
                            // 不能跳过，自动随机出牌
                            auto_play_random_card(room_id_to_use, uid);
                        }
                        
                        processed_count++;
                        
                        // 重新加锁继续检查
                        pthread_mutex_lock(&g_game_rooms_mutex);
                    }
                }
            }
        }
    }
    
    pthread_mutex_unlock(&g_game_rooms_mutex);
    
    return processed_count;
}

// 玩家跳过操作（超时或主动跳过）
int game_service_player_pass(uint64_t room_id, uint64_t uid) {
    if (room_id == 0 || uid == 0) {
        LOG_ERROR("game_service_player_pass: 无效参数, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    GameRoomState *state = get_game_state(room_id);
    if (!state || !state->initialized) {
        LOG_ERROR("game_service_player_pass: 游戏状态无效, room_id=%lu", room_id);
        return -1;
    }
    
    // 获取房间信息，找到玩家索引
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("game_service_player_pass: 获取房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    int player_index = -1;
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == uid) {
            player_index = i;
            break;
        }
    }
    
    if (player_index < 0) {
        LOG_ERROR("game_service_player_pass: 玩家不在房间中, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    // 停止计时器
    game_service_stop_timer(room_id);
    
    // 根据游戏阶段处理跳过
    if (state->phase == GAME_PHASE_CALL_LANDLORD) {
        // 叫地主阶段：不叫（分数为0）
        LOG_INFO("game_service_player_pass: 玩家%lu在叫地主阶段跳过（不叫）", uid);
        // 调用叫地主函数，分数为0表示不叫
        return game_service_call_landlord(room_id, uid, 0);
        
    } else if (state->phase == GAME_PHASE_ROB_LANDLORD) {
        // 抢地主阶段：不抢（分数为0）- 实际上现在统一使用叫地主逻辑
        LOG_INFO("game_service_player_pass: 玩家%lu在抢地主阶段跳过（不抢）", uid);
        return game_service_call_landlord(room_id, uid, 0);
        
    } else if (state->phase == GAME_PHASE_PLAYING) {
        // 出牌阶段：不要
        pthread_mutex_lock(&g_game_rooms_mutex);
        
        // 检查是否不能跳过：如果上一次出牌的是自己，且连续两个玩家都"不要"了，则不能跳过，必须出牌
        if (state->last_played_uid == uid && 
            state->last_played_count > 0 && 
            state->consecutive_pass_count >= 2) {
            pthread_mutex_unlock(&g_game_rooms_mutex);
            LOG_WARN("game_service_player_pass: 上一次出牌的是自己且连续两个玩家都'不要'，不能跳过，必须出牌, room_id=%lu, uid=%lu", 
                     room_id, uid);
            
            // 发送错误消息给前端
            cJSON *error_json = cJSON_CreateObject();
            if (error_json) {
                cJSON_AddStringToObject(error_json, "type", "pass_failed");
                cJSON_AddNumberToObject(error_json, "room_id", (double)room_id);
                cJSON_AddNumberToObject(error_json, "uid", (double)uid);
                cJSON_AddStringToObject(error_json, "reason", "上一次出牌的是自己，不能跳过，必须出牌");
                
                char *error_str = cJSON_Print(error_json);
                if (error_str) {
                    server_send_game_message_to_user(uid, error_str);
                    free(error_str);
                }
                cJSON_Delete(error_json);
            }
            
            return -1;
        }
        
        pthread_mutex_unlock(&g_game_rooms_mutex);
        
        LOG_INFO("game_service_player_pass: 玩家%lu在出牌阶段跳过（不要）", uid);
        
        // 停止计时器
        game_service_stop_timer(room_id);
        
        // 增加连续"不要"计数
        pthread_mutex_lock(&g_game_rooms_mutex);
        state->consecutive_pass_count++;
        LOG_DEBUG("game_service_player_pass: 连续'不要'计数=%d, last_played_uid=%lu, current_uid=%lu", 
                 state->consecutive_pass_count, state->last_played_uid, uid);
        
        // 注意：不要在这里清除上次出牌限制
        // 如果连续两个玩家都"不要"，需要保留 last_played_uid 以便判断下一个玩家是否可以跳过
        // 如果下一个玩家是上一次出牌的玩家，则不能跳过，必须出牌
        // 清除操作会在下一个玩家出牌时进行（在 game_service_play_cards 中）
        if (state->consecutive_pass_count >= 2) {
            LOG_INFO("game_service_player_pass: 连续两个玩家都'不要'，计数=%d, last_played_uid=%lu", 
                     state->consecutive_pass_count, state->last_played_uid);
            // 保留 last_played_uid 和 consecutive_pass_count，不清除
        }
        pthread_mutex_unlock(&g_game_rooms_mutex);
        
        // 构建"不要"消息
        cJSON *json = cJSON_CreateObject();
        if (json) {
            cJSON_AddStringToObject(json, "type", "pass");
            cJSON_AddNumberToObject(json, "room_id", (double)room_id);
            cJSON_AddNumberToObject(json, "uid", (double)uid);
            
            char *json_str = cJSON_Print(json);
            if (json_str) {
                server_send_game_message(room_id, 0, json_str);
                free(json_str);
            }
            cJSON_Delete(json);
        }
        
        // 移动到下一个玩家
        int next_player_index = (player_index + 1) % 3;
        pthread_mutex_lock(&g_game_rooms_mutex);
        state->current_player_index = next_player_index;
        
        // 检查是否连续两个玩家都"不要"（简化：如果上家也"不要"了，清除上次出牌）
        // 这里需要更复杂的逻辑来跟踪连续"不要"的次数
        // 暂时简化：每次"不要"后不清除，只有在出牌后才清除之前的"不要"状态
        pthread_mutex_unlock(&g_game_rooms_mutex);
        
        // 启动下一个玩家的计时器
        game_service_start_timer(room_id, next_player_index);
        
        // 广播轮到下一个玩家
        Room room_next = {0};
        if (room_store_get(room_id, &room_next) == 0) {
            cJSON *next_json = cJSON_CreateObject();
            if (next_json) {
                cJSON_AddStringToObject(next_json, "type", "next_player_turn");
                cJSON_AddNumberToObject(next_json, "room_id", (double)room_id);
                cJSON_AddNumberToObject(next_json, "current_player_index", next_player_index);
                cJSON_AddNumberToObject(next_json, "current_player_uid", (double)room_next.player_ids[next_player_index]);
                cJSON_AddNumberToObject(next_json, "remaining_seconds", PLAYER_TIMEOUT_SECONDS);
                cJSON_AddNumberToObject(next_json, "total_seconds", PLAYER_TIMEOUT_SECONDS);
                cJSON_AddStringToObject(next_json, "phase", "playing");
                
                // 如果连续两个玩家都"不要"，且下一个玩家是上一次出牌的玩家，添加标志
                // 前端可以根据这个标志禁用"不要"按钮
                pthread_mutex_lock(&g_game_rooms_mutex);
                if (state->consecutive_pass_count >= 2 && 
                    state->last_played_uid == room_next.player_ids[next_player_index]) {
                    cJSON_AddBoolToObject(next_json, "must_play", 1);  // 必须出牌，不能跳过
                    LOG_DEBUG("game_service_player_pass: 下一个玩家必须出牌，不能跳过, uid=%lu", 
                             room_next.player_ids[next_player_index]);
                }
                if (state->consecutive_pass_count >= 2) {
                    cJSON_AddBoolToObject(next_json, "clear_last_played", 1);  // 前端可以清除显示
                }
                pthread_mutex_unlock(&g_game_rooms_mutex);
                
                char *next_json_str = cJSON_Print(next_json);
                if (next_json_str) {
                    server_send_game_message(room_id, 0, next_json_str);
                    free(next_json_str);
                }
                cJSON_Delete(next_json);
            }
        }
        
        return 0;
        
    } else {
        LOG_WARN("game_service_player_pass: 当前阶段不支持跳过, room_id=%lu, phase=%d", room_id, state->phase);
        return -1;
    }
    
    // 移动到下一个玩家并启动计时器
    int next_player_index = (player_index + 1) % 3;
    game_service_start_timer(room_id, next_player_index);
    
    LOG_INFO("game_service_player_pass: 玩家%lu跳过，轮到下一个玩家（索引%d）", uid, next_player_index);
    
    return 0;
}

// 广播倒计时给所有正在游戏的房间
int game_service_broadcast_timers(void) {
    time_t now = time(NULL);
    int broadcast_count = 0;
    
    pthread_mutex_lock(&g_game_rooms_mutex);
    
    for (int i = 0; i < MAX_GAME_ROOMS; i++) {
        GameRoomState *state = &g_game_rooms[i];
        
        // 跳过未初始化或计时器未激活的房间
        if (state->room_id == 0 || !state->initialized || !state->timer_active || 
            state->timer_start_time == 0) {
            continue;
        }
        
        // 计算剩余时间
        time_t elapsed = now - state->timer_start_time;
        int remaining = PLAYER_TIMEOUT_SECONDS - (int)elapsed;
        if (remaining < 0) {
            remaining = 0;
        }
        
        // 获取房间信息
        Room room = {0};
        if (room_store_get(state->room_id, &room) == 0) {
            if (state->current_player_index >= 0 && 
                state->current_player_index < room.player_count) {
                
                // 解锁后再发送消息（避免死锁）
                pthread_mutex_unlock(&g_game_rooms_mutex);
                
                // 构建倒计时消息
                cJSON *json = cJSON_CreateObject();
                if (json) {
                    cJSON_AddStringToObject(json, "type", "timer_update");
                    cJSON_AddNumberToObject(json, "room_id", (double)state->room_id);
                    cJSON_AddNumberToObject(json, "current_player_index", state->current_player_index);
                    cJSON_AddNumberToObject(json, "current_player_uid", (double)room.player_ids[state->current_player_index]);
                    cJSON_AddNumberToObject(json, "remaining_seconds", remaining);
                    cJSON_AddNumberToObject(json, "total_seconds", PLAYER_TIMEOUT_SECONDS);
                    
                    // 如果是叫地主阶段，添加当前轮次和分数信息
                    if (state->phase == GAME_PHASE_CALL_LANDLORD) {
                        cJSON_AddNumberToObject(json, "current_round", state->call_round);
                        cJSON_AddNumberToObject(json, "current_score", state->call_round);
                        
                        // 添加所有玩家的分数
                        cJSON *scores_array = cJSON_CreateArray();
                        for (int j = 0; j < 3; j++) {
                            cJSON_AddItemToArray(scores_array, cJSON_CreateNumber(state->player_scores[j]));
                        }
                        cJSON_AddItemToObject(json, "player_scores", scores_array);
                    } else if (state->phase == GAME_PHASE_PLAYING) {
                        // 出牌阶段：添加阶段标识
                        cJSON_AddStringToObject(json, "phase", "playing");
                    }
                    
                    char *json_str = cJSON_Print(json);
                    if (json_str) {
                        server_send_game_message(state->room_id, 0, json_str);
                        free(json_str);
                        broadcast_count++;
                    }
                    cJSON_Delete(json);
                }
                
                // 重新加锁继续检查
                pthread_mutex_lock(&g_game_rooms_mutex);
            }
        }
    }
    
    pthread_mutex_unlock(&g_game_rooms_mutex);
    
    return broadcast_count;
}

// 标记某玩家已收到手牌；当所有玩家ACK后开始叫地主阶段
int game_service_on_hand_ack(uint64_t room_id, uint64_t uid) {
    GameRoomState *state = get_game_state(room_id);
    if (!state || !state->initialized) {
        return -1;
    }
    Room room = (Room){0};
    if (room_store_get(room_id, &room) != 0) {
        return -1;
    }

    // 找玩家索引
    int player_index = -1;
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == uid) {
            player_index = i;
            break;
        }
    }
    if (player_index < 0 || player_index >= 3) {
        return -1;
    }

    bool should_start = false;
    pthread_mutex_lock(&g_game_rooms_mutex);
    if (state->waiting_hand_ack) {
        int bit = 1 << player_index;
        if ((state->hand_ack_bitmap & bit) == 0) {
            state->hand_ack_bitmap |= bit;
            state->hand_ack_count += 1;
            LOG_INFO("game_service_on_hand_ack: 收到玩家ACK, room_id=%lu, uid=%lu, count=%d",
                     room_id, uid, state->hand_ack_count);
            if (state->hand_ack_count >= room.player_count) {
                // 全部ACK
                state->waiting_hand_ack = false;
                should_start = true;
            }
        }
    }
    pthread_mutex_unlock(&g_game_rooms_mutex);

    if (should_start) {
        LOG_INFO("game_service_on_hand_ack: 全部玩家已ACK手牌，开始叫地主阶段, room_id=%lu", room_id);
        return start_call_landlord_phase(room_id);
    }
    return 0;
}

// 玩家出牌
int game_service_play_cards(uint64_t room_id, uint64_t uid, const uint8_t *cards, int card_count) {
    if (room_id == 0 || uid == 0 || !cards || card_count <= 0) {
        LOG_ERROR("game_service_play_cards: 无效参数, room_id=%lu, uid=%lu, card_count=%d", room_id, uid, card_count);
        return -1;
    }
    
    GameRoomState *state = get_game_state(room_id);
    if (!state || !state->initialized || state->phase != GAME_PHASE_PLAYING) {
        LOG_ERROR("game_service_play_cards: 游戏状态无效或不在出牌阶段, room_id=%lu", room_id);
        return -1;
    }
    
    // 获取房间信息，找到玩家索引
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("game_service_play_cards: 获取房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    int player_index = -1;
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == uid) {
            player_index = i;
            break;
        }
    }
    
    if (player_index < 0) {
        LOG_ERROR("game_service_play_cards: 玩家不在房间中, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    // 检查是否是该玩家的回合
    if (player_index != state->current_player_index) {
        LOG_WARN("game_service_play_cards: 不是该玩家的回合, room_id=%lu, uid=%lu, current=%d", 
                 room_id, uid, state->current_player_index);
        return -1;
    }
    
    // 验证出的牌是否在手牌中
    // 先打印调试信息
    char hand_cards_str[500] = {0};
    for (int i = 0; i < state->player_card_count[player_index] && i < 30; i++) {
        char buf[10];
        snprintf(buf, sizeof(buf), "%d ", state->player_cards[player_index][i]);
        strncat(hand_cards_str, buf, sizeof(hand_cards_str) - strlen(hand_cards_str) - 1);
    }
    char play_cards_str[200] = {0};
    for (int i = 0; i < card_count && i < 20; i++) {
        char buf[10];
        snprintf(buf, sizeof(buf), "%d ", cards[i]);
        strncat(play_cards_str, buf, sizeof(play_cards_str) - strlen(play_cards_str) - 1);
    }
    LOG_DEBUG("game_service_play_cards: 验证前 - 玩家手牌(count=%d): %s, 要出的牌(count=%d): %s", 
              state->player_card_count[player_index], hand_cards_str, card_count, play_cards_str);
    
    if (!verify_cards_in_hand(state->player_cards[player_index], 
                              state->player_card_count[player_index],
                              cards, card_count)) {
        LOG_WARN("game_service_play_cards: 要出的牌不在手牌中, room_id=%lu, uid=%lu, hand_count=%d, play_count=%d", 
                 room_id, uid, state->player_card_count[player_index], card_count);
        LOG_WARN("game_service_play_cards: 玩家手牌: %s", hand_cards_str);
        LOG_WARN("game_service_play_cards: 要出的牌: %s", play_cards_str);
        return -1;
    }
    
    // 识别牌型
    CardPattern pattern = identify_card_pattern(cards, card_count);
    if (pattern.type == CARD_TYPE_INVALID) {
        LOG_WARN("game_service_play_cards: 无效的牌型, room_id=%lu, uid=%lu, card_count=%d", 
                 room_id, uid, card_count);
        // 打印牌的详细信息用于调试
        char card_str[200] = {0};
        for (int i = 0; i < card_count && i < 20; i++) {
            char buf[10];
            snprintf(buf, sizeof(buf), "%d ", cards[i]);
            strncat(card_str, buf, sizeof(card_str) - strlen(card_str) - 1);
        }
        LOG_WARN("game_service_play_cards: 无效牌型的牌: %s", card_str);
        return -1;
    }
    
    LOG_DEBUG("game_service_play_cards: 识别牌型成功, type=%d, main_rank=%d, card_count=%d", 
              pattern.type, pattern.main_rank, card_count);
    // 打印每张牌的rank用于调试
    char rank_str[300] = {0};
    for (int i = 0; i < card_count && i < 20; i++) {
        char buf[30];
        snprintf(buf, sizeof(buf), "c[%d]=%d(r=%d) ", i, cards[i], get_card_rank(cards[i]));
        strncat(rank_str, buf, sizeof(rank_str) - strlen(rank_str) - 1);
    }
    LOG_DEBUG("game_service_play_cards: 牌的详细信息: %s", rank_str);
    
    // 判断是否需要比较牌型
    // 情况1：上一次出牌的是自己，且连续两个玩家都"不要"了，可以任意出牌（不需要比较）
    // 情况2：连续两个玩家都"不要"，清除限制，可以任意出牌（不需要比较）
    // 情况3：没有上次出牌记录，可以任意出牌（不需要比较）
    // 情况4：其他情况，需要比较是否能压过上家的牌
    pthread_mutex_lock(&g_game_rooms_mutex);
    bool need_compare = false;
    bool can_play_any = false;
    bool should_clear_last_played = false;  // 标记是否应该在出牌成功后清除上次出牌记录
    
    if (state->last_played_count == 0 || state->last_played_uid == 0) {
        // 没有上次出牌记录，可以任意出牌
        can_play_any = true;
        LOG_DEBUG("game_service_play_cards: 没有上次出牌记录，可以任意出牌");
    } else if (state->last_played_uid == uid && state->consecutive_pass_count >= 2) {
        // 上一次出牌的是自己，且连续两个玩家都"不要"了，可以任意出牌（不需要比较）
        can_play_any = true;
        should_clear_last_played = true;  // 标记：出牌成功后清除上次出牌记录
        LOG_DEBUG("game_service_play_cards: 上一次出牌的是自己且连续两个玩家都'不要'，可以任意出牌，不需要比较");
    } else if (state->consecutive_pass_count >= 2) {
        // 连续两个玩家都"不要"，清除限制，可以任意出牌（不需要比较）
        can_play_any = true;
        should_clear_last_played = true;  // 标记：出牌成功后清除上次出牌记录
        LOG_DEBUG("game_service_play_cards: 连续两个玩家都'不要'，清除限制，可以任意出牌");
    } else if (state->last_played_uid != uid) {
        // 需要比较是否能压过上家的牌
        need_compare = true;
    }
    
    if (need_compare) {
        LOG_DEBUG("game_service_play_cards: 需要比较, 上次牌型 type=%d, main_rank=%d, 当前牌型 type=%d, main_rank=%d",
                  state->last_played_pattern.type, state->last_played_pattern.main_rank,
                  pattern.type, pattern.main_rank);
        
        // 打印牌的详细信息用于调试
        char new_cards_str[200] = {0};
        for (int i = 0; i < card_count && i < 20; i++) {
            char buf[10];
            snprintf(buf, sizeof(buf), "%d ", cards[i]);
            strncat(new_cards_str, buf, sizeof(new_cards_str) - strlen(new_cards_str) - 1);
        }
        char old_cards_str[200] = {0};
        for (int i = 0; i < state->last_played_count && i < 20; i++) {
            char buf[10];
            snprintf(buf, sizeof(buf), "%d ", state->last_played_cards[i]);
            strncat(old_cards_str, buf, sizeof(old_cards_str) - strlen(old_cards_str) - 1);
        }
        LOG_DEBUG("game_service_play_cards: 新牌: %s, 旧牌: %s", new_cards_str, old_cards_str);
        
        int compare_result = compare_card_patterns(&pattern, &state->last_played_pattern);
        LOG_DEBUG("game_service_play_cards: 比较结果, compare_result=%d, 新牌型 type=%d main_rank=%d, 旧牌型 type=%d main_rank=%d", 
                 compare_result, pattern.type, pattern.main_rank, 
                 state->last_played_pattern.type, state->last_played_pattern.main_rank);
        if (compare_result <= 0) {
            pthread_mutex_unlock(&g_game_rooms_mutex);
            LOG_WARN("game_service_play_cards: 不能压过上家的牌, room_id=%lu, uid=%lu, 上次牌型 type=%d main_rank=%d, 当前牌型 type=%d main_rank=%d, compare_result=%d", 
                     room_id, uid, 
                     state->last_played_pattern.type, state->last_played_pattern.main_rank,
                     pattern.type, pattern.main_rank, compare_result);
            LOG_WARN("game_service_play_cards: 新牌: %s, 旧牌: %s", new_cards_str, old_cards_str);
            // 打印每张牌的详细信息
            LOG_WARN("game_service_play_cards: 新牌详细信息:");
            for (int i = 0; i < card_count; i++) {
                LOG_WARN("  card[%d]=%d, rank=%d", i, cards[i], get_card_rank(cards[i]));
            }
            LOG_WARN("game_service_play_cards: 旧牌详细信息:");
            for (int i = 0; i < state->last_played_count; i++) {
                LOG_WARN("  last_card[%d]=%d, rank=%d", i, state->last_played_cards[i], get_card_rank(state->last_played_cards[i]));
            }
            return -1;
        }
        LOG_DEBUG("game_service_play_cards: 可以压过, compare_result=%d", compare_result);
    }
    
    // 出牌后重置连续"不要"计数
    state->consecutive_pass_count = 0;
    
    // 如果应该清除上次出牌记录（因为连续两个玩家都"不要"了），则清除
    if (should_clear_last_played) {
        state->last_played_count = 0;
        state->last_played_uid = 0;
        memset(&state->last_played_pattern, 0, sizeof(CardPattern));
        LOG_DEBUG("game_service_play_cards: 清除上次出牌记录（连续两个玩家都'不要'）");
    }
    
    // 从玩家手牌中移除已出的牌（在锁内进行，保证线程安全）
    int hand_count = state->player_card_count[player_index];
    uint8_t *hand_cards = state->player_cards[player_index];
    int removed = 0;
    for (int i = 0; i < card_count && removed < card_count; i++) {
        for (int j = 0; j < hand_count; j++) {
            if (hand_cards[j] == cards[i] && hand_cards[j] != 0) {
                hand_cards[j] = 0;  // 标记为已移除
                removed++;
                break;
            }
        }
    }
    
    // 压缩手牌数组（移除0值）
    int new_count = 0;
    for (int i = 0; i < hand_count; i++) {
        if (hand_cards[i] != 0) {
            hand_cards[new_count++] = hand_cards[i];
        }
    }
    state->player_card_count[player_index] = new_count;
    
    // 检查玩家是否出完牌（游戏结束）
    bool game_ended = false;
    bool landlord_won = false;
    uint64_t winner_uid = 0;
    int saved_landlord_index = -1;
    int saved_landlord_score = 0;
    
    if (new_count == 0 && !state->game_finished) {
        // 玩家出完牌了，游戏结束
        game_ended = true;
        state->game_finished = true;
        winner_uid = uid;
        
        // 判断胜利方并保存必要信息（在锁内）
        saved_landlord_index = state->landlord_index;
        saved_landlord_score = state->landlord_score;
        
        if (player_index == state->landlord_index) {
            // 地主出完牌，地主胜利
            landlord_won = true;
        } else {
            // 农民出完牌，农民胜利
            landlord_won = false;
        }
        
        LOG_INFO("game_service_play_cards: 游戏结束! 玩家%lu出完牌, 胜利方=%s", 
                 uid, landlord_won ? "地主" : "农民");
    }
    
    pthread_mutex_unlock(&g_game_rooms_mutex);
    
    // 停止计时器（在锁外执行，避免死锁）
    game_service_stop_timer(room_id);
    
    // 如果游戏结束，处理胜利逻辑和金币计算
    if (game_ended) {
        // 重新获取房间信息（因为需要玩家UID）
        if (room_store_get(room_id, &room) != 0) {
            LOG_ERROR("game_service_play_cards: 游戏结束时获取房间信息失败, room_id=%lu", room_id);
            return -1;
        }
        
        // 计算金币变化（使用之前保存的值）
        // 基础奖励：50金币 × 倍率（叫分）
        int multiplier = saved_landlord_score;  // 1-4分对应1-4倍
        int64_t base_reward = 50 * multiplier;  // 基础奖励（1分=50, 2分=100, 3分=150, 4分=200）
        
        // 计算每个玩家的金币变化
        int64_t money_changes[3] = {0, 0, 0};
        const char *money_change_reasons[3] = {"", "", ""};
        
        if (landlord_won) {
            // 地主胜利：地主获得 base_reward，每个农民支付 base_reward / 2
            int64_t farmer_pay = base_reward / 2;
            money_changes[saved_landlord_index] = base_reward;
            money_change_reasons[saved_landlord_index] = "地主胜利";
            
            for (int i = 0; i < 3; i++) {
                if (i != saved_landlord_index) {
                    money_changes[i] = -farmer_pay;  // 负数表示扣除
                    money_change_reasons[i] = "地主胜利（支付地主）";
                }
            }
        } else {
            // 农民胜利：每个农民获得 base_reward，地主支付 base_reward × 2（两个农民的奖励）
            int64_t landlord_pay = base_reward * 2;
            money_changes[saved_landlord_index] = -landlord_pay;  // 地主扣除
            money_change_reasons[saved_landlord_index] = "农民胜利（支付两个农民）";
            
            for (int i = 0; i < 3; i++) {
                if (i != saved_landlord_index) {
                    money_changes[i] = base_reward;  // 每个农民获得 base_reward
                    money_change_reasons[i] = "农民胜利";
                }
            }
        }
        
        // 更新每个玩家的金币，并获取最终金币数量
        int64_t player_moneys[3] = {0, 0, 0};
        for (int i = 0; i < 3; i++) {
            uint64_t player_uid = room.player_ids[i];
            if (money_changes[i] != 0) {
                if (user_service_update_money(player_uid, money_changes[i]) == 0) {
                    LOG_INFO("game_service_play_cards: 更新玩家金币, uid=%lu, delta=%ld, reason=%s", 
                             player_uid, money_changes[i], money_change_reasons[i]);
                } else {
                    LOG_ERROR("game_service_play_cards: 更新玩家金币失败, uid=%lu, delta=%ld", 
                             player_uid, money_changes[i]);
                }
            }
            
            // 获取更新后的玩家金币
            User user = {0};
            if (user_service_get(player_uid, &user) == 0) {
                player_moneys[i] = user.money;
            } else {
                LOG_ERROR("game_service_play_cards: 获取玩家金币失败, uid=%lu", player_uid);
            }
        }
        
        // 发送游戏结束消息
        cJSON *game_over_json = cJSON_CreateObject();
        if (game_over_json) {
            cJSON_AddStringToObject(game_over_json, "type", "game_over");
            cJSON_AddNumberToObject(game_over_json, "room_id", (double)room_id);
            cJSON_AddBoolToObject(game_over_json, "landlord_won", landlord_won ? 1 : 0);
            cJSON_AddNumberToObject(game_over_json, "winner_uid", (double)winner_uid);
            cJSON_AddNumberToObject(game_over_json, "winner_index", player_index);
            cJSON_AddNumberToObject(game_over_json, "landlord_index", saved_landlord_index);
            cJSON_AddNumberToObject(game_over_json, "landlord_score", saved_landlord_score);
            cJSON_AddNumberToObject(game_over_json, "multiplier", multiplier);
            cJSON_AddNumberToObject(game_over_json, "base_reward", (double)base_reward);
            
            // 添加每个玩家的金币变化
            cJSON *money_changes_array = cJSON_CreateArray();
            cJSON *player_uids_array = cJSON_CreateArray();
            cJSON *player_moneys_array = cJSON_CreateArray();
            for (int i = 0; i < 3; i++) {
                cJSON_AddItemToArray(money_changes_array, cJSON_CreateNumber((double)money_changes[i]));
                cJSON_AddItemToArray(player_uids_array, cJSON_CreateNumber((double)room.player_ids[i]));
                // 使用字符串表示金币，避免精度丢失
                char money_str[32];
                snprintf(money_str, sizeof(money_str), "%lld", (long long)player_moneys[i]);
                cJSON_AddItemToArray(player_moneys_array, cJSON_CreateString(money_str));
            }
            cJSON_AddItemToObject(game_over_json, "money_changes", money_changes_array);
            cJSON_AddItemToObject(game_over_json, "player_uids", player_uids_array);
            cJSON_AddItemToObject(game_over_json, "player_moneys", player_moneys_array);
            
            char *game_over_json_str = cJSON_Print(game_over_json);
            if (game_over_json_str) {
                server_send_game_message(room_id, 0, game_over_json_str);
                free(game_over_json_str);
            }
            cJSON_Delete(game_over_json);
        }
        
        LOG_INFO("game_service_play_cards: 游戏结束, 胜利方=%s, 倍率=%d, 基础奖励=%ld", 
                 landlord_won ? "地主" : "农民", multiplier, base_reward);
        
        return 0;
    }
    
    // 更新上次出的牌信息
    // 如果 should_clear_last_played 为 true，说明之前已经清除了，现在直接更新为这次出的牌
    // 如果 should_clear_last_played 为 false，说明需要更新为这次出的牌（覆盖之前的记录）
    pthread_mutex_lock(&g_game_rooms_mutex);
    if (card_count <= 20) {
        memcpy(state->last_played_cards, cards, card_count);
        state->last_played_count = card_count;
        state->last_played_uid = uid;
        state->last_played_pattern = pattern;
        LOG_DEBUG("game_service_play_cards: 更新上次出牌记录, uid=%lu, card_count=%d, should_clear=%d, pattern_type=%d, pattern_main_rank=%d", 
                 uid, card_count, should_clear_last_played, pattern.type, pattern.main_rank);
        // 打印保存的牌的详细信息
        char saved_cards_str[200] = {0};
        for (int i = 0; i < card_count && i < 20; i++) {
            char buf[20];
            snprintf(buf, sizeof(buf), "c[%d]=%d(r=%d) ", i, cards[i], get_card_rank(cards[i]));
            strncat(saved_cards_str, buf, sizeof(saved_cards_str) - strlen(saved_cards_str) - 1);
        }
        LOG_DEBUG("game_service_play_cards: 保存的上次出牌: %s", saved_cards_str);
    }
    pthread_mutex_unlock(&g_game_rooms_mutex);
    
    // 广播出牌消息
    cJSON *json = cJSON_CreateObject();
    if (json) {
        cJSON_AddStringToObject(json, "type", "play_cards");
        cJSON_AddNumberToObject(json, "room_id", (double)room_id);
        cJSON_AddNumberToObject(json, "uid", (double)uid);
        cJSON_AddNumberToObject(json, "player_index", player_index);
        
        cJSON *cards_array = cJSON_CreateArray();
        for (int i = 0; i < card_count; i++) {
            cJSON_AddItemToArray(cards_array, cJSON_CreateNumber(cards[i]));
        }
        cJSON_AddItemToObject(json, "cards", cards_array);
        
        // 添加出牌玩家的剩余手牌数
        cJSON_AddNumberToObject(json, "player_card_count", state->player_card_count[player_index]);
        
        char *json_str = cJSON_Print(json);
        if (json_str) {
            server_send_game_message(room_id, 0, json_str);
            free(json_str);
        }
        cJSON_Delete(json);
    }
    
    // 移动到下一个玩家
    int next_player_index = (player_index + 1) % 3;
    pthread_mutex_lock(&g_game_rooms_mutex);
    state->current_player_index = next_player_index;
    pthread_mutex_unlock(&g_game_rooms_mutex);
    
    // 启动下一个玩家的计时器
    game_service_start_timer(room_id, next_player_index);
    
    // 广播轮到下一个玩家
    cJSON *next_json = cJSON_CreateObject();
    if (next_json) {
        cJSON_AddStringToObject(next_json, "type", "next_player_turn");
        cJSON_AddNumberToObject(next_json, "room_id", (double)room_id);
        cJSON_AddNumberToObject(next_json, "current_player_index", next_player_index);
        cJSON_AddNumberToObject(next_json, "current_player_uid", (double)room.player_ids[next_player_index]);
        cJSON_AddNumberToObject(next_json, "remaining_seconds", PLAYER_TIMEOUT_SECONDS);
        cJSON_AddNumberToObject(next_json, "total_seconds", PLAYER_TIMEOUT_SECONDS);
        cJSON_AddStringToObject(next_json, "phase", "playing");
        
        // 检查下一个玩家是否必须出牌（不能跳过）
        pthread_mutex_lock(&g_game_rooms_mutex);
        if (state->consecutive_pass_count >= 2 && 
            state->last_played_uid == room.player_ids[next_player_index] &&
            state->last_played_count > 0) {
            cJSON_AddBoolToObject(next_json, "must_play", 1);  // 必须出牌，不能跳过
            LOG_DEBUG("game_service_play_cards: 下一个玩家必须出牌，不能跳过, uid=%lu", 
                     room.player_ids[next_player_index]);
        }
        pthread_mutex_unlock(&g_game_rooms_mutex);
        
        char *next_json_str = cJSON_Print(next_json);
        if (next_json_str) {
            server_send_game_message(room_id, 0, next_json_str);
            free(next_json_str);
        }
        cJSON_Delete(next_json);
    }
    
    LOG_INFO("game_service_play_cards: 玩家%lu出牌成功, card_count=%d, 下一个玩家索引=%d", uid, card_count, next_player_index);
    
    return 0;
}

// 处理玩家断开连接（WebSocket断开时调用）
int game_service_on_player_disconnect(uint64_t room_id, uint64_t uid) {
    if (room_id == 0 || uid == 0) {
        LOG_WARN("game_service_on_player_disconnect: 无效参数, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    GameRoomState *state = get_game_state(room_id);
    if (!state || !state->initialized) {
        // 游戏未开始，不需要处理
        LOG_DEBUG("game_service_on_player_disconnect: 游戏未开始，无需处理, room_id=%lu", room_id);
        return 0;
    }
    
    // 获取房间信息，找到玩家索引
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("game_service_on_player_disconnect: 获取房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    int player_index = -1;
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == uid) {
            player_index = i;
            break;
        }
    }
    
    if (player_index < 0) {
        LOG_WARN("game_service_on_player_disconnect: 玩家不在房间中, room_id=%lu, uid=%lu", room_id, uid);
        return 0;
    }
    
    LOG_INFO("game_service_on_player_disconnect: 玩家断开连接, room_id=%lu, uid=%lu, player_index=%d, phase=%d", 
             room_id, uid, player_index, state->phase);
    
    pthread_mutex_lock(&g_game_rooms_mutex);
    
    // 标记玩家为离线（清除对应的位）
    state->player_online_bitmap &= ~(1 << player_index);
    LOG_INFO("game_service_on_player_disconnect: 标记玩家离线, player_index=%d, online_bitmap=0x%x, current_player_index=%d", 
             player_index, state->player_online_bitmap, state->current_player_index);
    
    // 不再自动跳过回合，让玩家可以立即重新上线继续游戏
    // 如果当前是该玩家的回合，保持计时器继续运行，等待玩家重新上线或超时
    if (state->current_player_index == player_index && state->timer_active) {
        LOG_INFO("game_service_on_player_disconnect: 当前玩家离线但正在其回合中，保持计时器运行，等待重新上线或超时");
        // 不停止计时器，让超时机制来处理（如果玩家超时未重新上线，game_service_check_timeouts 会自动处理）
    }
    
    pthread_mutex_unlock(&g_game_rooms_mutex);
    
    // 通知其他玩家有玩家离线（但不影响游戏继续）
    cJSON *json = cJSON_CreateObject();
    cJSON_AddStringToObject(json, "type", "player_offline");
    cJSON_AddNumberToObject(json, "room_id", room_id);
    cJSON_AddNumberToObject(json, "uid", uid);
    cJSON_AddNumberToObject(json, "player_index", player_index);
    cJSON_AddStringToObject(json, "message", "有玩家离线，游戏将继续进行");
    
    char *json_str = cJSON_Print(json);
    if (json_str) {
        // 广播给房间内其他在线玩家
        for (int i = 0; i < room.player_count; i++) {
            if (room.player_ids[i] != uid && room.player_ids[i] > 0) {
                server_send_game_message_to_user(room.player_ids[i], json_str);
            }
        }
        free(json_str);
    }
    cJSON_Delete(json);
    
    LOG_INFO("game_service_on_player_disconnect: 已通知其他玩家, room_id=%lu, uid=%lu", room_id, uid);
    
    return 0;
}

// 玩家投票继续游戏（需要3个人都投票才能开始）
int game_service_vote_continue_game(uint64_t room_id, uint64_t uid) {
    if (room_id == 0 || uid == 0) {
        LOG_ERROR("game_service_vote_continue_game: 无效参数, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    GameRoomState *state = get_game_state(room_id);
    if (!state) {
        LOG_ERROR("game_service_vote_continue_game: 获取游戏状态失败, room_id=%lu", room_id);
        return -1;
    }
    
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("game_service_vote_continue_game: 获取房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    // 找到玩家在房间中的索引
    int player_index = -1;
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == uid) {
            player_index = i;
            break;
        }
    }
    
    if (player_index == -1) {
        LOG_ERROR("game_service_vote_continue_game: 玩家不在房间中, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    pthread_mutex_lock(&g_game_rooms_mutex);
    
    // 检查游戏是否已结束
    if (!state->game_finished) {
        pthread_mutex_unlock(&g_game_rooms_mutex);
        LOG_WARN("game_service_vote_continue_game: 游戏未结束，不能投票继续, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    // 检查玩家是否已经投票
    if ((state->continue_game_bitmap & (1 << player_index)) != 0) {
        pthread_mutex_unlock(&g_game_rooms_mutex);
        LOG_WARN("game_service_vote_continue_game: 玩家已经投票, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    // 设置投票位
    state->continue_game_bitmap |= (1 << player_index);
    state->continue_game_count++;
    
    int current_vote_count = state->continue_game_count;
    bool all_voted = (current_vote_count >= room.player_count);
    
    pthread_mutex_unlock(&g_game_rooms_mutex);
    
    // 广播投票更新
    cJSON *vote_json = cJSON_CreateObject();
    if (vote_json) {
        cJSON_AddStringToObject(vote_json, "type", "continue_game_vote");
        cJSON_AddNumberToObject(vote_json, "room_id", (double)room_id);
        cJSON_AddNumberToObject(vote_json, "uid", (double)uid);
        cJSON_AddNumberToObject(vote_json, "player_index", player_index);
        cJSON_AddNumberToObject(vote_json, "vote_count", current_vote_count);
        cJSON_AddNumberToObject(vote_json, "total_players", room.player_count);
        cJSON_AddBoolToObject(vote_json, "all_voted", all_voted ? 1 : 0);
        
        char *vote_json_str = cJSON_Print(vote_json);
        if (vote_json_str) {
            server_send_game_message(room_id, 0, vote_json_str);
            free(vote_json_str);
        }
        cJSON_Delete(vote_json);
    }
    
    LOG_INFO("game_service_vote_continue_game: 玩家%lu投票继续游戏, room_id=%lu, 当前投票数=%d/%d", 
             uid, room_id, current_vote_count, room.player_count);
    
    // 如果所有人都投票了，开始新游戏
    if (all_voted) {
        // 重置投票状态
        pthread_mutex_lock(&g_game_rooms_mutex);
        state->continue_game_bitmap = 0;
        state->continue_game_count = 0;
        pthread_mutex_unlock(&g_game_rooms_mutex);
        
        // 调用原来的继续游戏逻辑
        return game_service_continue_game_internal(room_id);
    }
    
    return 0;
}

// 玩家退出游戏（游戏结束后退出）
int game_service_exit_game(uint64_t room_id, uint64_t uid) {
    if (room_id == 0 || uid == 0) {
        LOG_ERROR("game_service_exit_game: 无效参数, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    GameRoomState *state = get_game_state(room_id);
    if (!state) {
        LOG_ERROR("game_service_exit_game: 获取游戏状态失败, room_id=%lu", room_id);
        return -1;
    }
    
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("game_service_exit_game: 获取房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    // 找到玩家在房间中的索引（在离开之前保存）
    int player_index = -1;
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == uid) {
            player_index = i;
            break;
        }
    }
    
    if (player_index == -1) {
        LOG_ERROR("game_service_exit_game: 玩家不在房间中, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    // 保存退出前的玩家数量
    int remaining_players_count = room.player_count - 1;
    
    // 重置游戏状态（如果有的话，在离开之前清除投票）
    pthread_mutex_lock(&g_game_rooms_mutex);
    if (state->game_finished) {
        // 清除该玩家的投票（如果有）
        if ((state->continue_game_bitmap & (1 << player_index)) != 0) {
            state->continue_game_bitmap &= ~(1 << player_index);
            state->continue_game_count--;
        }
    }
    pthread_mutex_unlock(&g_game_rooms_mutex);
    
    // 从房间中移除玩家
    if (room_service_leave(room_id, uid) != 0) {
        LOG_ERROR("game_service_exit_game: 离开房间失败, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    // 发送退出游戏消息给退出者
    cJSON *exit_json = cJSON_CreateObject();
    if (exit_json) {
        cJSON_AddStringToObject(exit_json, "type", "game_exit_success");
        cJSON_AddNumberToObject(exit_json, "room_id", (double)room_id);
        cJSON_AddNumberToObject(exit_json, "uid", (double)uid);
        
        char *exit_json_str = cJSON_Print(exit_json);
        if (exit_json_str) {
            server_send_game_message_to_user(uid, exit_json_str);
            free(exit_json_str);
        }
        cJSON_Delete(exit_json);
    }
    
    // 通知其他玩家有人退出
    cJSON *notify_json = cJSON_CreateObject();
    if (notify_json) {
        cJSON_AddStringToObject(notify_json, "type", "player_exited_game");
        cJSON_AddNumberToObject(notify_json, "room_id", (double)room_id);
        cJSON_AddNumberToObject(notify_json, "exited_uid", (double)uid);
        cJSON_AddNumberToObject(notify_json, "remaining_players", remaining_players_count);
        
        char *notify_json_str = cJSON_Print(notify_json);
        if (notify_json_str) {
            server_send_game_message(room_id, uid, notify_json_str);  // 发送给除了退出者外的所有玩家
            free(notify_json_str);
        }
        cJSON_Delete(notify_json);
    }
    
    // 如果还有2个或更多玩家，重置游戏状态，让他们回到房间等待状态
    if (remaining_players_count >= 2) {
        // 重置游戏状态，回到等待状态
        pthread_mutex_lock(&g_game_rooms_mutex);
        state->phase = GAME_PHASE_WAITING;
        state->game_finished = false;
        state->continue_game_bitmap = 0;
        state->continue_game_count = 0;
        state->current_player_index = -1;
        state->timer_start_time = 0;
        state->timer_active = false;
        state->call_start_player_index = -1;
        state->call_round = 0;
        state->landlord_index = -1;
        state->landlord_score = 0;
        state->call_phase_finished = false;
        state->waiting_hand_ack = false;
        state->hand_ack_bitmap = 0;
        state->hand_ack_count = 0;
        state->last_played_count = 0;
        state->last_played_uid = 0;
        state->consecutive_pass_count = 0;
        memset(state->player_scores, 0, sizeof(state->player_scores));
        memset(state->player_first_score_round, -1, sizeof(state->player_first_score_round));
        memset(&state->last_played_pattern, 0, sizeof(CardPattern));
        pthread_mutex_unlock(&g_game_rooms_mutex);
        
        // 停止计时器
        game_service_stop_timer(room_id);
        
        // 更新房间状态（设为未开始）
        Room updated_room = {0};
        if (room_store_get(room_id, &updated_room) == 0) {
            updated_room.is_started = false;
            updated_room.updated_at = time(NULL);
            room_store_update(room_id, &updated_room);
            
            // 通知剩余玩家回到房间
            cJSON *back_to_room_json = cJSON_CreateObject();
            if (back_to_room_json) {
                cJSON_AddStringToObject(back_to_room_json, "type", "back_to_room");
                cJSON_AddNumberToObject(back_to_room_json, "room_id", (double)room_id);
                cJSON_AddStringToObject(back_to_room_json, "message", "有玩家退出游戏，已返回房间等待状态");
                
                char *back_json_str = cJSON_Print(back_to_room_json);
                if (back_json_str) {
                    server_send_game_message(room_id, 0, back_json_str);
                    free(back_json_str);
                }
                cJSON_Delete(back_to_room_json);
            }
        }
    }
    
    LOG_INFO("game_service_exit_game: 玩家%lu退出游戏, room_id=%lu, 剩余玩家数=%d", 
             uid, room_id, remaining_players_count);
    
    return 0;
}

// 内部函数：继续游戏（重新洗牌发牌，开始新一局）
static int game_service_continue_game_internal(uint64_t room_id) {
    if (room_id == 0) {
        LOG_ERROR("game_service_continue_game_internal: 无效参数, room_id=%lu", room_id);
        return -1;
    }
    
    GameRoomState *state = get_game_state(room_id);
    if (!state) {
        LOG_ERROR("game_service_continue_game_internal: 获取游戏状态失败, room_id=%lu", room_id);
        return -1;
    }
    
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("game_service_continue_game_internal: 获取房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    pthread_mutex_lock(&g_game_rooms_mutex);
    
    // 重置游戏状态（保留房间ID）
    state->phase = GAME_PHASE_WAITING;
    state->current_player_index = -1;
    state->timer_start_time = 0;
    state->timer_active = false;
    state->call_start_player_index = -1;
    state->call_round = 0;
    state->landlord_index = -1;
    state->landlord_score = 0;
    state->call_phase_finished = false;
    state->game_finished = false;
    state->waiting_hand_ack = false;
    state->hand_ack_bitmap = 0;
    state->hand_ack_count = 0;
    state->continue_game_bitmap = 0;
    state->continue_game_count = 0;
    state->last_played_count = 0;
    state->last_played_uid = 0;
    state->consecutive_pass_count = 0;
    memset(state->player_scores, 0, sizeof(state->player_scores));
    memset(state->player_first_score_round, -1, sizeof(state->player_first_score_round));
    memset(&state->last_played_pattern, 0, sizeof(CardPattern));
    
    pthread_mutex_unlock(&g_game_rooms_mutex);
    
    // 停止计时器
    game_service_stop_timer(room_id);
    
    // 重新初始化牌堆、洗牌、发牌
    if (game_service_init_cards(room_id) != 0) {
        LOG_ERROR("game_service_continue_game_internal: 初始化牌堆失败, room_id=%lu", room_id);
        return -1;
    }
    
    if (game_service_shuffle_cards(room_id) != 0) {
        LOG_ERROR("game_service_continue_game_internal: 洗牌失败, room_id=%lu", room_id);
        return -1;
    }
    
    if (game_service_deal_cards(room_id) != 0) {
        LOG_ERROR("game_service_continue_game_internal: 发牌失败, room_id=%lu", room_id);
        return -1;
    }
    
    // 发送新手牌给所有玩家
    for (int i = 0; i < room.player_count; i++) {
        game_service_send_hand_cards(room_id, room.player_ids[i]);
    }
    
    // 启动叫地主阶段
    pthread_mutex_lock(&g_game_rooms_mutex);
    state->phase = GAME_PHASE_CALL_LANDLORD;
    // 随机选择起始玩家
    srand((unsigned int)time(NULL));
    state->call_start_player_index = rand() % 3;
    state->current_player_index = state->call_start_player_index;
    state->call_round = 1;
    pthread_mutex_unlock(&g_game_rooms_mutex);
    
    // 启动计时器
    game_service_start_timer(room_id, state->call_start_player_index);
    
    // 广播叫地主阶段开始
    uint64_t start_player_uid = room.player_ids[state->call_start_player_index];
    cJSON *json = cJSON_CreateObject();
    if (json) {
        cJSON_AddStringToObject(json, "type", "call_landlord_phase_start");
        cJSON_AddNumberToObject(json, "room_id", (double)room_id);
        cJSON_AddNumberToObject(json, "current_player_index", state->call_start_player_index);
        cJSON_AddNumberToObject(json, "current_player_uid", (double)start_player_uid);
        cJSON_AddNumberToObject(json, "remaining_seconds", PLAYER_TIMEOUT_SECONDS);
        cJSON_AddNumberToObject(json, "total_seconds", PLAYER_TIMEOUT_SECONDS);
        cJSON_AddNumberToObject(json, "current_round", 1);
        cJSON_AddNumberToObject(json, "current_score", 1);
        
        char *json_str = cJSON_Print(json);
        if (json_str) {
            server_send_game_message(room_id, 0, json_str);
            free(json_str);
        }
        cJSON_Delete(json);
    }
    
    LOG_INFO("game_service_continue_game_internal: 继续游戏成功, room_id=%lu, 新的叫地主阶段开始", room_id);
    
    return 0;
}
