//
// Created by yiyu on 2025/12/15.
//
//聊天记录存储
#ifndef PUKER_CHAT_STORE_H
#define PUKER_CHAT_STORE_H
#include <stddef.h>
#include <stdint.h>

// storage/chat_store.h

#include "../utils/config.h"
#define PRIVATE_MSG_MESSAGE_SIZE CONFIG_CHAT_PRIVATE_MSG_SIZE
#define PRIVATE_MSG_RECORD_SIZE CONFIG_CHAT_PRIVATE_RECORD_SIZE

// 私聊消息（固定长度结构）
typedef struct {
    char message[PRIVATE_MSG_MESSAGE_SIZE];  // 消息内容（固定200字节，超过会截断为197字节+"..."）
    uint64_t timestamp;                      // 时间戳（秒）
    uint64_t from_uid;                       // 发送者ID
    uint64_t to_uid;                         // 接收者ID
} PrivateChatMessage;

// 私聊消息列表（内存结构，动态数组）
typedef struct {
    uint32_t message_count;              // 消息数量
    PrivateChatMessage *messages;        // 消息数组（动态分配）
} PrivateChatMessageList;

/*存储方式：
文件路径：data/chat/private/{uid1}_{uid2}.log（确保 uid1 < uid2）
格式：追加模式（append-only），二进制记录，固定长度
每条记录：[message(200)][timestamp(8)][from_uid(8)][to_uid(8)] = 224字节
索引计算：index = file_size / 224，通过索引直接定位：offset = index * 224
如果消息超过200字节，会截断为前197字节+"..."（3字节）*/

#define ROOM_MSG_MESSAGE_SIZE CONFIG_CHAT_ROOM_MSG_SIZE
#define ROOM_MSG_RECORD_SIZE CONFIG_CHAT_ROOM_RECORD_SIZE

// 房间聊天消息（固定长度结构）
typedef struct {
    char message[ROOM_MSG_MESSAGE_SIZE];  // 消息内容（固定200字节，超过会截断为197字节+"..."）
    uint64_t timestamp;                   // 时间戳
    uint64_t uid;                         // 发送者ID
} RoomChatMessage;

/*存储方式：
文件路径：data/chat/room/{room_id}.log
格式：追加模式（append-only），二进制记录，固定长度
每条记录：[message(200)][timestamp(8)][uid(8)] = 216字节
索引计算：index = file_size / 216，通过索引直接定位：offset = index * 216
如果消息超过200字节，会截断为前197字节+"..."（3字节）*/

//==================好友聊天的部分======================================
//写入私聊消息到文件中
int chat_store_write_private_message(uint64_t uid1, uint64_t uid2,
                                    uint64_t timestamp,
                                    const char *message,
                                    size_t msg_len);

// 获取最近的N条消息（从新到旧）
// 返回的消息数组，list->messages[0] 是最新的，list->messages[list->message_count-1] 是最旧的
// start_index: 返回起始索引（最新消息的索引），可用于后续分页
// 返回的 PrivateChatMessageList 需要调用 chat_store_free_message_list 释放
int chat_store_get_private_history_recent(uint64_t uid1, uint64_t uid2,
                                   int limit,
                                   PrivateChatMessageList **list,
                                   uint64_t *start_index);

// 通过索引获取消息（快速分页）
// start_index: 起始索引（从0开始，0表示最早的消息）
// limit: 获取多少条消息
// 返回的消息数组，list->messages[0] 是 start_index 对应的消息，按时间正序排列
// 返回的 PrivateChatMessageList 需要调用 chat_store_free_message_list 释放
int chat_store_get_private_history_by_index(uint64_t uid1, uint64_t uid2,
                                            uint64_t start_index,
                                            int limit,
                                            PrivateChatMessageList **list);

// 获取指定时间之前的N条消息（更早的消息）
// before_timestamp: 最后一条消息的时间戳（不包含）
// 注意：此函数通过遍历实现，性能不如索引方式，建议使用索引分页
// 返回的 PrivateChatMessageList 需要调用 chat_store_free_message_list 释放
int chat_store_get_private_history_before(uint64_t uid1, uint64_t uid2,
                                   uint64_t before_timestamp,
                                   int limit,
                                   PrivateChatMessageList **list);

// 释放消息列表（由读取函数返回的消息列表）
// list: 消息列表指针
void chat_store_free_message_list(PrivateChatMessageList *list);
//=====================房间聊天的部分======================================
int chat_store_write_room_message(uint64_t room_id, uint64_t uid,
                                  uint64_t timestamp,
                                  const char *message,
                                  size_t msg_len);
//=======================================================================
#endif //PUKER_CHAT_STORE_H