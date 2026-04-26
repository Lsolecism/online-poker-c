//
// Created by yiyu on 2025/12/15.
//

#include "room_store.h"

#include <dirent.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>

#include "../utils/log.h"
#include "../utils/config.h"

#define ROOM_ID_COUNTER_FILE CONFIG_PATH_ROOM_ID_COUNTER
#define ROOM_HASH_SIZE CONFIG_ROOM_HASH_SIZE

// 房间节点（哈希表节点，开链法处理冲突）
typedef struct RoomNode {
    Room room;
    struct RoomNode *next;  // 冲突链
} RoomNode;

// 房间存储全局状态
static struct {
    RoomNode **hash_table;  // 哈希表数组
    size_t hash_size;       // 哈希表大小
    size_t count;           // 当前房间数量
    pthread_rwlock_t rwlock; // 读写锁（读多写少）
    bool initialized;       // 是否已初始化
    
    // UID生成器
    _Atomic uint64_t next_room_id;
    uint64_t last_saved_id;
    pthread_mutex_t save_mutex;
    time_t last_save_time;
} g_room_store = {
    .hash_table = NULL,
    .hash_size = ROOM_HASH_SIZE,
    .count = 0,
    .rwlock = PTHREAD_RWLOCK_INITIALIZER,
    .initialized = false,
    .next_room_id = ATOMIC_VAR_INIT(1),
    .last_saved_id = 0,
    .save_mutex = PTHREAD_MUTEX_INITIALIZER,
    .last_save_time = 0
};

// ==================== 辅助函数 ====================

// 生成房间文件路径
static void get_room_file_path(uint64_t room_id, char *path, size_t path_size) {
    config_get_room_file_path(path, path_size, room_id);
}

// 确保目录存在
static int ensure_room_dir(void) {
    struct stat st;
    if (stat(CONFIG_PATH_ROOMS_DIR, &st) != 0) {
        if (mkdir(CONFIG_PATH_ROOMS_DIR, CONFIG_DIR_MODE) != 0) {
            LOG_ERROR("创建房间目录失败");
            return -1;
        }
    }
    return 0;
}

// 在哈希表中查找房间节点
static RoomNode* find_room_node(uint64_t room_id) {
    size_t index = room_id % g_room_store.hash_size;
    RoomNode *node = g_room_store.hash_table[index];
    
    while (node) {
        if (node->room.room_id == room_id) {
            return node;
        }
        node = node->next;
    }
    return NULL;
}

// ==================== 初始化/清理 ====================

// 初始化房间存储系统
int room_store_init(void) {
    if (g_room_store.initialized) {
        return 0;  // 已经初始化
    }
    
    // 分配哈希表
    g_room_store.hash_table = calloc(g_room_store.hash_size, sizeof(RoomNode*));
    if (!g_room_store.hash_table) {
        LOG_ERROR("分配房间哈希表失败");
        return -1;
    }
    
    g_room_store.initialized = true;
    g_room_store.count = 0;
    
    LOG_INFO("房间存储系统初始化成功 (哈希表大小: %zu)", g_room_store.hash_size);
    
    return 0;
}

// 清理房间存储系统
void room_store_cleanup(void) {
    if (!g_room_store.initialized) {
        return;
    }
    
    pthread_rwlock_wrlock(&g_room_store.rwlock);
    
    // 释放所有房间节点
    for (size_t i = 0; i < g_room_store.hash_size; i++) {
        RoomNode *node = g_room_store.hash_table[i];
        while (node) {
            RoomNode *next = node->next;
            free(node);
            node = next;
        }
    }
    
    free(g_room_store.hash_table);
    g_room_store.hash_table = NULL;
    g_room_store.initialized = false;
    g_room_store.count = 0;
    
    pthread_rwlock_unlock(&g_room_store.rwlock);
    
    LOG_INFO("房间存储系统清理完成");
}

// ==================== 核心操作（全内存） ====================

// 创建房间（在内存中创建）
int room_store_create(const Room *room) {
    if (!room || room->room_id == 0) {
        LOG_ERROR("room_store_create: 无效的房间数据");
        return -1;
    }
    
    if (!g_room_store.initialized) {
        if (room_store_init() != 0) {
            return -1;
        }
    }
    
    pthread_rwlock_wrlock(&g_room_store.rwlock);
    
    // 检查房间是否已存在
    if (find_room_node(room->room_id) != NULL) {
        pthread_rwlock_unlock(&g_room_store.rwlock);
        LOG_ERROR("房间已存在: room_id=%lu", room->room_id);
        return -1;
    }
    
    // 创建新节点
    RoomNode *node = malloc(sizeof(RoomNode));
    if (!node) {
        pthread_rwlock_unlock(&g_room_store.rwlock);
        LOG_ERROR("分配房间节点失败: room_id=%lu", room->room_id);
        return -1;
    }
    
    node->room = *room;
    node->room.updated_at = time(NULL);
    
    // 初始化所有玩家的准备状态为false
    for (int i = 0; i < MAX_ROOM_PLAYERS; i++) {
        node->room.player_ready[i] = false;
    }
    
    // 插入哈希表（开链法）
    size_t index = room->room_id % g_room_store.hash_size;
    node->next = g_room_store.hash_table[index];
    g_room_store.hash_table[index] = node;
    
    g_room_store.count++;
    
    pthread_rwlock_unlock(&g_room_store.rwlock);
    
    LOG_DEBUG("房间创建成功: room_id=%lu, count=%zu", room->room_id, g_room_store.count);
    return 0;
}

// 读取房间（直接从内存读取）
int room_store_get(uint64_t room_id, Room *room) {
    if (!room || room_id == 0) {
        return -1;
    }
    
    if (!g_room_store.initialized) {
        return -1;
    }
    
    pthread_rwlock_rdlock(&g_room_store.rwlock);
    
    RoomNode *node = find_room_node(room_id);
    if (node) {
        *room = node->room;
        pthread_rwlock_unlock(&g_room_store.rwlock);
        return 0;
    }
    
    pthread_rwlock_unlock(&g_room_store.rwlock);
    return -1;  // 房间不存在
}

// 更新房间信息（直接更新内存）
int room_store_update(uint64_t room_id, const Room *room) {
    if (!room || room_id == 0 || room->room_id != room_id) {
        LOG_ERROR("room_store_update: 无效的参数");
        return -1;
    }
    
    if (!g_room_store.initialized) {
        return -1;
    }
    
    pthread_rwlock_wrlock(&g_room_store.rwlock);
    
    RoomNode *node = find_room_node(room_id);
    if (!node) {
        pthread_rwlock_unlock(&g_room_store.rwlock);
        LOG_ERROR("房间不存在: room_id=%lu", room_id);
        return -1;
    }
    
    // 更新房间数据
    node->room = *room;
    node->room.updated_at = time(NULL);
    
    pthread_rwlock_unlock(&g_room_store.rwlock);
    
    LOG_DEBUG("房间更新成功: room_id=%lu", room_id);
    return 0;
}

// 删除房间（从内存中删除）
int room_store_delete(uint64_t room_id) {
    if (room_id == 0) {
        return -1;
    }
    
    if (!g_room_store.initialized) {
        return -1;
    }
    
    pthread_rwlock_wrlock(&g_room_store.rwlock);
    
    size_t index = room_id % g_room_store.hash_size;
    RoomNode *prev = NULL;
    RoomNode *node = g_room_store.hash_table[index];
    
    // 查找并删除节点
    while (node) {
        if (node->room.room_id == room_id) {
            if (prev) {
                prev->next = node->next;
            } else {
                g_room_store.hash_table[index] = node->next;
            }
            
            free(node);
            g_room_store.count--;
            
            pthread_rwlock_unlock(&g_room_store.rwlock);
            LOG_DEBUG("房间删除成功: room_id=%lu, count=%zu", room_id, g_room_store.count);
            return 0;
        }
        prev = node;
        node = node->next;
    }
    
    pthread_rwlock_unlock(&g_room_store.rwlock);
    LOG_ERROR("房间不存在，无法删除: room_id=%lu", room_id);
    return -1;
}

// 检查房间是否存在（内存中）
bool room_store_exists(uint64_t room_id) {
    if (room_id == 0 || !g_room_store.initialized) {
        return false;
    }
    
    pthread_rwlock_rdlock(&g_room_store.rwlock);
    RoomNode *node = find_room_node(room_id);
    bool exists = (node != NULL);
    pthread_rwlock_unlock(&g_room_store.rwlock);
    
    return exists;
}

// 获取所有公开房间列表（用于大厅）
int room_store_list_public(RoomList **list) {
    if (!list) {
        return -1;
    }
    
    if (!g_room_store.initialized) {
        LOG_ERROR("room_store_list_public: 房间存储系统未初始化");
        return -1;
    }
    
    pthread_rwlock_rdlock(&g_room_store.rwlock);
    
    // 先统计公开房间数量
    int public_count = 0;
    for (size_t i = 0; i < g_room_store.hash_size; i++) {
        RoomNode *node = g_room_store.hash_table[i];
        while (node) {
            if (!node->room.is_private) {
                public_count++;
            }
            node = node->next;
        }
    }
    
    // 分配结果结构体
    RoomList *result = malloc(sizeof(RoomList));
    if (!result) {
        pthread_rwlock_unlock(&g_room_store.rwlock);
        LOG_ERROR("分配房间列表结构体内存失败");
        return -1;
    }
    
    if (public_count == 0) {
        result->room_count = 0;
        result->rooms = NULL;
        pthread_rwlock_unlock(&g_room_store.rwlock);
        *list = result;
        LOG_DEBUG("获取公开房间列表成功: count=0");
        return 0;
    }
    
    // 分配房间数组内存
    result->rooms = malloc(sizeof(Room) * public_count);
    if (!result->rooms) {
        free(result);
        pthread_rwlock_unlock(&g_room_store.rwlock);
        LOG_ERROR("分配房间数组内存失败");
        return -1;
    }
    
    result->room_count = (uint32_t)public_count;
    
    // 复制公开房间
    int idx = 0;
    for (size_t i = 0; i < g_room_store.hash_size; i++) {
        RoomNode *node = g_room_store.hash_table[i];
        while (node) {
            if (!node->room.is_private) {
                result->rooms[idx++] = node->room;
            }
            node = node->next;
        }
    }
    
    pthread_rwlock_unlock(&g_room_store.rwlock);
    
    *list = result;
    
    LOG_DEBUG("获取公开房间列表成功: count=%d", public_count);
    return 0;
}

// 释放房间列表
void room_store_free_room_list(RoomList *list) {
    if (!list) {
        return;
    }
    
    if (list->rooms) {
        free(list->rooms);
    }
    
    free(list);
}

// 设置玩家准备状态
int room_store_set_player_ready(uint64_t room_id, uint64_t player_uid, bool ready) {
    if (room_id == 0 || player_uid == 0) {
        return -1;
    }
    
    if (!g_room_store.initialized) {
        return -1;
    }
    
    pthread_rwlock_wrlock(&g_room_store.rwlock);
    
    RoomNode *node = find_room_node(room_id);
    if (!node) {
        pthread_rwlock_unlock(&g_room_store.rwlock);
        LOG_ERROR("房间不存在: room_id=%lu", room_id);
        return -1;
    }
    
    // 查找玩家在数组中的位置
    int player_index = -1;
    for (int i = 0; i < node->room.player_count; i++) {
        if (node->room.player_ids[i] == player_uid) {
            player_index = i;
            break;
        }
    }
    
    if (player_index == -1) {
        // 记录详细的调试信息
        LOG_ERROR("玩家不在房间中: room_id=%lu, player_uid=%lu", room_id, player_uid);
        LOG_ERROR("房间中的玩家列表: player_count=%d", node->room.player_count);
        for (int i = 0; i < node->room.player_count; i++) {
            LOG_ERROR("  player_ids[%d]=%lu", i, node->room.player_ids[i]);
        }
        pthread_rwlock_unlock(&g_room_store.rwlock);
        return -1;
    }
    
    // 设置准备状态
    node->room.player_ready[player_index] = ready;
    node->room.updated_at = time(NULL);
    
    pthread_rwlock_unlock(&g_room_store.rwlock);
    
    LOG_DEBUG("设置玩家准备状态: room_id=%lu, player_uid=%lu, ready=%s", 
              room_id, player_uid, ready ? "true" : "false");
    return 0;
}

// 检查所有玩家是否都准备好了
bool room_store_all_players_ready(uint64_t room_id) {
    if (room_id == 0 || !g_room_store.initialized) {
        return false;
    }
    
    pthread_rwlock_rdlock(&g_room_store.rwlock);
    
    RoomNode *node = find_room_node(room_id);
    if (!node || node->room.player_count == 0) {
        pthread_rwlock_unlock(&g_room_store.rwlock);
        return false;
    }
    
    // 检查所有玩家是否都准备好了
    bool all_ready = true;
    for (int i = 0; i < node->room.player_count; i++) {
        if (!node->room.player_ready[i]) {
            all_ready = false;
            break;
        }
    }
    
    pthread_rwlock_unlock(&g_room_store.rwlock);
    
    return all_ready;
}

// 清除所有玩家的准备状态（游戏开始后调用）
int room_store_clear_all_ready(uint64_t room_id) {
    if (room_id == 0) {
        return -1;
    }
    
    if (!g_room_store.initialized) {
        return -1;
    }
    
    pthread_rwlock_wrlock(&g_room_store.rwlock);
    
    RoomNode *node = find_room_node(room_id);
    if (!node) {
        pthread_rwlock_unlock(&g_room_store.rwlock);
        LOG_ERROR("房间不存在: room_id=%lu", room_id);
        return -1;
    }
    
    // 清除所有玩家的准备状态
    for (int i = 0; i < MAX_ROOM_PLAYERS; i++) {
        node->room.player_ready[i] = false;
    }
    node->room.updated_at = time(NULL);
    
    pthread_rwlock_unlock(&g_room_store.rwlock);
    
    LOG_DEBUG("清除所有玩家准备状态: room_id=%lu", room_id);
    return 0;
}

// ==================== UID生成器 ====================

// 扫描房间文件目录找最大ID
static uint64_t find_max_room_id_from_files(void) {
    DIR *dp = opendir(CONFIG_PATH_ROOMS_DIR);
    if (!dp) {
        return 0;
    }
    
    uint64_t max_id = 0;
    struct dirent *entry;
    
    while ((entry = readdir(dp)) != NULL) {
        if (strstr(entry->d_name, ".dat") != NULL) {
            uint64_t id = strtoull(entry->d_name, NULL, 10);
            if (id > max_id) {
                max_id = id;
            }
        }
    }
    
    closedir(dp);
    return max_id;
}

// 保存房间ID计数器到文件
static void save_room_id_counter(void) {
    uint64_t current_id = g_room_store.next_room_id;
    
    if (current_id == g_room_store.last_saved_id) {
        return;
    }
    
    FILE *fp = fopen(ROOM_ID_COUNTER_FILE, "w");
    if (!fp) {
        LOG_ERROR("打开房间ID计数器文件失败");
        return;
    }
    
    fprintf(fp, "%lu\n", current_id);
    fflush(fp);
    fsync(fileno(fp));
    fclose(fp);
    
    g_room_store.last_saved_id = current_id;
    g_room_store.last_save_time = time(NULL);
}

// 初始化房间ID生成器（从文件恢复）
int room_store_uid_init(void) {
    ensure_room_dir();
    
    FILE *fp = fopen(ROOM_ID_COUNTER_FILE, "r");
    if (fp) {
        char buffer[32];
        if (fgets(buffer, sizeof(buffer), fp)) {
            uint64_t saved_id = strtoull(buffer, NULL, 10);
            if (saved_id > 0) {
                g_room_store.next_room_id = saved_id;
                g_room_store.last_saved_id = saved_id;
                LOG_INFO("从文件恢复房间ID计数器: %lu", saved_id);
            }
        }
        fclose(fp);
    } else {
        // 文件不存在，尝试从现有房间文件找最大ID
        uint64_t max_id = find_max_room_id_from_files();
        if (max_id > 0) {
            g_room_store.next_room_id = max_id + 1;
            LOG_INFO("从房间文件扫描最大ID: %lu，下一ID: %lu", max_id, max_id + 1);
        }
    }
    
    return 0;
}

// 获取下一个房间ID（原子操作，线程安全）
uint64_t room_store_get_next_uid(void) {
    uint64_t id = atomic_fetch_add(&g_room_store.next_room_id, 1) + 1;
    
    // 定期保存
    time_t now = time(NULL);
    if (id % CONFIG_ROOM_SAVE_INTERVAL_COUNT == 0 || 
        (now - g_room_store.last_save_time) > CONFIG_ROOM_SAVE_INTERVAL_TIME) {
        pthread_mutex_lock(&g_room_store.save_mutex);
        save_room_id_counter();
        pthread_mutex_unlock(&g_room_store.save_mutex);
    }
    
    return id;
}

// 强制保存（程序退出时调用）
void room_store_uid_save(void) {
    pthread_mutex_lock(&g_room_store.save_mutex);
    save_room_id_counter();
    pthread_mutex_unlock(&g_room_store.save_mutex);
}

// ==================== 文件持久化（可选） ====================

// 写入房间到文件（用于持久化快照）
int room_store_write_to_file(uint64_t room_id, const Room *room) {
    if (!room || room_id == 0) {
        return -1;
    }
    
    if (ensure_room_dir() != 0) {
        return -1;
    }
    
    char file_path[256];
    get_room_file_path(room_id, file_path, sizeof(file_path));
    
    FILE *fp = fopen(file_path, "wb");
    if (!fp) {
        LOG_ERROR("打开房间文件失败: %s, room_id=%lu", file_path, room_id);
        return -1;
    }
    
    if (fwrite(room, sizeof(Room), 1, fp) != 1) {
        LOG_ERROR("写入房间文件失败: room_id=%lu", room_id);
        fclose(fp);
        return -1;
    }
    
    fclose(fp);
    LOG_DEBUG("房间文件写入成功: room_id=%lu", room_id);
    return 0;
}

// 从文件读取房间（用于启动时恢复）
int room_store_read_from_file(uint64_t room_id, Room *room) {
    if (!room || room_id == 0) {
        return -1;
    }
    
    char file_path[256];
    get_room_file_path(room_id, file_path, sizeof(file_path));
    
    FILE *fp = fopen(file_path, "rb");
    if (!fp) {
        return -1;  // 文件不存在
    }
    
    if (fread(room, sizeof(Room), 1, fp) != 1) {
        fclose(fp);
        return -1;
    }
    
    fclose(fp);
    return 0;
}
