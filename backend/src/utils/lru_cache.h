//
// Created by yiyu on 2025/12/16.
//
// 通用 LRU 缓存（哈希表 + 双向链表）
#ifndef PUKER_LRU_CACHE_H
#define PUKER_LRU_CACHE_H

#include <stddef.h>
#include <stdint.h>

// LRU 缓存节点
typedef struct LRUNode {
    void *key;                  // 键指针
    void *data;                 // 数据指针
    uint64_t last_access;       // 最后访问时间

    // LRU 双向链表指针
    struct LRUNode *lru_prev;
    struct LRUNode *lru_next;

    // 哈希表冲突链表指针（开链法处理冲突）
    struct LRUNode *hash_next;
} LRUNode;

// LRU 缓存句柄（不透明类型）
typedef struct LRUCache LRUCache;

// 键的比较函数类型
// 返回 0 表示相等，非 0 表示不等
typedef int (*LRUKeyCompare)(const void *key1, const void *key2);

// 键的哈希函数类型
typedef uint64_t (*LRUKeyHash)(const void *key);

// 数据释放函数类型（可选，如果数据需要特殊释放逻辑）
typedef void (*LRUDataFree)(void *data);

// LRU 缓存配置
typedef struct {
    size_t hash_size;          // 哈希表大小（建议使用2的幂，如1024, 2048）
    size_t max_count;          // 最大缓存数量（固定容量）
    uint64_t timeout_sec;      // 超时时间（秒），0 表示不启用超时
    LRUKeyCompare key_compare; // 键比较函数（必须）
    LRUKeyHash key_hash;       // 键哈希函数（必须）
    LRUDataFree data_free;     // 数据释放函数（可选，NULL 表示不释放）
} LRUCacheConfig;

// 创建 LRU 缓存
// config: 配置参数（会被复制，可以传递栈上的变量）
// 返回缓存句柄，失败返回 NULL
LRUCache* lru_cache_create(const LRUCacheConfig *config);

// 销毁 LRU 缓存（释放所有资源）
void lru_cache_destroy(LRUCache *cache);

// 查找数据（O(1) 平均时间）
// key: 键指针
// data: 输出参数，存储找到的数据指针
// 返回 0 表示找到，-1 表示未找到
int lru_cache_get(LRUCache *cache, const void *key, void **data);

// 插入或更新数据（O(1) 平均时间）
// key: 键指针
// data: 数据指针（会被缓存，但不被复制）
// 返回 0 表示成功，-1 表示失败
int lru_cache_put(LRUCache *cache, const void *key, void *data);

// 删除数据（O(1) 平均时间）
// key: 键指针
// 返回 0 表示成功删除，-1 表示未找到
int lru_cache_remove(LRUCache *cache, const void *key);

// 清理过期数据
void lru_cache_cleanup_expired(LRUCache *cache);

// 获取当前缓存数量
size_t lru_cache_size(LRUCache *cache);

// 清空所有缓存
void lru_cache_clear(LRUCache *cache);

#endif //PUKER_LRU_CACHE_H



