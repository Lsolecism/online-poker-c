//
// Created by yiyu on 2025/12/15.
//

#include "friend_store.h"

#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>

#include "../utils/log.h"
#include "../utils/config.h"

// 线程安全：使用互斥锁保护文件操作
static pthread_mutex_t g_friend_mutex = PTHREAD_MUTEX_INITIALIZER;

// ==================== 辅助函数 ====================

// 生成好友列表文件路径
static void get_friend_file_path(uint64_t uid, char *path, size_t path_size) {
    config_get_friend_file_path(path, path_size, uid);
}

// 确保目录存在
static int ensure_friend_dir(void) {
    struct stat st;
    if (stat(CONFIG_PATH_FRIENDS_DIR, &st) != 0) {
        if (mkdir(CONFIG_PATH_FRIENDS_DIR, CONFIG_DIR_MODE) != 0) {
            LOG_ERROR("创建好友目录失败");
            return -1;
        }
    }
    return 0;
}

// 从文件读取好友列表（内部函数，不获取锁// 调用者需要已经获取 g_friend_mutex
static int read_friend_list_internal(uint64_t uid, FriendList *list) {
    char file_path[256];
    get_friend_file_path(uid, file_path, sizeof(file_path));
    
    FILE *fp = fopen(file_path, "rb");
    if (!fp) {
        // 文件不存在，返回空列表
        list->user_id = uid;
        list->friend_count = 0;
        list->friends = NULL;
        return 0;
    }
    
    // 读取 user_id
    if (fread(&list->user_id, sizeof(uint64_t), 1, fp) != 1) {
        fclose(fp);
        LOG_ERROR("读取好友列表文件失败（user_id）: uid=%lu", uid);
        return -1;
    }
    
    // 验证 user_id 是否匹配
    if (list->user_id != uid) {
        fclose(fp);
        LOG_ERROR("好友列表文件中的user_id不匹配: file=%lu, expected=%lu", 
                  list->user_id, uid);
        return -1;
    }
    
    // 读取 friend_count
    if (fread(&list->friend_count, sizeof(uint32_t), 1, fp) != 1) {
        fclose(fp);
        LOG_ERROR("读取好友列表文件失败（friend_count）: uid=%lu", uid);
        return -1;
    }
    
    // 动态分配 friends 数组
    if (list->friend_count > 0) {
        list->friends = malloc(sizeof(FriendInfo) * list->friend_count);
        if (!list->friends) {
            fclose(fp);
            LOG_ERROR("分配好友数组内存失败: uid=%lu, count=%u", 
                      uid, list->friend_count);
            return -1;
        }
        
        // 读取 friends 数组
        if (fread(list->friends, sizeof(FriendInfo), list->friend_count, fp) != list->friend_count) {
            free(list->friends);
            fclose(fp);
            LOG_ERROR("读取好友列表文件失败（friends数组）: uid=%lu", uid);
            return -1;
        }
        
        // 确保所有备注字段正确终止（防御性编程，避免乱码）
        for (uint32_t i = 0; i < list->friend_count; i++) {
            list->friends[i].remark[63] = '\0';  // 确保字符串正确终止
        }
    } else {
        list->friends = NULL;
    }
    
    fclose(fp);
    return 0;
}

// 在文件中更新指定索引的好友信息（直接覆盖，高性能）// 调用者需要已经获取 g_friend_mutex 并且知道index的数值是多少
static int update_friend_in_file(const char *file_path, int index, const FriendInfo *friend_info) {
    FILE *fp = fopen(file_path, "r+b");  // 读写模式
    if (!fp) {
        return -1;
    }
    
    // 计算好友在文件中的偏移位置
    // 文件布局: [user_id:8字节][friend_count:4字节][FriendInfo[0]][FriendInfo[1]]...
    size_t offset = 8 + 4 + (size_t)index * sizeof(FriendInfo);
    
    // 定位到对应位置
    if (fseek(fp, (long)offset, SEEK_SET) != 0) {
        fclose(fp);
        return -1;
    }
    
    // 直接覆盖写入
    if (fwrite(friend_info, sizeof(FriendInfo), 1, fp) != 1) {
        fclose(fp);
        return -1;
    }
    
    // 确保数据写入磁盘
    fflush(fp);
    fsync(fileno(fp));
    fclose(fp);
    
    return 0;
}

// 追加新好友到文件末尾（高性能添加）
static int append_friend_to_file(const char *file_path, uint64_t uid, uint32_t old_count, const FriendInfo *friend_info) {
    FILE *fp = fopen(file_path, "r+b");  // 读写模式
    bool is_new_file = false;

    if (!fp) {
        // 文件不存在，创建新文件
        fp = fopen(file_path, "wb");
        if (!fp) {
            LOG_ERROR("function:append_friend_to_file reason:文件打开失败");
            return -1;
        }
        is_new_file = true;
    }

    if (is_new_file) {
        // 新文件，先写入文件头：user_id + friend_count
        if (fwrite(&uid, sizeof(uint64_t), 1, fp) != 1) {
            fclose(fp);
            return -1;
        }
        uint32_t count = 1;
        if (fwrite(&count, sizeof(uint32_t), 1, fp) != 1) {
            fclose(fp);
            return -1;
        }
        // 然后写入第一个好友信息
        if (fwrite(friend_info, sizeof(FriendInfo), 1, fp) != 1) {
            fclose(fp);
            return -1;
        }
    } else {
        // 追加到文件末尾
        if (fseek(fp, 0, SEEK_END) != 0) {
            fclose(fp);
            return -1;
        }

        // 写入新好友信息
        if (fwrite(friend_info, sizeof(FriendInfo), 1, fp) != 1) {
            fclose(fp);
            return -1;
        }

        // 更新 friend_count（定位到count位置）
        uint32_t new_count = old_count + 1;
        if (fseek(fp, 8, SEEK_SET) != 0) {  // 跳过user_id(8字节)
            fclose(fp);
            return -1;
        }

        if (fwrite(&new_count, sizeof(uint32_t), 1, fp) != 1) {
            fclose(fp);
            return -1;
        }
    }

    // 确保数据写入磁盘
    fflush(fp);
    fsync(fileno(fp));
    fclose(fp);

    return 0;
}

// 在好友列表中查找指定好友的索引（内存版本）
static int find_friend_index(const FriendList *list, uint64_t friend_id) {
    if (!list->friends) {
        return -1;
    }
    
    for (uint32_t i = 0; i < list->friend_count; i++) {
        if (list->friends[i].friend_id == friend_id) {
            return (int)i;
        }
    }
    return -1;
}

// 在文件中查找指定好友的索引（不需要读取整个文件到内存）// 返回索引，如果没找到返回-1
static int find_friend_index_in_file(const char *file_path, uint64_t friend_id, uint32_t *out_count) {
    FILE *fp = fopen(file_path, "rb");
    if (!fp) {
        return -1;  // 文件不存在
    }
    
    // 跳过 user_id
    uint64_t file_uid;
    if (fread(&file_uid, sizeof(uint64_t), 1, fp) != 1) {
        fclose(fp);
        return -1;
    }
    
    // 读取 friend_count
    uint32_t friend_count;
    if (fread(&friend_count, sizeof(uint32_t), 1, fp) != 1) {
        fclose(fp);
        return -1;
    }
    
    if (out_count) {
        *out_count = friend_count;
    }
    
    // 逐个读取好友信息查找
    for (uint32_t i = 0; i < friend_count; i++) {
        FriendInfo friend;
        if (fread(&friend, sizeof(FriendInfo), 1, fp) != 1) {
            fclose(fp);
            return -1;
        }
        
        if (friend.friend_id == friend_id) {
            fclose(fp);
            return (int)i;
        }
    }
    
    fclose(fp);
    return -1;  // 没找到
}

static int get_friend_info(uint64_t uid, uint64_t friend_id, FriendInfo *friend_info) {
    if (uid == 0 || friend_id == 0 || friend_id == uid || !friend_info) {
        LOG_ERROR("get_friend_info: 无效的参数: uid=%lu, friend_id=%lu", uid, friend_id);
        return -1;
    }

    char file_path[256];
    get_friend_file_path(uid, file_path, sizeof(file_path));

    // 在文件中查找好友索引（不需要读取整个文件）
    int index = find_friend_index_in_file(file_path, friend_id, NULL);
    if (index < 0) {
        LOG_ERROR("get_friend_info: 好友不存在: uid=%lu, friend_id=%lu", uid, friend_id);
        return -1;
    }

    // 打开文件并读取好友信息
    FILE *fp = fopen(file_path, "rb");
    if (!fp) {
        LOG_ERROR("get_friend_info: 打开好友列表文件失败: uid=%lu", uid);
        return -1;
    }

    // 定位到好友位置
    // 文件布局: [user_id:8字节][friend_count:4字节][FriendInfo[0]][FriendInfo[1]]...
    size_t offset = 8 + 4 + (size_t)index * sizeof(FriendInfo);
    if (fseek(fp, (long)offset, SEEK_SET) != 0) {
        fclose(fp);
        LOG_ERROR("get_friend_info: 定位好友位置失败: uid=%lu, friend_id=%lu, index=%d",
                  uid, friend_id, index);
        return -1;
    }

    // 读取好友信息
    if (fread(friend_info, sizeof(FriendInfo), 1, fp) != 1) {
        fclose(fp);
        LOG_ERROR("get_friend_info: 读取好友信息失败: uid=%lu, friend_id=%lu", uid, friend_id);
        return -1;
    }

    fclose(fp);

    LOG_DEBUG("get_friend_info: 成功获取好友信息: uid=%lu, friend_id=%lu", uid, friend_id);
    return 0;
}

// ==================== 公共接口 ====================

// 获取用户的好友列表（动态分配，需要调用者释放）返回的 FriendList 需要调用 friend_store_list_free 释放
int friend_store_get_list(uint64_t uid, FriendList **list) {
    if (!list || uid == 0) {
        return -1;
    }
    
    pthread_mutex_lock(&g_friend_mutex);
    
    FriendList *result = malloc(sizeof(FriendList));
    if (!result) {
        pthread_mutex_unlock(&g_friend_mutex);
        LOG_ERROR("分配好友列表内存失败: uid=%lu", uid);
        return -1;
    }
    
    if (read_friend_list_internal(uid, result) != 0) {
        free(result);
        pthread_mutex_unlock(&g_friend_mutex);
        return -1;
    }
    
    pthread_mutex_unlock(&g_friend_mutex);
    
    *list = result;
    return 0;
}

// 释放好友列表内存
void friend_store_list_free(FriendList *list) {
    if (list) {
        if (list->friends) {
            free(list->friends);
        }
        free(list);
    }
}

// 检查两个用户是否是好友（status=ACCEPTED）
bool friend_store_exists(uint64_t uid1, uint64_t uid2) {
    if (uid1 == 0 || uid2 == 0 || uid1 == uid2) {
        return false;
    }
    
    pthread_mutex_lock(&g_friend_mutex);
    
    FriendList list = {0};
    if (read_friend_list_internal(uid1, &list) != 0) {
        pthread_mutex_unlock(&g_friend_mutex);
        if (list.friends) {
            free(list.friends);
        }
        return false;
    }
    
    // 查找好友
    int index = find_friend_index(&list, uid2);
    bool exists = false;
    if (index >= 0 && list.friends[index].status == FRIEND_STATUS_ACCEPTED) {
        exists = true;
    }
    
    if (list.friends) {
        free(list.friends);
    }
    
    pthread_mutex_unlock(&g_friend_mutex);
    return exists;
}

// 添加好友（单向操作，双向操作由Service层处理）// 如果好友已存在，则更新其信息
int friend_store_add(uint64_t uid1, uint64_t uid2) {
    if (uid1 == 0 || uid2 == 0 || uid1 == uid2) {
        LOG_ERROR("friend_store_add: 无效的参数: uid1=%lu, uid2=%lu", uid1, uid2);
        return -1;
    }
    
    pthread_mutex_lock(&g_friend_mutex);
    
    char file_path[256];
    get_friend_file_path(uid1, file_path, sizeof(file_path));
    
    // 在文件中查找好友索引（不需要读取整个文件）
    uint32_t friend_count = 0;
    int index = find_friend_index_in_file(file_path, uid2, &friend_count);
    
    uint64_t now = time(NULL);
    
    if (index >= 0) {
        pthread_mutex_unlock(&g_friend_mutex);
        LOG_INFO("uid1:%lu,uid2:%lu 这两个用户已经是好友了", uid1, uid2);
        return 0;
    }
    // 好友不存在，追加到文件末尾（高性能添加）
    if (ensure_friend_dir() != 0) {
        pthread_mutex_unlock(&g_friend_mutex);
        return -1;
    }

    // 文件已存在，追加模式
    FriendInfo new_friend = {
        .friend_id = uid2,
        .created_at = now,
        .updated_at = now,
        .remark = {0},
        .status = FRIEND_STATUS_PENDING
    };

    int ret = append_friend_to_file(file_path,uid1,friend_count, &new_friend);
    pthread_mutex_unlock(&g_friend_mutex);

    if (ret == 0) {
        LOG_DEBUG("添加好友申请成功待确认（追加）: uid1=%lu, uid2=%lu", uid1, uid2);
    }
    return ret;
}

// 修改好友信息
int friend_store_update(uint64_t uid, uint64_t friend_id, const FriendInfo *info) {
    if ( uid == 0 || friend_id == 0 || info == NULL) {
        LOG_ERROR("friend_store_update: 无效的参数: uid=%lu, friend_id=%lu, info=%p", uid, friend_id, info);
        return -1;
    }
    pthread_mutex_lock(&g_friend_mutex);

    char file_path[256];
    get_friend_file_path(uid, file_path, sizeof(file_path));

    // 在文件中查找好友索引（不需要读取整个文件）
    int index = find_friend_index_in_file(file_path, friend_id, NULL);
    if (index < 0) {
        pthread_mutex_unlock(&g_friend_mutex);
        LOG_ERROR("好友不存在，无法更新备注: uid=%lu, friend_id=%lu", uid, friend_id);
        return -1;
    }

    // 读取当前的好友信息
    FILE *fp = fopen(file_path, "rb");
    if (!fp) {
        pthread_mutex_unlock(&g_friend_mutex);
        LOG_ERROR("打开好友列表文件失败: uid=%lu", uid);
        return -1;
    }

    // 定位到好友位置
    size_t offset = 8 + 4 + (size_t)index * sizeof(FriendInfo);
    if (fseek(fp, (long)offset, SEEK_SET) != 0) {
        fclose(fp);
        pthread_mutex_unlock(&g_friend_mutex);
        return -1;
    }
    fclose(fp);

    int ret = update_friend_in_file(file_path,index,info);
    pthread_mutex_unlock(&g_friend_mutex);
    if (ret == 0) {
        LOG_DEBUG("更新好友信息成功: uid=%lu, friend_id=%lu", uid, friend_id);
    }
    return ret;
}

// 删除好友（单向删除）只移动后面的数据，不读取整个文件
int friend_store_remove(uint64_t uid1, uint64_t uid2) {
    if (uid1 == 0 || uid2 == 0 || uid1 == uid2) {
        LOG_ERROR("friend_store_remove: 无效的参数: uid1=%lu, uid2=%lu", uid1, uid2);
        return -1;
    }
    
    pthread_mutex_lock(&g_friend_mutex);
    
    char file_path[256];
    get_friend_file_path(uid1, file_path, sizeof(file_path));
    
    // 在文件中查找好友索引
    uint32_t friend_count = 0;
    int index = find_friend_index_in_file(file_path, uid2, &friend_count);
    if (index < 0) {
        // 好友不存在，直接返回成功（幂等操作）
        pthread_mutex_unlock(&g_friend_mutex);
        LOG_DEBUG("好友不存在，无需删除: uid1=%lu, uid2=%lu", uid1, uid2);
        return 0;
    }
    
    // 如果删除的是最后一个，只需要更新count和截断文件
    if ((uint32_t)index == friend_count - 1) {
        FILE *fp = fopen(file_path, "r+b");
        if (!fp) {
            pthread_mutex_unlock(&g_friend_mutex);
            return -1;
        }
        
        // 更新 friend_count
        uint32_t new_count = friend_count - 1;
        if (fseek(fp, 8, SEEK_SET) != 0) {
            fclose(fp);
            pthread_mutex_unlock(&g_friend_mutex);
            return -1;
        }
        if (fwrite(&new_count, sizeof(uint32_t), 1, fp) != 1) {
            fclose(fp);
            pthread_mutex_unlock(&g_friend_mutex);
            return -1;
        }
        
        // 截断文件（删除最后一个FriendInfo）
        size_t new_size = 8 + 4 + (size_t)new_count * sizeof(FriendInfo);
        if (ftruncate(fileno(fp), (off_t)new_size) != 0) {
            fclose(fp);
            pthread_mutex_unlock(&g_friend_mutex);
            return -1;
        }
        
        fflush(fp);
        fsync(fileno(fp));
        fclose(fp);
        
        pthread_mutex_unlock(&g_friend_mutex);
        LOG_DEBUG("删除好友成功（最后一个）: uid1=%lu, uid2=%lu", uid1, uid2);
        return 0;
    }
    
    // 删除中间的元素，需要将后面的数据前移
    // 优化：只移动后面的数据，不需要读取整个文件
    FILE *fp = fopen(file_path, "r+b");
    if (!fp) {
        pthread_mutex_unlock(&g_friend_mutex);
        return -1;
    }
    
    size_t sizeof_friend = sizeof(FriendInfo);
    size_t move_count = friend_count - index - 1;  // 需要移动的元素数量
    
    // 读取后面的所有数据到内存（只读需要移动的部分）
    FriendInfo *buffer = malloc(sizeof_friend * move_count);
    if (!buffer) {
        fclose(fp);
        pthread_mutex_unlock(&g_friend_mutex);
        LOG_ERROR("分配移动缓冲区失败: uid=%lu", uid1);
        return -1;
    }
    
    // 定位到要删除的元素后面
    size_t read_offset = 8 + 4 + (size_t)(index + 1) * sizeof_friend;
    if (fseek(fp, (long)read_offset, SEEK_SET) != 0) {
        free(buffer);
        fclose(fp);
        pthread_mutex_unlock(&g_friend_mutex);
        return -1;
    }
    
    // 读取后面的数据
    if (fread(buffer, sizeof_friend, move_count, fp) != move_count) {
        free(buffer);
        fclose(fp);
        pthread_mutex_unlock(&g_friend_mutex);
        return -1;
    }
    
    // 将数据写回（前移一个位置）
    size_t write_offset = 8 + 4 + (size_t)index * sizeof_friend;
    if (fseek(fp, (long)write_offset, SEEK_SET) != 0) {
        free(buffer);
        fclose(fp);
        pthread_mutex_unlock(&g_friend_mutex);
        return -1;
    }
    
    if (fwrite(buffer, sizeof_friend, move_count, fp) != move_count) {
        free(buffer);
        fclose(fp);
        pthread_mutex_unlock(&g_friend_mutex);
        return -1;
    }
    
    free(buffer);
    
    // 更新 friend_count
    uint32_t new_count = friend_count - 1;
    if (fseek(fp, 8, SEEK_SET) != 0) {
        fclose(fp);
        pthread_mutex_unlock(&g_friend_mutex);
        return -1;
    }
    if (fwrite(&new_count, sizeof(uint32_t), 1, fp) != 1) {
        fclose(fp);
        pthread_mutex_unlock(&g_friend_mutex);
        return -1;
    }
    
    // 截断文件
    size_t new_size = 8 + 4 + (size_t)new_count * sizeof_friend;
    if (ftruncate(fileno(fp), (off_t)new_size) != 0) {
        fclose(fp);
        pthread_mutex_unlock(&g_friend_mutex);
        return -1;
    }
    
    fflush(fp);
    fsync(fileno(fp));
    fclose(fp);
    
    pthread_mutex_unlock(&g_friend_mutex);
    LOG_DEBUG("删除好友成功: uid1=%lu, uid2=%lu", uid1, uid2);
    return 0;
}

// 更新好友备注 pass
int friend_store_update_remark(uint64_t uid, uint64_t friend_id, const char *remark) {
    if (uid == 0 || friend_id == 0 || uid == friend_id) {
        LOG_ERROR("friend_store_update_remark: 无效的参数: uid=%lu, friend_id=%lu", 
                  uid, friend_id);
        return -1;
    }
    
    // remark可以为NULL，表示清空备注
    if (remark && strlen(remark) >= 64) {
        LOG_ERROR("friend_store_update_remark: 备注过长: uid=%lu", uid);
        return -1;
    }
    
    pthread_mutex_lock(&g_friend_mutex);
    
    char file_path[256];
    get_friend_file_path(uid, file_path, sizeof(file_path));
    
    // 在文件中查找好友索引（不需要读取整个文件）
    int index = find_friend_index_in_file(file_path, friend_id, NULL);
    if (index < 0) {
        pthread_mutex_unlock(&g_friend_mutex);
        LOG_ERROR("好友不存在，无法更新备注: uid=%lu, friend_id=%lu", uid, friend_id);
        return -1;
    }
    
    // 读取当前的好友信息
    FILE *fp = fopen(file_path, "rb");
    if (!fp) {
        pthread_mutex_unlock(&g_friend_mutex);
        LOG_ERROR("打开好友列表文件失败: uid=%lu", uid);
        return -1;
    }
    
    // 定位到好友位置
    size_t offset = 8 + 4 + (size_t)index * sizeof(FriendInfo);
    if (fseek(fp, (long)offset, SEEK_SET) != 0) {
        fclose(fp);
        pthread_mutex_unlock(&g_friend_mutex);
        return -1;
    }
    
    FriendInfo friend_info;
    if (fread(&friend_info, sizeof(FriendInfo), 1, fp) != 1) {
        fclose(fp);
        pthread_mutex_unlock(&g_friend_mutex);
        return -1;
    }
    fclose(fp);
    
    // 更新备注
    if (remark && strlen(remark) > 0) {
        // 使用 snprintf 更安全，确保字符串正确终止
        snprintf(friend_info.remark, sizeof(friend_info.remark), "%s", remark);
        friend_info.remark[sizeof(friend_info.remark) - 1] = '\0';  // 确保终止
    } else {
        // 清空备注
        memset(friend_info.remark, 0, sizeof(friend_info.remark));
    }
    friend_info.updated_at = time(NULL);
    
    // 直接定位覆盖写入（高性能）
    int ret = update_friend_in_file(file_path, index, &friend_info);
    
    pthread_mutex_unlock(&g_friend_mutex);
    
    if (ret == 0) {
        LOG_DEBUG("更新好友备注成功: uid=%lu, friend_id=%lu", uid, friend_id);
    }
    return ret;
}

// 添加或更新好友为ACCEPTED状态（用于双向好友关系）
// 如果好友不存在，则添加状态为ACCEPTED的好友；如果已存在，则更新状态为ACCEPTED
int friend_store_add_or_update_accepted(uint64_t uid1, uint64_t uid2) {
    if (uid1 == 0 || uid2 == 0 || uid1 == uid2) {
        LOG_ERROR("friend_store_add_or_update_accepted: 无效的参数: uid1=%lu, uid2=%lu", uid1, uid2);
        return -1;
    }
    
    pthread_mutex_lock(&g_friend_mutex);
    
    char file_path[256];
    get_friend_file_path(uid2, file_path, sizeof(file_path));
    
    // 在文件中查找好友索引
    uint32_t friend_count = 0;
    int index = find_friend_index_in_file(file_path, uid1, &friend_count);
    
    uint64_t now = time(NULL);
    
    if (index >= 0) {
        // 好友已存在，更新状态为ACCEPTED
        FriendInfo friend_info = {0};
        
        // 读取当前的好友信息
        FILE *fp = fopen(file_path, "rb");
        if (!fp) {
            pthread_mutex_unlock(&g_friend_mutex);
            LOG_ERROR("打开好友列表文件失败: uid=%lu", uid2);
            return -1;
        }
        
        // 定位到好友位置
        size_t offset = 8 + 4 + (size_t)index * sizeof(FriendInfo);
        if (fseek(fp, (long)offset, SEEK_SET) != 0) {
            fclose(fp);
            pthread_mutex_unlock(&g_friend_mutex);
            return -1;
        }
        
        if (fread(&friend_info, sizeof(FriendInfo), 1, fp) != 1) {
            fclose(fp);
            pthread_mutex_unlock(&g_friend_mutex);
            return -1;
        }
        fclose(fp);
        
        // 更新状态为ACCEPTED
        friend_info.status = FRIEND_STATUS_ACCEPTED;
        friend_info.updated_at = now;
        // 如果created_at为0，设置为当前时间
        if (friend_info.created_at == 0) {
            friend_info.created_at = now;
        }
        
        int ret = update_friend_in_file(file_path, index, &friend_info);
        pthread_mutex_unlock(&g_friend_mutex);
        
        if (ret == 0) {
            LOG_DEBUG("更新好友状态为ACCEPTED成功: uid2=%lu, uid1=%lu", uid2, uid1);
        }
        return ret;
    } else {
        // 好友不存在，添加状态为ACCEPTED的好友
        if (ensure_friend_dir() != 0) {
            pthread_mutex_unlock(&g_friend_mutex);
            return -1;
        }
        
        FriendInfo new_friend = {
            .friend_id = uid1,
            .created_at = now,
            .updated_at = now,
            .remark = {0},
            .status = FRIEND_STATUS_ACCEPTED
        };
        
        int ret = append_friend_to_file(file_path, uid2, friend_count, &new_friend);
        pthread_mutex_unlock(&g_friend_mutex);
        
        if (ret == 0) {
            LOG_DEBUG("添加好友为ACCEPTED状态成功: uid2=%lu, uid1=%lu", uid2, uid1);
        }
        return ret;
    }
}
