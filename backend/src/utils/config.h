//
// Created by yiyu on 2025/12/16.
// 统一配置管理
//

#ifndef PUKER_CONFIG_H
#define PUKER_CONFIG_H

#include <stdint.h>
#include <stddef.h>

// ==================== 服务器配置 ====================
#define CONFIG_SERVER_PORT                8080
#define CONFIG_SERVER_MAX_CONNECTIONS     10000
#define CONFIG_SERVER_EPOLL_MAX_EVENTS    1024
#define CONFIG_SERVER_THREAD_POOL_SIZE    20
#define CONFIG_SERVER_CONNECTION_TIMEOUT  5  // 秒
#define CONFIG_SERVER_STORAGE_THREAD_POOL_SIZE 4

// ==================== WAL配置 ====================
#define CONFIG_WAL_DIR                    "../data/wal"
#define CONFIG_WAL_PREFIX                 "wal"
#define CONFIG_WAL_MAX_FILE_SIZE          (100 * 1024 * 1024)  // 100MB
#define CONFIG_WAL_CHECKPOINT_INTERVAL    300  // 秒（5分钟）

// ==================== 日志配置 ====================
// LOG_LEVEL_DEBUG 在 log.h 中定义

// ==================== 房间配置 ====================
#define CONFIG_ROOM_MAX_PLAYERS           3
#define CONFIG_ROOM_PAGE_SIZE             20
#define CONFIG_ROOM_HASH_SIZE             256
#define CONFIG_ROOM_SAVE_INTERVAL_COUNT   100  // 每100次操作保存一次
#define CONFIG_ROOM_SAVE_INTERVAL_TIME    10   // 每10秒保存一次

// ==================== 房间消息配置 ====================
#define CONFIG_ROOM_MSG_HASH_SIZE         256
#define CONFIG_ROOM_MSG_MAX_LENGTH        200
#define CONFIG_ROOM_MSG_MAX_COUNT         100

// ==================== 聊天消息配置 ====================
#define CONFIG_CHAT_PRIVATE_MSG_SIZE      200
#define CONFIG_CHAT_PRIVATE_RECORD_SIZE   224  // 200 + 8 + 8 + 8 = 224
#define CONFIG_CHAT_ROOM_MSG_SIZE         200
#define CONFIG_CHAT_ROOM_RECORD_SIZE      216  // 200 + 8 + 8 = 216

// ==================== 缓冲区配置 ====================
#define CONFIG_BUFFER_DEFAULT_SIZE        4096
#define CONFIG_BUFFER_MAX_CAPACITY        (16 * 1024 * 1024)  // 16MB
#define CONFIG_BUFFER_CONNECTION_READ     4096
#define CONFIG_BUFFER_CONNECTION_WRITE    4096

// ==================== WebSocket配置 ====================
#define CONFIG_WS_READ_BUF_SIZE           4096
#define CONFIG_WS_WRITE_BUF_SIZE          65536
#define CONFIG_WS_MAX_PAYLOAD_LENGTH      65535  // 最大有效载荷长度

// ==================== 文件路径配置 ====================
#define CONFIG_PATH_DATA_BASE             "../data"
#define CONFIG_PATH_SHUTDOWN_FLAG         "../data/.shutdown_clean"
#define CONFIG_PATH_WAL_DIR               "../data/wal"
#define CONFIG_PATH_USERS_DIR             "../data/users"
#define CONFIG_PATH_UID_COUNTER           "../data/users/.uid_counter"
#define CONFIG_PATH_EMAIL_INDEX           "../data/users/.email_index"
#define CONFIG_PATH_ROOMS_DIR             "../data/rooms"
#define CONFIG_PATH_ROOM_ID_COUNTER       "../data/rooms/.room_id_counter"
#define CONFIG_PATH_FRIENDS_DIR           "../data/friends"
#define CONFIG_PATH_CHAT_DIR              "../data/chat"
#define CONFIG_PATH_CHAT_PRIVATE_DIR      "../data/chat/private"
#define CONFIG_PATH_CHAT_ROOM_DIR         "../data/chat/room"

// ==================== WebSocket URL配置 ====================
#define CONFIG_WS_HOST                    "localhost"
#define CONFIG_WS_PORT                    8080
#define CONFIG_WS_PATH                    "/ws"

// ==================== 目录权限配置 ====================
#define CONFIG_DIR_MODE                   0755

// ==================== 用户存储配置 ====================
#define CONFIG_USER_CACHE_HASH_SIZE       1024  // 用户缓存哈希表大小
#define CONFIG_USER_CACHE_MAX_SIZE        1000  // 用户缓存最大容量
#define CONFIG_USER_CACHE_TIMEOUT_SEC     30    // 用户缓存超时时间（秒）
#define CONFIG_EMAIL_INDEX_HASH_SIZE      1024  // Email索引哈希表大小
#define CONFIG_EMAIL_INDEX_MAX_SIZE       10000 // Email索引最大容量

// 文件格式说明：
// 用户文件格式：{uid}.dat
// 好友文件格式：{uid}.friends
// 私聊消息格式：{uid1}_{uid2}.log (确保 uid1 < uid2)
// 房间消息格式：{room_id}.log
// 房间文件格式：{room_id}.dat

// ==================== 其他常量配置 ====================
#define CONFIG_ROUTER_PATH_MAX_SIZE       512
#define CONFIG_ROUTER_TOKEN_MAX_SIZE      512
#define CONFIG_ROUTER_JSON_BODY_MAX_SIZE  512
#define CONFIG_ROUTER_PATTERN_MAX_SIZE    256

// ==================== 函数声明 ====================

// 获取WebSocket URL（动态生成）
// url_buf: 输出缓冲区
// url_size: 缓冲区大小
// room_id: 房间ID
// 返回生成的URL长度，失败返回-1
int config_get_websocket_url(char *url_buf, size_t url_size, uint64_t room_id);

// 获取用户文件路径
// path_buf: 输出缓冲区
// path_size: 缓冲区大小
// uid: 用户ID
// 返回路径长度，失败返回-1
int config_get_user_file_path(char *path_buf, size_t path_size, uint64_t uid);

// 获取房间文件路径
// path_buf: 输出缓冲区
// path_size: 缓冲区大小
// room_id: 房间ID
// 返回路径长度，失败返回-1
int config_get_room_file_path(char *path_buf, size_t path_size, uint64_t room_id);

// 获取好友文件路径
// path_buf: 输出缓冲区
// path_size: 缓冲区大小
// uid: 用户ID
// 返回路径长度，失败返回-1
int config_get_friend_file_path(char *path_buf, size_t path_size, uint64_t uid);

// 获取私聊消息文件路径（确保 uid1 < uid2）
// path_buf: 输出缓冲区
// path_size: 缓冲区大小
// uid1: 用户1 ID
// uid2: 用户2 ID
// 返回路径长度，失败返回-1
int config_get_chat_private_file_path(char *path_buf, size_t path_size, uint64_t uid1, uint64_t uid2);

// 获取房间消息文件路径
// path_buf: 输出缓冲区
// path_size: 缓冲区大小
// room_id: 房间ID
// 返回路径长度，失败返回-1
int config_get_chat_room_file_path(char *path_buf, size_t path_size, uint64_t room_id);

#endif //PUKER_CONFIG_H
