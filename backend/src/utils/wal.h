//
// Created by yiyu on 2025/12/16.
//

#ifndef PUKER_WAL_H
#define PUKER_WAL_H
#include <stdint.h>
#include <stddef.h>

// WAL操作类型 所有的写操作。
typedef enum {
    WAL_OP_CREATE_USER,           // 创建用户
    WAL_OP_UPDATE_USER,           // 更新用户信息
    WAL_OP_DELETE_USER,           // 删除用户

    WAL_OP_ADD_FRIEND,            // 添加好友
    WAL_OP_UPDATE_FRIEND,         // 更新好友信息
    WAL_OP_REMOVE_FRIEND,         // 删除好友

    WAL_OP_SEND_CHAT_PRIVATE,     // 发送私聊消息

    WAL_OP_CHECKPOINT             // Checkpoint标记
} WalOpType;

// WAL日志条目结构
typedef struct {
    uint64_t sequence;            // 序列号（递增，用于排序）
    uint64_t timestamp;           // 时间戳（秒）
    WalOpType op_type;            // 操作类型
    uint32_t data_len;            // 数据长度
    char data[];                  // 操作数据（JSON格式，可变长度）
} WalEntry;

// WAL配置
typedef struct {
    const char *wal_dir;          // WAL日志目录
    const char *wal_prefix;       // WAL文件前缀
    size_t max_file_size;         // 单个WAL文件最大大小
    uint64_t checkpoint_interval; // Checkpoint间隔（秒）
} WalConfig;

// 日志重放回调函数类型
// 返回0表示成功，非0表示失败
typedef int (*WalReplayCallback)(const WalEntry *entry, void *user_data);

// WAL系统初始化
int wal_init(const WalConfig *config);

// WAL系统清理
void wal_cleanup(void);

// 写WAL日志（带fsync保证）
// data: JSON格式的操作数据
// 返回序列号，失败返回0
uint64_t wal_write(WalOpType op_type, const char *data, size_t data_len);

// 读取并重放WAL日志
// from_sequence: 从哪个序列号开始重放（0表示从头开始）
// callback: 重放回调函数
// user_data: 传递给callback的用户数据
// 返回成功重放的条目数，失败返回-1
int wal_replay(uint64_t from_sequence, WalReplayCallback callback, void *user_data);

// 获取当前序列号
uint64_t wal_get_current_sequence(void);

// 创建checkpoint
// checkpoint_seq: checkpoint对应的序列号（会写入WAL）
// checkpoint_data: checkpoint数据描述（JSON格式）
int wal_create_checkpoint(uint64_t checkpoint_seq, const char *checkpoint_data);

// 查找最新的checkpoint序列号
// 返回checkpoint序列号，如果没有checkpoint返回0
uint64_t wal_find_latest_checkpoint(void);

// 手动刷新WAL到磁盘
int wal_flush(void);

// 获取操作类型字符串（用于调试）
const char* wal_op_type_to_string(WalOpType op_type);

#endif //PUKER_WAL_H