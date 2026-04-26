//
// Created by yiyu on 2025/12/16.
//
// 通用 LRU 缓存（哈希表 + 双向链表）实现

#include "lru_cache.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdint.h>

#include "log.h"


// LRU 缓存结构
struct LRUCache {
    LRUNode **hash_table;       // 哈希表数组
    LRUNode *lru_head;          // LRU 链表头（最近使用）
    LRUNode *lru_tail;          // LRU 链表尾（最久未用）
    
    size_t hash_size;           // 哈希表大小
    size_t max_count;           // 最大缓存数量
    size_t count;               // 当前缓存数量
    uint64_t timeout_sec;       // 超时时间（秒）
    
    LRUKeyCompare key_compare;  // 键比较函数
    LRUKeyHash key_hash;        // 键哈希函数
    LRUDataFree data_free;      // 数据释放函数
    
    pthread_rwlock_t rwlock;    // 读写锁
    time_t last_cleanup_time;   // 上次清理时间
};

// ==================== LRU 链表操作 ====================

static void lru_move_to_head(LRUCache *cache, LRUNode *node) {
    if (node == cache->lru_head) {
        return;  // 已经在头部
    }
    
    // 从当前位置移除
    if (node->lru_prev) {
        node->lru_prev->lru_next = node->lru_next;
    }
    if (node->lru_next) {
        node->lru_next->lru_prev = node->lru_prev;
    }
    if (node == cache->lru_tail) {
        cache->lru_tail = node->lru_prev;
    }
    
    // 移动到头部
    node->lru_prev = NULL;
    node->lru_next = cache->lru_head;
    if (cache->lru_head) {
        cache->lru_head->lru_prev = node;
    }
    cache->lru_head = node;
    
    if (!cache->lru_tail) {
        cache->lru_tail = node;  // 第一个节点
    }
}

static void lru_remove_node(LRUCache *cache, LRUNode *node) {
    if (node->lru_prev) {
        node->lru_prev->lru_next = node->lru_next;
    } else {
        cache->lru_head = node->lru_next;  // 是头节点
    }
    
    if (node->lru_next) {
        node->lru_next->lru_prev = node->lru_prev;
    } else {
        cache->lru_tail = node->lru_prev;  // 是尾节点
    }
    
    node->lru_prev = NULL;
    node->lru_next = NULL;
}

static void lru_add_to_head(LRUCache *cache, LRUNode *node) {
    node->lru_prev = NULL;
    node->lru_next = cache->lru_head;
    
    if (cache->lru_head) {
        cache->lru_head->lru_prev = node;
    }
    cache->lru_head = node;
    
    if (!cache->lru_tail) {
        cache->lru_tail = node;
    }
}

// ==================== 哈希表操作 ====================

static LRUNode* hash_find(LRUCache *cache, const void *key) {
    uint64_t hash_value = cache->key_hash(key);
    size_t index = hash_value % cache->hash_size;
    LRUNode *node = cache->hash_table[index];
    
    // 遍历冲突链表
    while (node) {
        if (cache->key_compare(node->key, key) == 0) {
            return node;
        }
        node = node->hash_next;
    }
    
    return NULL;
}

static void hash_remove(LRUCache *cache, LRUNode *node) {
    uint64_t hash_value = cache->key_hash(node->key);
    size_t index = hash_value % cache->hash_size;
    LRUNode *prev = NULL;
    LRUNode *curr = cache->hash_table[index];
    
    // 查找节点并移除
    while (curr) {
        if (curr == node) {
            if (prev) {
                prev->hash_next = curr->hash_next;
            } else {
                cache->hash_table[index] = curr->hash_next;
            }
            curr->hash_next = NULL;
            return;
        }
        prev = curr;
        curr = curr->hash_next;
    }
}

static void hash_add(LRUCache *cache, LRUNode *node) {
    uint64_t hash_value = cache->key_hash(node->key);
    size_t index = hash_value % cache->hash_size;
    node->hash_next = cache->hash_table[index];
    cache->hash_table[index] = node;
}

// ==================== 缓存淘汰和清理 ====================

static LRUNode* evict_lru_node(LRUCache *cache) {
    if (!cache->lru_tail) {
        return NULL;
    }
    
    LRUNode *node = cache->lru_tail;
    
    // 从 LRU 链表移除
    lru_remove_node(cache, node);
    
    // 从哈希表移除
    hash_remove(cache, node);
    
    cache->count--;
    
    return node;
}

static void cleanup_expired_nodes(LRUCache *cache) {
    if (cache->timeout_sec == 0) {
        return;  // 未启用超时
    }
    
    time_t now = time(NULL);
    uint64_t expire_time = (uint64_t)(now - cache->timeout_sec);
    
    // 从尾部开始检查（最久未用的）
    LRUNode *node = cache->lru_tail;
    while (node) {
        LRUNode *prev = node->lru_prev;
        
        if (node->last_access < expire_time) {
            // 过期，移除
            lru_remove_node(cache, node);
            hash_remove(cache, node);
            
            // 释放数据
            if (cache->data_free && node->data) {
                cache->data_free(node->data);
            }
            
            LRUNode *to_free = node;
            node = prev;
            free(to_free);
            cache->count--;
        } else {
            // 由于链表是有序的，遇到未过期的就可以停止
            break;
        }
    }
}

// ==================== 公共接口 ====================

LRUCache* lru_cache_create(const LRUCacheConfig *config) {
    if (!config || !config->key_compare || !config->key_hash) {
        LOG_ERROR("LRU缓存配置无效：key_compare 和 key_hash 必须提供");
        return NULL;
    }
    
    LRUCache *cache = malloc(sizeof(LRUCache));
    if (!cache) {
        LOG_ERROR("分配LRU缓存结构失败");
        return NULL;
    }
    
    // 初始化读写锁
    if (pthread_rwlock_init(&cache->rwlock, NULL) != 0) {
        free(cache);
        LOG_ERROR("初始化读写锁失败");
        return NULL;
    }
    
    // 分配哈希表
    cache->hash_table = calloc(config->hash_size, sizeof(LRUNode*));
    if (!cache->hash_table) {
        pthread_rwlock_destroy(&cache->rwlock);
        free(cache);
        LOG_ERROR("分配哈希表失败");
        return NULL;
    }
    
    cache->hash_size = config->hash_size;
    cache->max_count = config->max_count;
    cache->count = 0;
    cache->timeout_sec = config->timeout_sec;
    cache->key_compare = config->key_compare;
    cache->key_hash = config->key_hash;
    cache->data_free = config->data_free;
    cache->lru_head = NULL;
    cache->lru_tail = NULL;
    cache->last_cleanup_time = time(NULL);
    
    LOG_DEBUG("LRU缓存创建成功 (哈希表大小: %zu, 最大容量: %zu, 超时: %lu秒)", 
              cache->hash_size, cache->max_count, cache->timeout_sec);
    
    return cache;
}

void lru_cache_destroy(LRUCache *cache) {
    if (!cache) {
        return;
    }
    
    // 清空所有节点
    lru_cache_clear(cache);
    
    // 释放哈希表
    free(cache->hash_table);
    
    // 销毁读写锁
    pthread_rwlock_destroy(&cache->rwlock);
    
    // 释放缓存结构
    free(cache);
}

int lru_cache_get(LRUCache *cache, const void *key, void **data) {
    if (!cache || !key || !data) {
        return -1;
    }
    
    pthread_rwlock_rdlock(&cache->rwlock);
    
    LRUNode *node = hash_find(cache, key);
    if (node) {
        // 更新访问时间
        node->last_access = (uint64_t)time(NULL);
        // 移动到 LRU 头部
        lru_move_to_head(cache, node);
        *data = node->data;
        pthread_rwlock_unlock(&cache->rwlock);
        return 0;
    }
    
    pthread_rwlock_unlock(&cache->rwlock);
    return -1;
}

int lru_cache_put(LRUCache *cache, const void *key, void *data) {
    if (!cache || !key) {
        return -1;
    }
    
    pthread_rwlock_wrlock(&cache->rwlock);
    
    LRUNode *node = hash_find(cache, key);
    if (node) {
        // 已存在，更新数据并移动到头部
        if (cache->data_free && node->data != data) {
            cache->data_free(node->data);
        }
        node->data = data;
        node->last_access = (uint64_t)time(NULL);
        lru_move_to_head(cache, node);
    } else {
        // 不存在，添加到缓存
        // 先清理过期节点
        cleanup_expired_nodes(cache);
        
        // 如果缓存已满，淘汰 LRU 节点
        if (cache->count >= cache->max_count) {
            LRUNode *evicted = evict_lru_node(cache);
            if (evicted) {
                if (cache->data_free && evicted->data) {
                    cache->data_free(evicted->data);
                }
                free(evicted);
            }
        }
        
        // 创建新节点
        node = malloc(sizeof(LRUNode));
        if (!node) {
            pthread_rwlock_unlock(&cache->rwlock);
            LOG_WARN("分配缓存节点失败");
            return -1;
        }
        
        node->key = (void*)key;  // 注意：这里假设 key 指针是长期有效的
        node->data = data;
        node->last_access = (uint64_t)time(NULL);
        node->lru_prev = NULL;
        node->lru_next = NULL;
        node->hash_next = NULL;
        
        // 添加到哈希表
        hash_add(cache, node);
        
        // 添加到 LRU 链表头部
        lru_add_to_head(cache, node);
        
        cache->count++;
    }
    
    pthread_rwlock_unlock(&cache->rwlock);
    return 0;
}

int lru_cache_remove(LRUCache *cache, const void *key) {
    if (!cache || !key) {
        return -1;
    }
    
    pthread_rwlock_wrlock(&cache->rwlock);
    
    LRUNode *node = hash_find(cache, key);
    if (node) {
        // 从 LRU 链表移除
        lru_remove_node(cache, node);
        // 从哈希表移除
        hash_remove(cache, node);
        
        // 释放数据
        if (cache->data_free && node->data) {
            cache->data_free(node->data);
        }
        
        // 释放节点
        free(node);
        cache->count--;
        pthread_rwlock_unlock(&cache->rwlock);
        return 0;
    }
    
    pthread_rwlock_unlock(&cache->rwlock);
    return -1;
}

void lru_cache_cleanup_expired(LRUCache *cache) {
    if (!cache) {
        return;
    }
    
    pthread_rwlock_wrlock(&cache->rwlock);
    cleanup_expired_nodes(cache);
    cache->last_cleanup_time = time(NULL);
    pthread_rwlock_unlock(&cache->rwlock);
}

size_t lru_cache_size(LRUCache *cache) {
    if (!cache) {
        return 0;
    }
    
    pthread_rwlock_rdlock(&cache->rwlock);
    size_t count = cache->count;
    pthread_rwlock_unlock(&cache->rwlock);
    
    return count;
}

void lru_cache_clear(LRUCache *cache) {
    if (!cache) {
        return;
    }
    
    pthread_rwlock_wrlock(&cache->rwlock);
    
    // 遍历所有节点并释放
    LRUNode *node = cache->lru_head;
    while (node) {
        LRUNode *next = node->lru_next;
        
        // 释放数据
        if (cache->data_free && node->data) {
            cache->data_free(node->data);
        }
        
        free(node);
        node = next;
    }
    
    // 清空哈希表
    memset(cache->hash_table, 0, cache->hash_size * sizeof(LRUNode*));
    
    cache->lru_head = NULL;
    cache->lru_tail = NULL;
    cache->count = 0;
    
    pthread_rwlock_unlock(&cache->rwlock);
}