//
// Created by yiyu on 2025/12/15.
//

// 房间数据存储（全内存 + 哈希表）
// 所有活跃房间都在内存中，零文件I/O，高性能
#ifndef PUKER_ROOM_STORE_H
#define PUKER_ROOM_STORE_H

#include "../utils/config.h"
#define MAX_ROOM_PLAYERS CONFIG_ROOM_MAX_PLAYERS
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint64_t room_id;              // 房间ID（主键）
    char name[64];                 // 房间名称
    bool is_private;               // 是否是私人房间
    bool is_full;                  // 是否满员
    uint64_t player_ids[MAX_ROOM_PLAYERS];  // 玩家ID数组（最多3人）
    bool player_ready[MAX_ROOM_PLAYERS];    // 玩家准备状态数组（对应player_ids的位置）
    bool is_started;                 // 是否已经开始游戏
    int player_count;              // 当前玩家数量
    uint64_t room_chat_id;         // 房间聊天记录ID
    uint64_t owner_id;             // 房主ID
    uint64_t created_at;           // 创建时间
    uint64_t updated_at;           // 更新时间
} Room;

// 房间列表（内存结构，动态数组）
typedef struct {
    uint32_t room_count;           // 房间数量
    Room *rooms;                   // 房间数组（动态分配）
} RoomList;

// ==================== 核心操作（全内存） ====================

// 创建房间（在内存中创建，立即生效）
// 注意：WAL写入由Service层（room_service_create）处理
int room_store_create(const Room *room);

// 读取房间（直接从内存读取，O(1)）
// 如果房间不存在返回-1
int room_store_get(uint64_t room_id, Room *room);

// 更新房间信息（直接更新内存，O(1)）
int room_store_update(uint64_t room_id, const Room *room);

// 删除房间（从内存中删除）
int room_store_delete(uint64_t room_id);

// 检查房间是否存在（内存中）
bool room_store_exists(uint64_t room_id);

// 获取所有公开房间列表（用于大厅，从内存中获取）
// 返回的 RoomList 需要调用 room_store_free_room_list 释放
int room_store_list_public(RoomList **list);

// 释放房间列表（由读取函数返回的房间列表）
// list: 房间列表指针
void room_store_free_room_list(RoomList *list);

// 设置玩家准备状态
// room_id: 房间ID
// player_uid: 玩家ID
// ready: 是否准备好（true=准备好，false=取消准备）
// 返回0成功，-1失败
int room_store_set_player_ready(uint64_t room_id, uint64_t player_uid, bool ready);

// 检查所有玩家是否都准备好了
// room_id: 房间ID
// 返回true表示所有玩家都准备好了，false表示还有玩家未准备好
bool room_store_all_players_ready(uint64_t room_id);

// 清除所有玩家的准备状态（游戏开始后调用）
// room_id: 房间ID
// 返回0成功，-1失败
int room_store_clear_all_ready(uint64_t room_id);

// ==================== UID生成器 ====================

// 初始化房间ID生成器（从文件恢复）
int room_store_uid_init(void);

// 获取下一个房间ID（原子操作，线程安全）
uint64_t room_store_get_next_uid(void);

// 退出时强制保存房间ID计数器
void room_store_uid_save(void);

// ==================== 文件持久化（可选，用于恢复） ====================

// 写入房间到文件（用于持久化快照，可选）
// 通常在房间创建/删除/游戏结束时调用
// 游戏过程中不需要调用（性能优化）
int room_store_write_to_file(uint64_t room_id, const Room *room);

// 从文件读取房间（用于启动时恢复）
// 注意：正常运行时应该从内存读取，此函数仅用于恢复
int room_store_read_from_file(uint64_t room_id, Room *room);

// ==================== 初始化/清理 ====================

// 初始化房间存储系统（分配内存哈希表等）
int room_store_init(void);

// 清理房间存储系统（释放内存等）
void room_store_cleanup(void);

// 其实崩溃就全被崩溃就好了呀，我为什么要恢复这个呢？我的这个不需要恢复房间的功能，我只是单纯需要记录一下房间的聊天信息而已。

#endif //PUKER_ROOM_STORE_H