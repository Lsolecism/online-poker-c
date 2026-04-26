//
// Created by yiyu on 2025/01/03.
//
// 房间消息内存存储（不持久化）
#ifndef PUKER_ROOM_MESSAGE_STORE_H
#define PUKER_ROOM_MESSAGE_STORE_H

#include <stdint.h>
#include "../utils/config.h"

#define ROOM_MSG_MAX_LENGTH CONFIG_ROOM_MSG_MAX_LENGTH
#define ROOM_MSG_MAX_COUNT CONFIG_ROOM_MSG_MAX_COUNT

// 房间消息结构
typedef struct {
    char message[ROOM_MSG_MAX_LENGTH];  // 消息内容
    uint64_t timestamp;                  // 时间戳（秒）
    uint64_t uid;                        // 发送者ID
    char user_name[64];                  // 发送者名称（可选，用于快速显示）
} RoomMessage;

// 房间消息列表（内存结构，动态数组）
typedef struct {
    uint32_t message_count;              // 消息数量
    RoomMessage *messages;               // 消息数组（动态分配）
} RoomMessageList;

// ==================== 核心操作（全内存） ====================

// 初始化消息存储（在服务器启动时调用）
int room_message_store_init(void);

// 添加消息到房间
// 如果房间消息超过MAX_COUNT，删除最旧的消息
int room_message_store_add(uint64_t room_id, uint64_t uid, const char *user_name, const char *message);

// 获取房间的新消息（since_timestamp之后的消息）
// 返回的 RoomMessageList 需要调用 room_message_store_free_list 释放
// since_timestamp = 0 表示获取所有消息
int room_message_store_get_new(uint64_t room_id, uint64_t since_timestamp, RoomMessageList **list);

// 获取房间的最近N条消息
// 返回的 RoomMessageList 需要调用 room_message_store_free_list 释放
int room_message_store_get_recent(uint64_t room_id, int limit, RoomMessageList **list);

// 清理房间的所有消息（房间解散时调用）
void room_message_store_clear(uint64_t room_id);

// 释放消息列表内存
void room_message_store_free_list(RoomMessageList *list);

// 清理所有消息（服务器关闭时调用）
void room_message_store_cleanup(void);

#endif // PUKER_ROOM_MESSAGE_STORE_H







