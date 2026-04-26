//
// Created by yiyu on 2025/01/03.
//

#include "room_message_store.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../utils/log.h"
#include "../utils/config.h"

#define ROOM_MSG_HASH_SIZE CONFIG_ROOM_MSG_HASH_SIZE

// 消息节点（哈希表节点，开链法处理冲突）
typedef struct MessageNode {
    uint64_t room_id;
    RoomMessage *messages;      // 消息数组
    size_t count;                // 当前消息数量
    size_t capacity;             // 数组容量
    uint64_t last_message_time;  // 最后一条消息的时间戳
    struct MessageNode *next;    // 冲突链
} MessageNode;

// 消息存储全局状态
static struct {
    MessageNode **hash_table;  // 哈希表数组
    size_t hash_size;          // 哈希表大小
    size_t count;              // 当前房间数量
    pthread_rwlock_t rwlock;   // 读写锁（读多写少）
    bool initialized;          // 是否已初始化
} g_message_store = {
    .hash_table = NULL,
    .hash_size = ROOM_MSG_HASH_SIZE,
    .count = 0,
    .rwlock = PTHREAD_RWLOCK_INITIALIZER,
    .initialized = false
};

// ==================== 辅助函数 ====================

// 在哈希表中查找消息节点
static MessageNode* find_message_node(uint64_t room_id) {
    size_t index = room_id % g_message_store.hash_size;
    MessageNode *node = g_message_store.hash_table[index];
    
    while (node) {
        if (node->room_id == room_id) {
            return node;
        }
        node = node->next;
    }
    return NULL;
}

// 创建新的消息节点
static MessageNode* create_message_node(uint64_t room_id) {
    MessageNode *node = malloc(sizeof(MessageNode));
    if (!node) {
        return NULL;
    }
    
    node->room_id = room_id;
    node->capacity = ROOM_MSG_MAX_COUNT;
    node->count = 0;
    node->last_message_time = 0;
    node->next = NULL;
    
    // 分配消息数组
    node->messages = calloc(node->capacity, sizeof(RoomMessage));
    if (!node->messages) {
        free(node);
        return NULL;
    }
    
    return node;
}

// 添加消息到节点（如果超过容量，删除最旧的消息）
static int add_message_to_node(MessageNode *node, uint64_t uid, const char *user_name, const char *message) {
    if (!node || !message) {
        return -1;
    }
    
    uint64_t timestamp = time(NULL);
    
    // 如果消息数量已达到容量，删除最旧的消息（数组左移）
    if (node->count >= node->capacity) {
        // 删除第一条消息，后面的消息前移
        memmove(&node->messages[0], &node->messages[1], 
                (node->count - 1) * sizeof(RoomMessage));
        node->count--;
    }
    
    // 添加新消息到末尾
    RoomMessage *msg = &node->messages[node->count];
    msg->timestamp = timestamp;
    msg->uid = uid;
    
    // 复制用户名（如果有）
    if (user_name) {
        strncpy(msg->user_name, user_name, sizeof(msg->user_name) - 1);
        msg->user_name[sizeof(msg->user_name) - 1] = '\0';
    } else {
        msg->user_name[0] = '\0';
    }
    
    // 复制消息内容
    size_t msg_len = strlen(message);
    if (msg_len >= ROOM_MSG_MAX_LENGTH) {
        strncpy(msg->message, message, ROOM_MSG_MAX_LENGTH - 1);
        msg->message[ROOM_MSG_MAX_LENGTH - 1] = '\0';
    } else {
        strcpy(msg->message, message);
    }
    
    node->count++;
    node->last_message_time = timestamp;
    
    return 0;
}

// ==================== 初始化/清理 ====================

// 初始化消息存储系统
int room_message_store_init(void) {
    if (g_message_store.initialized) {
        return 0;  // 已经初始化
    }
    
    // 分配哈希表
    g_message_store.hash_table = calloc(g_message_store.hash_size, sizeof(MessageNode*));
    if (!g_message_store.hash_table) {
        LOG_ERROR("分配消息哈希表失败");
        return -1;
    }
    
    g_message_store.initialized = true;
    g_message_store.count = 0;
    
    LOG_DEBUG("房间消息存储初始化成功");
    return 0;
}

// 清理所有消息
void room_message_store_cleanup(void) {
    if (!g_message_store.initialized) {
        return;
    }
    
    pthread_rwlock_wrlock(&g_message_store.rwlock);
    
    // 遍历所有节点，释放内存
    for (size_t i = 0; i < g_message_store.hash_size; i++) {
        MessageNode *node = g_message_store.hash_table[i];
        while (node) {
            MessageNode *next = node->next;
            if (node->messages) {
                free(node->messages);
            }
            free(node);
            node = next;
        }
    }
    
    free(g_message_store.hash_table);
    g_message_store.hash_table = NULL;
    g_message_store.initialized = false;
    g_message_store.count = 0;
    
    pthread_rwlock_unlock(&g_message_store.rwlock);
    
    LOG_DEBUG("房间消息存储清理完成");
}

// ==================== 核心操作 ====================

// 添加消息到房间
int room_message_store_add(uint64_t room_id, uint64_t uid, const char *user_name, const char *message) {
    if (room_id == 0 || uid == 0 || !message) {
        LOG_ERROR("room_message_store_add: 无效的参数");
        return -1;
    }
    
    if (!g_message_store.initialized) {
        if (room_message_store_init() != 0) {
            return -1;
        }
    }
    
    pthread_rwlock_wrlock(&g_message_store.rwlock);
    
    // 查找或创建消息节点
    MessageNode *node = find_message_node(room_id);
    if (!node) {
        // 创建新节点
        node = create_message_node(room_id);
        if (!node) {
            pthread_rwlock_unlock(&g_message_store.rwlock);
            LOG_ERROR("创建消息节点失败: room_id=%lu", room_id);
            return -1;
        }
        
        // 插入哈希表
        size_t index = room_id % g_message_store.hash_size;
        node->next = g_message_store.hash_table[index];
        g_message_store.hash_table[index] = node;
        g_message_store.count++;
    }
    
    // 添加消息
    int result = add_message_to_node(node, uid, user_name, message);
    
    pthread_rwlock_unlock(&g_message_store.rwlock);
    
    if (result == 0) {
        LOG_DEBUG("添加房间消息成功: room_id=%lu, uid=%lu", room_id, uid);
    }
    
    return result;
}

// 获取房间的新消息（since_timestamp之后的消息）
int room_message_store_get_new(uint64_t room_id, uint64_t since_timestamp, RoomMessageList **list) {
    if (room_id == 0 || !list) {
        return -1;
    }
    
    if (!g_message_store.initialized) {
        // 返回空列表
        RoomMessageList *result = malloc(sizeof(RoomMessageList));
        if (!result) {
            return -1;
        }
        result->message_count = 0;
        result->messages = NULL;
        *list = result;
        return 0;
    }
    
    pthread_rwlock_rdlock(&g_message_store.rwlock);
    
    MessageNode *node = find_message_node(room_id);
    if (!node || node->count == 0) {
        pthread_rwlock_unlock(&g_message_store.rwlock);
        // 返回空列表
        RoomMessageList *result = malloc(sizeof(RoomMessageList));
        if (!result) {
            return -1;
        }
        result->message_count = 0;
        result->messages = NULL;
        *list = result;
        return 0;
    }
    
    // 计算新消息数量
    uint32_t new_count = 0;
    if (since_timestamp == 0) {
        // 获取所有消息
        new_count = (uint32_t)node->count;
    } else {
        // 统计since_timestamp之后的消息
        for (size_t i = 0; i < node->count; i++) {
            if (node->messages[i].timestamp > since_timestamp) {
                new_count++;
            }
        }
    }
    
    if (new_count == 0) {
        pthread_rwlock_unlock(&g_message_store.rwlock);
        // 返回空列表
        RoomMessageList *result = malloc(sizeof(RoomMessageList));
        if (!result) {
            return -1;
        }
        result->message_count = 0;
        result->messages = NULL;
        *list = result;
        return 0;
    }
    
    // 分配结果结构
    RoomMessageList *result = malloc(sizeof(RoomMessageList));
    if (!result) {
        pthread_rwlock_unlock(&g_message_store.rwlock);
        return -1;
    }
    
    result->messages = malloc(sizeof(RoomMessage) * new_count);
    if (!result->messages) {
        free(result);
        pthread_rwlock_unlock(&g_message_store.rwlock);
        return -1;
    }
    
    result->message_count = new_count;
    
    // 复制新消息
    uint32_t idx = 0;
    for (size_t i = 0; i < node->count && idx < new_count; i++) {
        if (since_timestamp == 0 || node->messages[i].timestamp > since_timestamp) {
            result->messages[idx++] = node->messages[i];
        }
    }
    
    pthread_rwlock_unlock(&g_message_store.rwlock);
    
    *list = result;
    return 0;
}

// 获取房间的最近N条消息
int room_message_store_get_recent(uint64_t room_id, int limit, RoomMessageList **list) {
    if (room_id == 0 || limit <= 0 || !list) {
        return -1;
    }
    
    if (!g_message_store.initialized) {
        // 返回空列表
        RoomMessageList *result = malloc(sizeof(RoomMessageList));
        if (!result) {
            return -1;
        }
        result->message_count = 0;
        result->messages = NULL;
        *list = result;
        return 0;
    }
    
    pthread_rwlock_rdlock(&g_message_store.rwlock);
    
    MessageNode *node = find_message_node(room_id);
    if (!node || node->count == 0) {
        pthread_rwlock_unlock(&g_message_store.rwlock);
        // 返回空列表
        RoomMessageList *result = malloc(sizeof(RoomMessageList));
        if (!result) {
            return -1;
        }
        result->message_count = 0;
        result->messages = NULL;
        *list = result;
        return 0;
    }
    
    // 计算实际要返回的消息数量
    uint32_t actual_count = (node->count < (size_t)limit) ? (uint32_t)node->count : (uint32_t)limit;
    
    // 分配结果结构
    RoomMessageList *result = malloc(sizeof(RoomMessageList));
    if (!result) {
        pthread_rwlock_unlock(&g_message_store.rwlock);
        return -1;
    }
    
    result->messages = malloc(sizeof(RoomMessage) * actual_count);
    if (!result->messages) {
        free(result);
        pthread_rwlock_unlock(&g_message_store.rwlock);
        return -1;
    }
    
    result->message_count = actual_count;
    
    // 复制最近N条消息（从数组末尾开始）
    size_t start_idx = node->count - actual_count;
    for (uint32_t i = 0; i < actual_count; i++) {
        result->messages[i] = node->messages[start_idx + i];
    }
    
    pthread_rwlock_unlock(&g_message_store.rwlock);
    
    *list = result;
    return 0;
}

// 清理房间的所有消息
void room_message_store_clear(uint64_t room_id) {
    if (room_id == 0 || !g_message_store.initialized) {
        return;
    }
    
    pthread_rwlock_wrlock(&g_message_store.rwlock);
    
    size_t index = room_id % g_message_store.hash_size;
    MessageNode *node = g_message_store.hash_table[index];
    MessageNode *prev = NULL;
    
    while (node) {
        if (node->room_id == room_id) {
            // 找到目标节点，从链表中移除
            if (prev) {
                prev->next = node->next;
            } else {
                g_message_store.hash_table[index] = node->next;
            }
            
            // 释放内存
            if (node->messages) {
                free(node->messages);
            }
            free(node);
            g_message_store.count--;
            
            LOG_DEBUG("清理房间消息: room_id=%lu", room_id);
            break;
        }
        prev = node;
        node = node->next;
    }
    
    pthread_rwlock_unlock(&g_message_store.rwlock);
}

// 释放消息列表内存
void room_message_store_free_list(RoomMessageList *list) {
    if (list) {
        if (list->messages) {
            free(list->messages);
        }
        free(list);
    }
}







