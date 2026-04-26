//
// Created by yiyu on 2025/12/15.
//

#include "user_store.h"

#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>

#include "../utils/log.h"
#include "../utils/lru_cache.h"
#include "../utils/config.h"
#define UID_COUNTER_FILE CONFIG_PATH_UID_COUNTER
#define EMAIL_INDEX_FILE CONFIG_PATH_EMAIL_INDEX

// 使用配置中的常量
#define USER_CACHE_HASH_SIZE CONFIG_USER_CACHE_HASH_SIZE
#define USER_CACHE_MAX_SIZE CONFIG_USER_CACHE_MAX_SIZE
#define USER_CACHE_TIMEOUT_SEC CONFIG_USER_CACHE_TIMEOUT_SEC

// 用户缓存（使用通用 LRU 缓存）
static LRUCache *g_user_cache = NULL;

// Email索引缓存（使用通用 LRU 缓存）
static LRUCache *g_email_index_cache = NULL;
static pthread_mutex_t g_email_index_mutex = PTHREAD_MUTEX_INITIALIZER;

// 用户数据包装（用于缓存存储）
typedef struct {
    User user;
} UserCacheData;

// ==================== LRU 缓存辅助函数 ====================

// uint64_t 键比较函数（直接使用指针值存储 uint64_t）
static int uid_key_compare(const void *key1, const void *key2) {
    uint64_t uid1 = (uintptr_t)key1;  // 直接从指针值读取
    uint64_t uid2 = (uintptr_t)key2;
    if (uid1 < uid2) return -1;
    if (uid1 > uid2) return 1;
    return 0;
}

// uint64_t 键哈希函数（直接使用指针值）
static uint64_t uid_key_hash(const void *key) {
    return (uintptr_t)key;  // 直接将指针值作为哈希值
}

// User 数据释放函数
static void user_data_free(void *data) {
    if (data) {
        free(data);
    }
}

static struct {
    _Atomic uint64_t next_uid;      // 原子计数器（下一个可用的UID）
    uint64_t last_saved_uid;        // 最后保存的值
    pthread_mutex_t save_mutex;     // 保存锁
    time_t last_save_time;          // 最后保存时间
} g_uid_generator = {
    .next_uid = ATOMIC_VAR_INIT(1),  // 初始值为1，第一次调用返回1
    .last_saved_uid = 0,
    .save_mutex = PTHREAD_MUTEX_INITIALIZER,
    .last_save_time = 0
};

// 生成用户数据文件路径
static void get_user_file_path(uint64_t uid, char *path, size_t path_size) {
    config_get_user_file_path(path, path_size, uid);
}

// 确保目录存在
static int ensure_user_dir(void) {
    struct stat st;
    if (stat(CONFIG_PATH_USERS_DIR, &st) != 0) {
        // 尝试创建目录（包括父目录）
        if (mkdir(CONFIG_PATH_USERS_DIR, CONFIG_DIR_MODE) != 0) {
            // 如果失败，可能是父目录不存在，尝试创建父目录
            if (stat(CONFIG_PATH_DATA_BASE, &st) != 0) {
                if (mkdir(CONFIG_PATH_DATA_BASE, CONFIG_DIR_MODE) != 0) {
                    LOG_ERROR("创建data目录失败: %s", strerror(errno));
                    return -1;
                }
            }
            // 再次尝试创建users目录
            if (mkdir("../data/users", 0755) != 0) {
                LOG_ERROR("创建用户目录失败: %s", strerror(errno));
                return -1;
            }
        }
        LOG_DEBUG("创建用户目录成功: ../data/users");
    }
    return 0;
}

// 确保缓存已初始化（懒加载初始化）
static int ensure_cache_initialized(void) {
    if (!g_user_cache) {
        return user_store_cache_init();
    }
    return 0;
}

//写用户
int user_store_write(const User *user) {
    if (!user) {
        LOG_ERROR("user_store_write:无效的用户数据");
        return -1;
    }

    // 确保目录存在
    if (ensure_user_dir() != 0) {
        return -1;
    }
    
    char file_path[256];
    get_user_file_path(user->uid, file_path, sizeof(file_path));
    
    FILE *fp = fopen(file_path, "wb");
    if (!fp) {
        LOG_ERROR("打开用户文件失败： %s, uid=%lu, 错误: %s", file_path, user->uid, strerror(errno));
        return -1;
    }
    if (fwrite(user, sizeof(User), 1, fp) != 1) {
        LOG_ERROR("写入用户文件失败: uid=%lu", user->uid);
        fclose(fp);
        return -1;
    }
    // 确保数据写入磁盘
    fflush(fp);
    fsync(fileno(fp));
    fclose(fp);

    // 更新缓存（使用指针值直接存储 uint64_t）
    if (ensure_cache_initialized() == 0 && g_user_cache) {
        void *key = (void*)(uintptr_t)user->uid;  // 将 uint64_t 值转换为指针
        void *existing_data = NULL;
        
        // 检查是否已存在
        if (lru_cache_get(g_user_cache, key, &existing_data) == 0) {
            // 已存在，更新数据（lru_cache_get 已经更新了 LRU）
            UserCacheData *cache_data = (UserCacheData*)existing_data;
            cache_data->user = *user;
        } else {
            // 不存在，创建新数据
            UserCacheData *cache_data = malloc(sizeof(UserCacheData));
            if (cache_data) {
                cache_data->user = *user;
                lru_cache_put(g_user_cache, key, cache_data);
            } else {
                LOG_WARN("分配缓存数据失败，但文件已写入: uid=%lu", user->uid);
            }
        }
    }

    LOG_DEBUG("用户数据已写入文件: uid=%lu", user->uid);
    return 0;
}

// 从文件读取用户数据
int user_store_get(const uint64_t uid, User *user) {
    if (!user || uid == 0) {
        return -1;
    }

    // 确保缓存已初始化
    if (ensure_cache_initialized() != 0) {
        // 初始化失败，直接从文件读取
    } else {
        // 1. 先从缓存读取（O(1) 平均时间）
        if (ensure_cache_initialized() == 0 && g_user_cache) {
            const void *key = (void*)(uintptr_t)uid;  // 将 uint64_t 值转换为指针
            void *data = NULL;
            if (lru_cache_get(g_user_cache, key, &data) == 0) {
                const UserCacheData *cache_data = (UserCacheData*)data;
                *user = cache_data->user;
                return 0;
            }
        }

        // 2. 缓存未命中，从文件读取
        char file_path[256];
        get_user_file_path(uid, file_path, sizeof(file_path));

        FILE *fp = fopen(file_path, "rb");
        if (!fp) {
            return -1;
        }

        if (fread(user, sizeof(User), 1, fp) != 1) {
            fclose(fp);
            return -1;
        }

        fclose(fp);

        // 3. 添加到缓存（懒加载）
        if (ensure_cache_initialized() == 0 && g_user_cache) {
            void *key = (void*)(uintptr_t)uid;  // 将 uint64_t 值转换为指针
            // 再次检查是否已经存在（可能并发添加了）
            void *existing_data = NULL;
            if (lru_cache_get(g_user_cache, key, &existing_data) == 0) {
                // 已存在，更新数据（lru_cache_get 已经更新了 LRU）
                UserCacheData *cache_data = (UserCacheData*)existing_data;
                cache_data->user = *user;
                return 0;
            }

            // 不存在，创建新数据
            UserCacheData *cache_data = malloc(sizeof(UserCacheData));
            if (cache_data) {
                cache_data->user = *user;
                lru_cache_put(g_user_cache, key, cache_data);
            }
        }

        return 0;
    }
    return 0;
}

// 检查用户文件是否存在 并且需要看角色的属性是否有效了，嗯
bool user_store_exists(uint64_t uid) {
    char file_path[256];
    get_user_file_path(uid, file_path, sizeof(file_path));
    if (access(file_path, F_OK) == 0) {
        User user ={0};
        user_store_get(uid,&user);
        if (user.is_deleted == false) {
            return 0;
        }
    }
    return -1;
}

// 扫描用户文件目录找最大UID
static uint64_t find_max_uid_from_files(void) {
    DIR *dp = opendir(CONFIG_PATH_USERS_DIR);
    if (!dp) {
        return 0;
    }

    uint64_t max_uid = 0;
    struct dirent *entry;

    while ((entry = readdir(dp)) != NULL) {
        if (strstr(entry->d_name, ".dat") != NULL) {
            uint64_t uid = strtoull(entry->d_name, NULL, 10);
            if (uid > max_uid) {
                max_uid = uid;
            }
        }
    }

    closedir(dp);
    return max_uid;
}

// 保存UID计数器到文件
static void save_uid_counter(void) {
    // 对于 _Atomic 类型，直接读取是原子的（C11标准保证）
    uint64_t current_uid = g_uid_generator.next_uid;

    if (current_uid == g_uid_generator.last_saved_uid) {
        return;
    }

    FILE *fp = fopen(UID_COUNTER_FILE, "w");
    if (!fp) {
        LOG_ERROR("打开UID计数器文件失败");
        return;
    }

    fprintf(fp, "%lu\n", current_uid);
    fflush(fp);
    fsync(fileno(fp));
    fclose(fp);

    g_uid_generator.last_saved_uid = current_uid;
    g_uid_generator.last_save_time = time(NULL);
}

// 初始化UID生成器（从文件恢复）
int user_store_uid_init(void) {
    ensure_user_dir();

    FILE *fp = fopen(UID_COUNTER_FILE, "r");
    if (fp) {
        char buffer[32];
        if (fgets(buffer, sizeof(buffer), fp)) {
            uint64_t saved_uid = strtoull(buffer, NULL, 10);
            if (saved_uid > 0) {
                // 对于 _Atomic 类型，直接赋值是原子的（C11标准保证）
                g_uid_generator.next_uid = saved_uid;
                g_uid_generator.last_saved_uid = saved_uid;
                LOG_INFO("从文件恢复UID计数器: %lu", saved_uid);
            }
        }
        fclose(fp);
    } else {
        // 文件不存在，尝试从现有用户文件找最大UID
        uint64_t max_uid = find_max_uid_from_files();
        if (max_uid > 0) {
            // 对于 _Atomic 类型，直接赋值是原子的（C11标准保证）
            g_uid_generator.next_uid = max_uid + 1;
            LOG_INFO("从用户文件扫描最大UID: %lu，下一UID: %lu", max_uid, max_uid + 1);
        }
    }

    return 0;
}

// 获取下一个UID（原子操作，线程安全，高性能）
uint64_t user_store_get_next_uid(void) {
    // 原子递增并返回（线程安全）
    // atomic_fetch_add返回操作前的值，然后原子地加上增量
    // 初始值是1，第一次调用：返回1，next_uid变成2
    // 第二次调用：返回2，next_uid变成3
    uint64_t uid = atomic_fetch_add(&g_uid_generator.next_uid, 1);

    // 定期保存（每100次或每10秒保存一次）
    time_t now = time(NULL);
    if (uid % 100 == 0 || (now - g_uid_generator.last_save_time) > 10) {
        pthread_mutex_lock(&g_uid_generator.save_mutex);
        save_uid_counter();
        pthread_mutex_unlock(&g_uid_generator.save_mutex);
    }

    return uid;
}

// 强制保存（程序退出时调用）
void user_store_uid_save(void) {
    pthread_mutex_lock(&g_uid_generator.save_mutex);
    save_uid_counter();
    pthread_mutex_unlock(&g_uid_generator.save_mutex);
}

// ==================== 缓存管理函数 ====================

// 初始化用户缓存（哈希表+LRU）
int user_store_cache_init(void) {
    if (g_user_cache) {
        return 0;  // 已经初始化
    }

    LRUCacheConfig config = {
        .hash_size = USER_CACHE_HASH_SIZE,
        .max_count = USER_CACHE_MAX_SIZE,
        .timeout_sec = USER_CACHE_TIMEOUT_SEC,
        .key_compare = uid_key_compare,
        .key_hash = uid_key_hash,
        .data_free = user_data_free
    };

    g_user_cache = lru_cache_create(&config);
    if (!g_user_cache) {
        LOG_ERROR("创建用户缓存失败");
        return -1;
    }

    LOG_INFO("用户缓存初始化成功 (哈希表大小: %zu, 最大容量: %zu, 超时: %u秒)",
             config.hash_size, config.max_count, config.timeout_sec);

    return 0;
}

// 从缓存移除用户（用于登出）
int user_store_cache_remove(uint64_t uid) {
    if (!g_user_cache) {
        return -1;  // 缓存未初始化
    }

    void *key = (void*)(uintptr_t)uid;  // 将 uint64_t 值转换为指针
    int ret = lru_cache_remove(g_user_cache, key);
    if (ret == 0) {
        LOG_DEBUG("从缓存移除用户: uid=%lu", uid);
    }
    return ret;
}

// 清理过期缓存（可选，用于后台线程或手动调用）
void room_store_cache_cleanup_expired(void) {
    if (g_user_cache) {
        lru_cache_cleanup_expired(g_user_cache);
    }
}



// ==================== Email索引相关函数 ====================

// Email索引数据（存储uid）
typedef struct {
    uint64_t uid;
} EmailIndexData;

// 字符串键比较函数（email）
static int email_key_compare(const void *key1, const void *key2) {
    return strcmp((const char*)key1, (const char*)key2);
}

// 字符串键哈希函数（email，FNV-1a算法）
static uint64_t email_key_hash(const void *key) {
    const char *str = (const char*)key;
    uint64_t hash = 2166136261ULL;  // FNV offset basis
    while (*str) {
        hash ^= (uint64_t)(unsigned char)(*str++);
        hash *= 16777619ULL;  // FNV prime
    }
    return hash;
}

// Email索引数据释放函数
static void email_index_data_free(void *data) {
    if (data) {
        free(data);
    }
}

// 从索引文件读取所有条目到内存
static int load_email_index_from_file(void) {
    FILE *fp = fopen(EMAIL_INDEX_FILE, "r");
    if (!fp) {
        // 文件不存在，第一次运行，正常
        return 0;
    }

    char line[512];
    int count = 0;
    while (fgets(line, sizeof(line), fp)) {
        // 格式：email:uid
        char *colon = strchr(line, ':');
        if (!colon) continue;
        *colon = '\0';

        char *email = line;
        uint64_t uid = strtoull(colon + 1, NULL, 10);
        if (uid == 0) continue;

        // 添加到内存索引
        if (g_email_index_cache) {
            EmailIndexData *data = malloc(sizeof(EmailIndexData));
            if (data) {
                data->uid = uid;
                char *email_key = strdup(email);
                if (email_key) {
                    lru_cache_put(g_email_index_cache, email_key, data);
                    count++;
                } else {
                    free(data);
                }
            }
        }
    }

    fclose(fp);
    LOG_INFO("从索引文件加载了 %d 个email索引条目", count);
    return count;
}

// 将内存索引保存到文件
static int save_email_index_to_file(void) {
    // 注意：这个方法需要遍历LRU缓存，但LRU缓存不提供遍历接口
    // 所以这里采用另一种方式：从所有用户文件中重建索引
    // 更简单的方式：每次更新索引时追加写入文件（但需要定期重建）

    FILE *fp = fopen(EMAIL_INDEX_FILE, "w");
    if (!fp) {
        LOG_ERROR("无法打开索引文件进行写入: %s", EMAIL_INDEX_FILE);
        return -1;
    }

    // 扫描所有用户文件，重建索引
    DIR *dp = opendir(CONFIG_PATH_USERS_DIR);
    if (!dp) {
        fclose(fp);
        return -1;
    }

    int count = 0;
    struct dirent *entry;
    while ((entry = readdir(dp)) != NULL) {
        if (strstr(entry->d_name, ".dat") != NULL) {
            uint64_t uid = strtoull(entry->d_name, NULL, 10);
            if (uid == 0) continue;

            User user = {0};
            if (user_store_get(uid, &user) == 0 && !user.is_deleted && user.email[0] != '\0') {
                fprintf(fp, "%s:%lu\n", user.email, uid);
                count++;
            }
        }
    }

    closedir(dp);
    fflush(fp);
    fsync(fileno(fp));
    fclose(fp);

    LOG_DEBUG("索引文件已保存，共 %d 个条目", count);
    return count;
}

// 初始化email索引
int user_store_index_init(void) {
    pthread_mutex_lock(&g_email_index_mutex);

    if (g_email_index_cache) {
        pthread_mutex_unlock(&g_email_index_mutex);
        return 0;  // 已经初始化
    }

    // 确保目录存在
    if (ensure_user_dir() != 0) {
        pthread_mutex_unlock(&g_email_index_mutex);
        return -1;
    }

    // 创建索引缓存（email -> uid）
    LRUCacheConfig config = {
        .hash_size = CONFIG_EMAIL_INDEX_HASH_SIZE,
        .max_count = CONFIG_EMAIL_INDEX_MAX_SIZE,
        .timeout_sec = 0,            // 不过期（索引应该常驻内存）
        .key_compare = email_key_compare,
        .key_hash = email_key_hash,
        .data_free = email_index_data_free
    };

    g_email_index_cache = lru_cache_create(&config);
    if (!g_email_index_cache) {
        LOG_ERROR("创建email索引缓存失败");
        pthread_mutex_unlock(&g_email_index_mutex);
        return -1;
    }

    // 从文件加载索引
    load_email_index_from_file();

    pthread_mutex_unlock(&g_email_index_mutex);

    LOG_INFO("Email索引初始化成功");
    return 0;
}

// 根据email查找uid
int user_store_get_by_email(const char *email, uint64_t *uid) {
    if (!email || !uid || email[0] == '\0') {
        return -1;
    }

    pthread_mutex_lock(&g_email_index_mutex);

    // 确保索引已初始化
    if (!g_email_index_cache) {
        if (user_store_index_init() != 0) {
            pthread_mutex_unlock(&g_email_index_mutex);
            return -1;
        }
    }

    void *data = NULL;
    if (lru_cache_get(g_email_index_cache, (void*)email, &data) == 0) {
        EmailIndexData *index_data = (EmailIndexData*)data;
        *uid = index_data->uid;
        pthread_mutex_unlock(&g_email_index_mutex);
        return 0;
    }

    pthread_mutex_unlock(&g_email_index_mutex);
    return -1;  // 未找到
}

// 添加email索引
int user_store_index_add(const char *email, uint64_t uid) {
    if (!email || email[0] == '\0' || uid == 0) {
        return -1;
    }

    pthread_mutex_lock(&g_email_index_mutex);

    // 确保索引已初始化
    if (!g_email_index_cache) {
        if (user_store_index_init() != 0) {
            pthread_mutex_unlock(&g_email_index_mutex);
            return -1;
        }
    }

    // 检查是否已存在
    void *existing_data = NULL;
    if (lru_cache_get(g_email_index_cache, (void*)email, &existing_data) == 0) {
        // 已存在，更新
        EmailIndexData *data = (EmailIndexData*)existing_data;
        data->uid = uid;
    } else {
        // 不存在，添加
        EmailIndexData *data = malloc(sizeof(EmailIndexData));
        if (!data) {
            pthread_mutex_unlock(&g_email_index_mutex);
            return -1;
        }
        data->uid = uid;

        char *email_key = strdup(email);
        if (!email_key) {
            free(data);
            pthread_mutex_unlock(&g_email_index_mutex);
            return -1;
        }

        if (lru_cache_put(g_email_index_cache, email_key, data) != 0) {
            free(email_key);
            free(data);
            pthread_mutex_unlock(&g_email_index_mutex);
            return -1;
        }
    }

    // 追加到索引文件
    FILE *fp = fopen(EMAIL_INDEX_FILE, "a");
    if (fp) {
        fprintf(fp, "%s:%lu\n", email, uid);
        fflush(fp);
        fsync(fileno(fp));
        fclose(fp);
    }

    pthread_mutex_unlock(&g_email_index_mutex);
    return 0;
}

// 更新email索引
int user_store_index_update(const char *old_email, const char *new_email, uint64_t uid) {
    if (!new_email || new_email[0] == '\0' || uid == 0) {
        return -1;
    }

    pthread_mutex_lock(&g_email_index_mutex);

    // 删除旧的索引
    if (old_email && old_email[0] != '\0') {
        lru_cache_remove(g_email_index_cache, (void*)old_email);
    }

    // 添加新的索引
    int ret = user_store_index_add(new_email, uid);
    if (ret == 0) {
        // 重建索引文件（因为文件中有旧的条目）
        save_email_index_to_file();
    }

    pthread_mutex_unlock(&g_email_index_mutex);
    return ret;
}

// 删除email索引
int user_store_index_remove(const char *email) {
    if (!email || email[0] == '\0') {
        return -1;
    }

    pthread_mutex_lock(&g_email_index_mutex);

    if (!g_email_index_cache) {
        pthread_mutex_unlock(&g_email_index_mutex);
        return -1;
    }

    int ret = lru_cache_remove(g_email_index_cache, (void*)email);
    if (ret == 0) {
        // 重建索引文件
        save_email_index_to_file();
    }

    pthread_mutex_unlock(&g_email_index_mutex);
    return ret;
}

// 清理索引
void user_store_index_cleanup(void) {
    pthread_mutex_lock(&g_email_index_mutex);

    if (g_email_index_cache) {
        // 保存索引到文件
        save_email_index_to_file();

        // 销毁缓存
        lru_cache_destroy(g_email_index_cache);
        g_email_index_cache = NULL;
    }

    pthread_mutex_unlock(&g_email_index_mutex);
}