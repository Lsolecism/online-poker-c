//
// Created by yiyu on 2025/12/15.
//
//好友关系
#ifndef PUKER_FRIEND_STORE_H
#define PUKER_FRIEND_STORE_H
#include <stdbool.h>
#include <stdint.h>

// 好友关系状态
typedef enum {
    FRIEND_STATUS_PENDING = 0,     // 待处理（申请中）
    FRIEND_STATUS_ACCEPTED = 1,    // 已接受（正式好友）
} FriendStatus;

// 单个好友信息（固定大小）
typedef struct {
    uint64_t friend_id;            // 好友ID
    uint64_t created_at;           // 成为好友的时间（或申请时间）
    uint64_t updated_at;           // 更新时间
    char remark[64];               // 备注名（可为空）
    FriendStatus status;           // 好友状态
} FriendInfo;

// 好友列表（内存结构，动态数组）
typedef struct {
    uint64_t user_id;              // 用户ID
    uint32_t friend_count;         // 好友数量
    FriendInfo *friends;           // 好友数组（动态分配）
} FriendList;

/* 存储方式：
 * 文件路径：data/friends/{user_id}.friends
 * 文件格式：二进制
 *     [user_id: 8字节]
 *     [friend_count: 4字节]
 *     [friends数组: friend_count * sizeof(FriendInfo)]
 */


static int get_friend_info(uint64_t uid, uint64_t friend_id, FriendInfo *friend_info);

// 添加好友（直接在文件中进行操作了
int friend_store_add(uint64_t uid1, uint64_t uid2);

int friend_store_update(uint64_t uid1, uint64_t uid2,const FriendInfo *info);

// 删除好友（单向删除）
int friend_store_remove(uint64_t uid1, uint64_t uid2);

// 获取用户的好友列表（动态分配，需要调用者释放）
// 返回的 FriendList 需要调用 friend_store_list_free 释放
int friend_store_get_list(uint64_t uid, FriendList **list);

// 检查两个用户是否是好友（status=ACCEPTED）
bool friend_store_exists(uint64_t uid1, uint64_t uid2);

// 更新好友备注
int friend_store_update_remark(uint64_t uid, uint64_t friend_id, const char *remark);

// 添加或更新好友为ACCEPTED状态（用于双向好友关系）
// 如果好友不存在，则添加状态为ACCEPTED的好友；如果已存在，则更新状态为ACCEPTED
int friend_store_add_or_update_accepted(uint64_t uid1, uint64_t uid2);

// 释放好友列表内存
void friend_store_list_free(FriendList *list);

#endif //PUKER_FRIEND_STORE_H