//
// Created by yiyu on 2025/12/15.
//
//用户数据存储 （mmap+原子操作）
#ifndef PUKER_USER_STORE_H
#define PUKER_USER_STORE_H
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint64_t uid;                  // 用户ID（主键，自增）
    char passwd_hash[65];          // 密码哈希（SHA256，64个十六进制字符 + '\0'）
    int age;                       // 年龄
    char phone[16];                // 手机号（11位）
    char email[256];               // 邮箱
    int sex;                       // 性别：0-未知，1-男，2-女
    int64_t money;                 // 金币（使用int64避免溢出）
    char name[64];                 // 用户名
    uint64_t created_at;           // 创建时间（Unix时间戳）
    uint64_t updated_at;           // 更新时间
    uint64_t last_login_at;        // 最后登录时间（可选）
    bool is_deleted;               // 是否是无效账号了
    bool is_online;                // 是否在线
} User;

/*存储方式：
文件路径：data/users/{uid}.dat
格式：二进制（固定大小，便于mmap）*/

// 写用户
int user_store_write(const User *user);

// 获取用户（通过UID）
int user_store_get(uint64_t uid, User *user);

bool user_store_exists(uint64_t uid);

void user_store_uid_save(void);// 推出时强制保存UID
uint64_t user_store_get_next_uid(void);// 获取下一个UID（原子操作，线程安全）
int user_store_uid_init(void);// 初始化UID生成器（从文件恢复）

// 缓存管理
int user_store_cache_init(void);// 初始化用户缓存（哈希表+LRU）
int user_store_cache_remove(uint64_t uid);// 从缓存移除用户（用于登出）
void room_store_cache_cleanup_expired(void);// 清理过期缓存（可选）

// 索引管理（Email -> UID）
int user_store_index_init(void);// 初始化email索引（从文件加载到内存）
int user_store_get_by_email(const char *email, uint64_t *uid);// 根据email查找uid
int user_store_index_add(const char *email, uint64_t uid);// 添加email索引
int user_store_index_update(const char *old_email, const char *new_email, uint64_t uid);// 更新email索引
int user_store_index_remove(const char *email);// 删除email索引
void user_store_index_cleanup(void);// 清理索引（程序退出时调用）

#endif //PUKER_USER_STORE_H