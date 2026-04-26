//
// Created by yiyu on 2025/12/15.
//

#include "chat_store.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/file.h>  // for flock
#include "../utils/log.h"
#include "../utils/config.h"

static int ensure_chat_dir(const char *subdir) {
    char dir_path[256];
    snprintf(dir_path, sizeof(dir_path), "%s/%s", CONFIG_PATH_CHAT_DIR, subdir);

    struct stat st;
    if (stat(dir_path, &st) != 0) {
        if (mkdir(dir_path, CONFIG_DIR_MODE) != 0) {
            LOG_ERROR("创建聊天目录失败: %s", dir_path);
            return -1;
        }
    }
    return 0;
}

// 获取最近的N条消息（从新到旧）
// 返回的消息数组，messages[0] 是最新的，messages[count-1] 是最旧的
// start_index: 返回起始索引（最新消息的索引），可用于后续分页
int chat_store_get_private_history_recent(uint64_t uid1, uint64_t uid2,
                                   int limit,
                                   PrivateChatMessageList **list,
                                   uint64_t *start_index) {
    if (uid1 == 0 || uid2 == 0 || limit <= 0 || !list || !start_index) {
        LOG_ERROR("chat_store_get_private_history_recent: 无效的参数");
        return -1;
    }
    
    // 确保 uid1 < uid2（统一文件路径）
    if (uid1 > uid2) {
        uint64_t tmp = uid1;
        uid1 = uid2;
        uid2 = tmp;
    }
    
    char file_path[256];
    config_get_chat_private_file_path(file_path, sizeof(file_path), uid1, uid2);
    
    FILE *fp = fopen(file_path, "rb");
    if (!fp) {
        // 文件不存在，返回空列表
        PrivateChatMessageList *result = malloc(sizeof(PrivateChatMessageList));
        if (!result) {
            return -1;
        }
        result->message_count = 0;
        result->messages = NULL;
        *list = result;
        *start_index = 0;
        return 0;
    }
    
    // 获取文件大小
    fseek(fp, 0, SEEK_END);
    long file_size = ftell(fp);
    
    if (file_size == 0 || file_size % PRIVATE_MSG_RECORD_SIZE != 0) {
        fclose(fp);
        PrivateChatMessageList *result = malloc(sizeof(PrivateChatMessageList));
        if (!result) {
            return -1;
        }
        result->message_count = 0;
        result->messages = NULL;
        *list = result;
        *start_index = 0;
        return 0;
    }
    
    // 通过文件大小计算总消息数
    uint64_t total_count = (uint64_t)file_size / PRIVATE_MSG_RECORD_SIZE;
    
    if (total_count == 0) {
        fclose(fp);
        PrivateChatMessageList *result = malloc(sizeof(PrivateChatMessageList));
        if (!result) {
            return -1;
        }
        result->message_count = 0;
        result->messages = NULL;
        *list = result;
        *start_index = 0;
        return 0;
    }
    
    // 计算要读取的消息范围（从最新到最旧）
    // 最新消息的索引 = total_count - 1
    uint64_t latest_index = total_count - 1;
    uint64_t start_idx = (latest_index >= (uint64_t)(limit - 1)) ? (latest_index - (limit - 1)) : 0;
    uint64_t actual_limit = (latest_index - start_idx + 1 < (uint64_t)limit) ? (latest_index - start_idx + 1) : (uint64_t)limit;
    
    // 分配结果结构体
    PrivateChatMessageList *result = malloc(sizeof(PrivateChatMessageList));
    if (!result) {
        fclose(fp);
        LOG_ERROR("chat_store_get_private_history_recent: 分配结果结构体内存失败");
        return -1;
    }
    
    // 分配消息数组（结构体数组，不是指针数组）
    result->messages = malloc(sizeof(PrivateChatMessage) * actual_limit);
    if (!result->messages) {
        free(result);
        fclose(fp);
        LOG_ERROR("chat_store_get_private_history_recent: 分配消息数组内存失败");
        return -1;
    }
    
    result->message_count = (uint32_t)actual_limit;
    
    // 从最新到最旧读取消息（索引从大到小）
    for (uint64_t i = 0; i < actual_limit; i++) {
        uint64_t msg_index = latest_index - i;  // 从最新开始
        
        // 计算offset
        off_t offset = (off_t)msg_index * PRIVATE_MSG_RECORD_SIZE;
        
        // 定位到该记录
        if (fseek(fp, offset, SEEK_SET) != 0) {
            free(result->messages);
            free(result);
            fclose(fp);
            return -1;
        }
        
        // 直接读取到数组中
        if (fread(&result->messages[i], PRIVATE_MSG_RECORD_SIZE, 1, fp) != 1) {
            free(result->messages);
            free(result);
            fclose(fp);
            return -1;
        }
        
        // 确保消息字符串正确终止（防止乱码）
        result->messages[i].message[PRIVATE_MSG_MESSAGE_SIZE - 1] = '\0';
    }
    
    fclose(fp);
    
    // 返回结果
    *list = result;
    *start_index = start_idx;  // 返回起始索引（最旧消息的索引）
    
    return 0;
}

// 通过索引获取消息（快速分页）
int chat_store_get_private_history_by_index(uint64_t uid1, uint64_t uid2,
                                            uint64_t start_index,
                                            int limit,
                                            PrivateChatMessageList **list) {
    if (uid1 == 0 || uid2 == 0 || limit <= 0 || !list) {
        LOG_ERROR("chat_store_get_private_history_by_index: 无效的参数");
        return -1;
    }
    
    // 确保 uid1 < uid2（统一文件路径）
    if (uid1 > uid2) {
        uint64_t tmp = uid1;
        uid1 = uid2;
        uid2 = tmp;
    }
    
    char file_path[256];
    config_get_chat_private_file_path(file_path, sizeof(file_path), uid1, uid2);
    
    FILE *fp = fopen(file_path, "rb");
    if (!fp) {
        // 文件不存在，返回空列表
        PrivateChatMessageList *result = malloc(sizeof(PrivateChatMessageList));
        if (!result) {
            return -1;
        }
        result->message_count = 0;
        result->messages = NULL;
        *list = result;
        return 0;
    }
    
    // 获取文件大小
    fseek(fp, 0, SEEK_END);
    long file_size = ftell(fp);
    
    if (file_size == 0 || file_size % PRIVATE_MSG_RECORD_SIZE != 0) {
        fclose(fp);
        PrivateChatMessageList *result = malloc(sizeof(PrivateChatMessageList));
        if (!result) {
            return -1;
        }
        result->message_count = 0;
        result->messages = NULL;
        *list = result;
        return 0;
    }
    
    // 通过文件大小计算总消息数
    uint64_t total_count = (uint64_t)file_size / PRIVATE_MSG_RECORD_SIZE;
    
    // 检查索引是否有效
    if (start_index >= total_count) {
        fclose(fp);
        PrivateChatMessageList *result = malloc(sizeof(PrivateChatMessageList));
        if (!result) {
            return -1;
        }
        result->message_count = 0;
        result->messages = NULL;
        *list = result;
        return 0;
    }
    
    // 计算实际要读取的消息数量
    uint64_t actual_limit = ((uint64_t)limit < (total_count - start_index)) ? (uint64_t)limit : (total_count - start_index);
    
    // 分配结果结构体
    PrivateChatMessageList *result = malloc(sizeof(PrivateChatMessageList));
    if (!result) {
        fclose(fp);
        LOG_ERROR("chat_store_get_private_history_by_index: 分配结果结构体内存失败");
        return -1;
    }
    
    // 分配消息数组（结构体数组，不是指针数组）
    result->messages = malloc(sizeof(PrivateChatMessage) * actual_limit);
    if (!result->messages) {
        free(result);
        fclose(fp);
        LOG_ERROR("chat_store_get_private_history_by_index: 分配消息数组内存失败");
        return -1;
    }
    
    result->message_count = (uint32_t)actual_limit;
    
    // 从 start_index 开始读取消息（按时间正序，索引从小到大）
    for (uint64_t i = 0; i < actual_limit; i++) {
        uint64_t msg_index = start_index + i;
        
        // 计算offset
        off_t offset = (off_t)msg_index * PRIVATE_MSG_RECORD_SIZE;
        
        // 定位到该记录
        if (fseek(fp, offset, SEEK_SET) != 0) {
            free(result->messages);
            free(result);
            fclose(fp);
            return -1;
        }
        
        // 直接读取到数组中
        if (fread(&result->messages[i], PRIVATE_MSG_RECORD_SIZE, 1, fp) != 1) {
            free(result->messages);
            free(result);
            fclose(fp);
            return -1;
        }
        
        // 确保消息字符串正确终止（防止乱码）
        result->messages[i].message[PRIVATE_MSG_MESSAGE_SIZE - 1] = '\0';
    }
    
    fclose(fp);
    
    // 返回结果
    *list = result;
    
    return 0;
}

// 释放消息列表
void chat_store_free_message_list(PrivateChatMessageList *list) {
    if (!list) {
        return;
    }
    
    if (list->messages) {
        free(list->messages);
    }
    
    free(list);
}

// 获取指定时间之前的N条消息（更早的消息）
// 注意：此函数通过遍历实现，性能不如索引方式，建议使用索引分页
int chat_store_get_private_history_before(uint64_t uid1, uint64_t uid2,
                                   uint64_t before_timestamp,
                                   int limit,
                                   PrivateChatMessageList **list) {
    if (uid1 == 0 || uid2 == 0 || before_timestamp == 0 || limit <= 0 || !list) {
        LOG_ERROR("chat_store_get_private_history_before: 无效的参数");
        return -1;
    }
    
    // 确保 uid1 < uid2（统一文件路径）
    if (uid1 > uid2) {
        uint64_t tmp = uid1;
        uid1 = uid2;
        uid2 = tmp;
    }
    
    char file_path[256];
    config_get_chat_private_file_path(file_path, sizeof(file_path), uid1, uid2);
    
    FILE *fp = fopen(file_path, "rb");
    if (!fp) {
        PrivateChatMessageList *result = malloc(sizeof(PrivateChatMessageList));
        if (!result) {
            return -1;
        }
        result->message_count = 0;
        result->messages = NULL;
        *list = result;
        return 0;
    }
    
    // 获取文件大小
    fseek(fp, 0, SEEK_END);
    long file_size = ftell(fp);
    
    if (file_size == 0 || file_size % PRIVATE_MSG_RECORD_SIZE != 0) {
        fclose(fp);
        PrivateChatMessageList *result = malloc(sizeof(PrivateChatMessageList));
        if (!result) {
            return -1;
        }
        result->message_count = 0;
        result->messages = NULL;
        *list = result;
        return 0;
    }
    
    // 通过文件大小计算总消息数
    uint64_t total_count = (uint64_t)file_size / PRIVATE_MSG_RECORD_SIZE;
    
    // 临时数组收集符合条件的消息（使用结构体数组）
    PrivateChatMessage *temp_messages = NULL;
    int temp_count = 0;
    int temp_capacity = limit * 2;  // 分配足够的空间
    
    temp_messages = malloc(sizeof(PrivateChatMessage) * temp_capacity);
    if (!temp_messages) {
        fclose(fp);
        return -1;
    }
    
    // 从最新到最旧遍历所有消息（索引从大到小）
    for (uint64_t i = total_count; i > 0; i--) {
        uint64_t msg_index = i - 1;  // 从最新开始
        
        // 计算offset
        off_t offset = (off_t)msg_index * PRIVATE_MSG_RECORD_SIZE;
        
        // 定位到该记录
        if (fseek(fp, offset, SEEK_SET) != 0) {
            break;
        }
        
        // 读取消息
        PrivateChatMessage msg;
        if (fread(&msg, PRIVATE_MSG_RECORD_SIZE, 1, fp) != 1) {
            break;
        }
        
        // 确保消息字符串正确终止（防止乱码）
        msg.message[PRIVATE_MSG_MESSAGE_SIZE - 1] = '\0';
        
        // 检查时间戳
        if (msg.timestamp < before_timestamp) {
            temp_messages[temp_count++] = msg;
            
            // 如果已经收集了足够多的消息，可以提前退出
            if (temp_count >= limit) {
                break;
            }
        }
    }
    
    fclose(fp);
    
    if (temp_count == 0) {
        free(temp_messages);
        PrivateChatMessageList *result = malloc(sizeof(PrivateChatMessageList));
        if (!result) {
            return -1;
        }
        result->message_count = 0;
        result->messages = NULL;
        *list = result;
        return 0;
    }
    
    // 按时间戳排序（旧消息在前）
    for (int i = 0; i < temp_count - 1; i++) {
        for (int j = i + 1; j < temp_count; j++) {
            if (temp_messages[i].timestamp > temp_messages[j].timestamp) {
                PrivateChatMessage tmp = temp_messages[i];
                temp_messages[i] = temp_messages[j];
                temp_messages[j] = tmp;
            }
        }
    }
    
    // 取前 limit 条（最旧的）
    int result_count = (temp_count < limit) ? temp_count : limit;
    
    // 分配结果结构体
    PrivateChatMessageList *result = malloc(sizeof(PrivateChatMessageList));
    if (!result) {
        free(temp_messages);
        return -1;
    }
    
    // 分配结果数组
    result->messages = malloc(sizeof(PrivateChatMessage) * result_count);
    if (!result->messages) {
        free(result);
        free(temp_messages);
        return -1;
    }
    
    result->message_count = (uint32_t)result_count;
    
    // 复制前N条
    for (int i = 0; i < result_count; i++) {
        result->messages[i] = temp_messages[i];
    }
    
    free(temp_messages);
    
    *list = result;
    
    return 0;
}

// 明确就是uid1写给uid2
int chat_store_write_private_message(uint64_t uid1, uint64_t uid2,
                                    uint64_t timestamp,
                                    const char *message,
                                    size_t msg_len) {
    if (uid1 == 0 || uid2 == 0 || message == NULL || msg_len == 0) {
        LOG_ERROR("function:chat_store_write_private_message reason:无效的参数");
        return -1;
    }

    if (ensure_chat_dir("private") != 0) {
        return -1;
    }

    char file_path[256];
    config_get_chat_private_file_path(file_path, sizeof(file_path), uid1, uid2);

    // 打开文件（O_APPEND模式，自动定位到文件末尾）
    int fd = open(file_path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) {
        LOG_ERROR("打开聊天文件失败: %s, error: %s", file_path, strerror(errno));
        return -1;
    }
    // 获取排他锁（阻塞直到获得锁，保证同一文件的写入串行化）
    if (flock(fd, LOCK_EX) != 0) {
        LOG_ERROR("获取文件锁失败: %s, error: %s", file_path, strerror(errno));
        close(fd);
        return -1;
    }

    // 构建固定长度的消息记录
    PrivateChatMessage record = {0};
    record.timestamp = timestamp;
    record.from_uid = uid1;
    record.to_uid = uid2;
    
    // 处理消息内容：如果超过200字节，截断为197字节+"..."
    if (msg_len > PRIVATE_MSG_MESSAGE_SIZE) {
        // 截断：前197字节+"..."（3字节）= 200字节
        memcpy(record.message, message, 197);
        memcpy(record.message + 197, "...", 3);
        LOG_DEBUG("消息超过200字节，已截断: 原始长度=%zu", msg_len);
    } else {
        // 复制完整消息，剩余部分自动为0（已初始化）
        memcpy(record.message, message, msg_len);
        // 确保字符串结尾（在消息末尾之后添加null terminator）
        if (msg_len < PRIVATE_MSG_MESSAGE_SIZE) {
            record.message[msg_len] = '\0';
        } else {
            // 如果消息正好是200字节，最后一个字节必须是\0
            record.message[PRIVATE_MSG_MESSAGE_SIZE - 1] = '\0';
        }
    }

    // 写入固定长度的记录（224字节）
    ssize_t n = write(fd, &record, PRIVATE_MSG_RECORD_SIZE);
    if (n != PRIVATE_MSG_RECORD_SIZE) {
        LOG_ERROR("写入聊天消息失败: %s, error: %s", file_path, strerror(errno));
        flock(fd, LOCK_UN);
        close(fd);
        return -1;
    }

    // 确保数据写入磁盘
    if (fsync(fd) != 0) {
        LOG_ERROR("fsync失败: %s, error: %s", file_path, strerror(errno));
        // 继续执行，不返回错误（数据已经写入内核缓冲区）
    }

    // 释放锁并关闭文件
    flock(fd, LOCK_UN);
    close(fd);

    LOG_DEBUG("聊天消息写入成功: %s, from=%lu, to=%lu, len=%zu",
              file_path, uid1, uid2, msg_len);
    return 0;
}

// 房间的存储逻辑
int chat_store_write_room_message(uint64_t room_id, uint64_t uid,
                                  uint64_t timestamp,
                                  const char *message,
                                  size_t msg_len) {
    if (uid == 0 || message == NULL || msg_len == 0 || room_id == 0) {
        LOG_ERROR("房间消息错误");
        return -1;
    }
    if (ensure_chat_dir("room") != 0) {
        return -1;
    }
    char file_path[256];
    config_get_chat_room_file_path(file_path, sizeof(file_path), room_id);
    // 打开文件（O_APPEND模式，自动定位到文件末尾）
    int fd = open(file_path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) {
        LOG_ERROR("打开聊天文件失败: %s, error: %s", file_path, strerror(errno));
        return -1;
    }
    // 获取排他锁（阻塞直到获得锁，保证同一文件的写入串行化）
    if (flock(fd, LOCK_EX) != 0) {
        LOG_ERROR("获取文件锁失败: %s, error: %s", file_path, strerror(errno));
        close(fd);
        return -1;
    }

    // 构建固定长度的消息记录
    RoomChatMessage record = {0};
    record.timestamp = timestamp;
    record.uid = uid;
    
    // 处理消息内容：如果超过200字节，截断为197字节+"..."
    if (msg_len > ROOM_MSG_MESSAGE_SIZE) {
        // 截断：前197字节+"..."（3字节）= 200字节
        memcpy(record.message, message, 197);
        memcpy(record.message + 197, "...", 3);
        LOG_DEBUG("消息超过200字节，已截断: 原始长度=%zu", msg_len);
    } else {
        // 复制完整消息，剩余部分自动为0（已初始化）
        memcpy(record.message, message, msg_len);
        // 确保字符串结尾（在消息末尾之后添加null terminator）
        if (msg_len < ROOM_MSG_MESSAGE_SIZE) {
            record.message[msg_len] = '\0';
        } else {
            // 如果消息正好是200字节，最后一个字节必须是\0
            record.message[ROOM_MSG_MESSAGE_SIZE - 1] = '\0';
        }
    }

    // 写入固定长度的记录（216字节）
    ssize_t n = write(fd, &record, ROOM_MSG_RECORD_SIZE);
    if (n != ROOM_MSG_RECORD_SIZE) {
        LOG_ERROR("写入聊天消息失败: %s, error: %s", file_path, strerror(errno));
        flock(fd, LOCK_UN);
        close(fd);
        return -1;
    }

    // 确保数据写入磁盘
    if (fsync(fd) != 0) {
        LOG_ERROR("fsync失败: %s, error: %s", file_path, strerror(errno));
        // 继续执行，不返回错误（数据已经写入内核缓冲区）
    }

    // 释放锁并关闭文件
    flock(fd, LOCK_UN);
    close(fd);

    LOG_DEBUG("聊天消息写入成功: %s, room=%lu, uid=%lu, len=%zu",
              file_path, room_id, uid, msg_len);
    return 0;
}
