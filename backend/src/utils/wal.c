//
// Created by yiyu on 2025/12/16.
//
//
// WAL (Write-Ahead Logging) 数据恢复系统实现
//
#include "wal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include <dirent.h>
#include <pthread.h>
#include <stdbool.h>

#include "log.h"
#include "config.h"

// WAL文件头部（用于验证文件完整性）
#define WAL_MAGIC 0x57414C4C  // "WALL"
#define WAL_VERSION 1

typedef struct {
    uint32_t magic;              // 魔数
    uint32_t version;            // 版本号
    uint64_t start_sequence;     // 文件起始序列号
} WalFileHeader;

// WAL系统全局状态
static struct {
    FILE *wal_file;              // 当前WAL文件句柄
    char wal_file_path[512];     // 当前WAL文件路径
    uint64_t current_sequence;   // 当前序列号
    WalConfig config;            // 配置
    pthread_mutex_t mutex;       // 互斥锁（线程安全）
    size_t current_file_size;    // 当前文件大小
    bool initialized;            // 是否已初始化
} g_wal = {
    .wal_file = NULL,
    .wal_file_path = {0},
    .current_sequence = 0,
    .config = {0},
    .mutex = PTHREAD_MUTEX_INITIALIZER,
    .current_file_size = 0,
    .initialized = false
};

// 获取操作类型字符串
const char* wal_op_type_to_string(WalOpType op_type) {
    switch (op_type) {
        case WAL_OP_CREATE_USER: return "CREATE_USER";
        case WAL_OP_UPDATE_USER: return "UPDATE_USER";
        case WAL_OP_DELETE_USER: return "DELETE_USER";

        case WAL_OP_REMOVE_FRIEND: return "REMOVE_FRIEND";
        case WAL_OP_ADD_FRIEND: return "ADD_FRIEND";
        case WAL_OP_UPDATE_FRIEND: return "UPDATE_FRIEND";

        case WAL_OP_SEND_CHAT_PRIVATE: return "SEND_CHAT_PRIVATE";
        case WAL_OP_CHECKPOINT: return "CHECKPOINT";
        default: return "UNKNOWN";
    }
}

// 检查并创建WAL目录
static int ensure_wal_dir(const char *dir) {
    struct stat st;
    if (stat(dir, &st) != 0) {
        if (mkdir(dir, 0755) != 0) {
            fprintf(stderr, "Failed to create WAL directory: %s, error: %s\n", dir, strerror(errno));
            LOG_ERROR("Failed to create WAL directory: %s, error: %s\n", dir, strerror(errno));
            return -1;
        }
    } else if (!S_ISDIR(st.st_mode)) {
        fprintf(stderr, "WAL path is not a directory: %s\n", dir);
        LOG_ERROR("WAL path is not a directory: %s\n",dir);
        return -1;
    }
    return 0;
}

// 生成WAL文件名（带序列号）
static void generate_wal_filename(char *buffer, size_t size, const char *dir, const char *prefix, uint64_t sequence) {
    snprintf(buffer, size, "%s/%s_%016lu.wal", dir, prefix, sequence);
}

// 查找最新的WAL文件，并获取最后一个序列号
static uint64_t find_latest_sequence(const char *dir, const char *prefix) {
    DIR *dp = opendir(dir);
    if (!dp) {
        return 0;
    }

    uint64_t max_sequence = 0;
    struct dirent *entry;
    size_t prefix_len = strlen(prefix);

    while ((entry = readdir(dp)) != NULL) {
        // 检查文件名格式：prefix_sequence.wal
        if (strncmp(entry->d_name, prefix, prefix_len) == 0 &&
            entry->d_name[prefix_len] == '_' &&
            strstr(entry->d_name, ".wal") != NULL) {

            // 提取序列号
            char *seq_str = entry->d_name + prefix_len + 1;
            char *dot = strstr(seq_str, ".wal");
            if (dot) {
                *dot = '\0';
                uint64_t seq = strtoull(seq_str, NULL, 10);
                if (seq > max_sequence) {
                    max_sequence = seq;
                }
                *dot = '.';
            }
        }
    }

    closedir(dp);
    return max_sequence;
}

// 打开WAL文件（追加模式）
static int open_wal_file(void) {
    // 如果文件已经打开且未超过大小限制，直接返回
    if (g_wal.wal_file && g_wal.current_file_size < g_wal.config.max_file_size) {
        return 0;
    }

    // 需要创建新文件或文件已满
    if (g_wal.wal_file) {
        fclose(g_wal.wal_file);
        g_wal.wal_file = NULL;
        g_wal.current_file_size = 0;
    }

    // 生成新文件名
    generate_wal_filename(g_wal.wal_file_path, sizeof(g_wal.wal_file_path),
                         g_wal.config.wal_dir, g_wal.config.wal_prefix,
                         g_wal.current_sequence);

    // 检查文件是否存在
    bool file_exists = (access(g_wal.wal_file_path, F_OK) == 0);

    // 以追加模式打开（如果存在）或创建新文件
    g_wal.wal_file = fopen(g_wal.wal_file_path, file_exists ? "r+b" : "w+b");
    if (!g_wal.wal_file) {
        fprintf(stderr, "Failed to open WAL file: %s, error: %s\n",
               g_wal.wal_file_path, strerror(errno));
        return -1;
    }

    if (!file_exists) {
        // 新文件，写入文件头
        WalFileHeader header = {
            .magic = WAL_MAGIC,
            .version = WAL_VERSION,
            .start_sequence = g_wal.current_sequence
        };
        if (fwrite(&header, sizeof(header), 1, g_wal.wal_file) != 1) {
            fclose(g_wal.wal_file);
            g_wal.wal_file = NULL;
            return -1;
        }
        g_wal.current_file_size = sizeof(WalFileHeader);
    } else {
        // 已存在的文件，读取文件头并定位到末尾
        WalFileHeader header;
        if (fread(&header, sizeof(header), 1, g_wal.wal_file) != 1 ||
            header.magic != WAL_MAGIC) {
            fclose(g_wal.wal_file);
            g_wal.wal_file = NULL;
            return -1;
        }

        // 定位到文件末尾，读取最后几个条目以确定当前序列号
        fseek(g_wal.wal_file, 0, SEEK_END);
        g_wal.current_file_size = ftell(g_wal.wal_file);

        // 从文件末尾向前读取，找到最后一个条目
        if (g_wal.current_file_size > sizeof(WalFileHeader)) {
            // 简化的实现：假设需要从文件末尾读取最后一个条目
            // 完整实现应该更仔细地解析文件
            fseek(g_wal.wal_file, -(long)sizeof(WalEntry), SEEK_END);
            WalEntry entry;
            if (fread(&entry, sizeof(WalEntry), 1, g_wal.wal_file) == 1) {
                g_wal.current_sequence = entry.sequence;
            }
            fseek(g_wal.wal_file, 0, SEEK_END);
        }
    }

    return 0;
}

// 刷新WAL到磁盘
static int flush_wal_to_disk(void) {
    if (g_wal.wal_file) {
        if (fflush(g_wal.wal_file) != 0) {
            return -1;
        }
        if (fsync(fileno(g_wal.wal_file)) != 0) {
            return -1;
        }
    }
    return 0;
}

// WAL系统初始化
int wal_init(const WalConfig *config) {
    if (g_wal.initialized) {
        return 0;
    }

    pthread_mutex_lock(&g_wal.mutex);

    // 复制配置
    memcpy(&g_wal.config, config, sizeof(WalConfig));

    // 设置默认值
    if (g_wal.config.wal_dir == NULL) {
        g_wal.config.wal_dir = "../data/wal";
    }
    if (g_wal.config.wal_prefix == NULL) {
        g_wal.config.wal_prefix = "wal";
    }
    if (g_wal.config.max_file_size == 0) {
        g_wal.config.max_file_size = 100 * 1024 * 1024; // 默认100MB
    }
    if (g_wal.config.checkpoint_interval == 0) {
        g_wal.config.checkpoint_interval = 300; // 默认5分钟
    }

    // 创建WAL目录
    if (ensure_wal_dir(g_wal.config.wal_dir) != 0) {
        pthread_mutex_unlock(&g_wal.mutex);
        return -1;
    }

    // 查找最新的序列号
    uint64_t latest_seq = find_latest_sequence(g_wal.config.wal_dir, g_wal.config.wal_prefix);
    g_wal.current_sequence = latest_seq;

    // 打开WAL文件
    if (open_wal_file() != 0) {
        pthread_mutex_unlock(&g_wal.mutex);
        return -1;
    }

    g_wal.initialized = true;

    pthread_mutex_unlock(&g_wal.mutex);

    return 0;
}

// WAL系统清理
void wal_cleanup(void) {
    if (!g_wal.initialized) {
        return;
    }

    pthread_mutex_lock(&g_wal.mutex);

    if (g_wal.wal_file) {
        flush_wal_to_disk();
        fclose(g_wal.wal_file);
        g_wal.wal_file = NULL;
    }

    g_wal.initialized = false;

    pthread_mutex_unlock(&g_wal.mutex);
}

// 写WAL日志
uint64_t wal_write(WalOpType op_type, const char *data, size_t data_len) {
    if (!g_wal.initialized) {
        LOG_ERROR("g_wal.initialized失败了");
        return 0;
    }

    if (data == NULL) {
        data = "";
        data_len = 0;
    }

    pthread_mutex_lock(&g_wal.mutex);

    // 确保文件已打开
    if (open_wal_file() != 0) {
        pthread_mutex_unlock(&g_wal.mutex);
        LOG_ERROR("open_wal_file()失败了");
        return 0;
    }

    // 递增序列号
    g_wal.current_sequence++;

    // 构造日志条目
    size_t entry_size = sizeof(WalEntry) + data_len;
    WalEntry *entry = (WalEntry*)malloc(entry_size);
    if (!entry) {
        g_wal.current_sequence--; // 回滚序列号
        pthread_mutex_unlock(&g_wal.mutex);
        LOG_ERROR("entry失败了");
        return 0;
    }

    entry->sequence = g_wal.current_sequence;
    entry->timestamp = (uint64_t)time(NULL);
    entry->op_type = op_type;
    entry->data_len = data_len;
    if (data_len > 0) {
        memcpy(entry->data, data, data_len);
    }

    // 写入文件
    if (fwrite(entry, entry_size, 1, g_wal.wal_file) != 1) {
        free(entry);
        g_wal.current_sequence--; // 回滚序列号
        pthread_mutex_unlock(&g_wal.mutex);
        LOG_ERROR("写入失败了");
        return 0;
    }

    g_wal.current_file_size += entry_size;

    // WAL保证：立即刷新到磁盘
    if (flush_wal_to_disk() != 0) {
        free(entry);
        g_wal.current_sequence--; // 回滚序列号
        pthread_mutex_unlock(&g_wal.mutex);
        LOG_ERROR("flush失败了");
        return 0;
    }

    uint64_t seq = entry->sequence;
    free(entry);

    pthread_mutex_unlock(&g_wal.mutex);

    return seq;
}

// 读取WAL文件中的所有条目
static int read_wal_file(const char *filepath, WalReplayCallback callback, void *user_data, uint64_t from_sequence) {
    FILE *fp = fopen(filepath, "rb");
    if (!fp) {
        return -1;
    }

    // 读取文件头
    WalFileHeader header;
    if (fread(&header, sizeof(header), 1, fp) != 1 ||
        header.magic != WAL_MAGIC) {
        fclose(fp);
        return -1;
    }

    int count = 0;

    // 读取所有条目
    while (!feof(fp)) {
        // 读取条目头部（不包含data）
        WalEntry entry_header;
        if (fread(&entry_header, sizeof(WalEntry), 1, fp) != 1) {
            break;
        }

        // 检查序列号
        if (entry_header.sequence < from_sequence) {
            // 跳过数据部分
            if (fseek(fp, entry_header.data_len, SEEK_CUR) != 0) {
                break;
            }
            continue;
        }

        // 分配完整条目
        size_t entry_size = sizeof(WalEntry) + entry_header.data_len;
        WalEntry *entry = (WalEntry*)malloc(entry_size);
        if (!entry) {
            fclose(fp);
            return -1;
        }

        // 复制头部
        memcpy(entry, &entry_header, sizeof(WalEntry));

        // 读取数据
        if (entry_header.data_len > 0) {
            if (fread(entry->data, entry_header.data_len, 1, fp) != 1) {
                free(entry);
                break;
            }
        }

        // 调用回调
        if (callback(entry, user_data) != 0) {
            free(entry);
            fclose(fp);
            return -1;
        }

        free(entry);
        count++;
    }

    fclose(fp);
    return count;
}

// 重放WAL日志
int wal_replay(uint64_t from_sequence, WalReplayCallback callback, void *user_data) {
    if (!g_wal.initialized || !callback) {
        return -1;
    }

    pthread_mutex_lock(&g_wal.mutex);

    // 遍历WAL目录中的所有文件
    DIR *dp = opendir(g_wal.config.wal_dir);
    if (!dp) {
        pthread_mutex_unlock(&g_wal.mutex);
        return -1;
    }

    // 定义文件信息结构体类型
    typedef struct {
        char path[512];
        uint64_t start_seq;
    } WalFileInfo;
    
    // 收集所有WAL文件并按序列号排序
    WalFileInfo files[1000];
    int file_count = 0;
    
    struct dirent *entry;
    size_t prefix_len = strlen(g_wal.config.wal_prefix);
    
    while ((entry = readdir(dp)) != NULL && file_count < 1000) {
        if (strncmp(entry->d_name, g_wal.config.wal_prefix, prefix_len) == 0 &&
            strstr(entry->d_name, ".wal") != NULL) {
            
            snprintf(files[file_count].path, sizeof(files[file_count].path),
                    "%s/%s", g_wal.config.wal_dir, entry->d_name);
            
            // 提取序列号
            char *seq_str = entry->d_name + prefix_len + 1;
            char *dot = strstr(seq_str, ".wal");
            if (dot) {
                *dot = '\0';
                files[file_count].start_seq = strtoull(seq_str, NULL, 10);
                file_count++;
            }
        }
    }
    
    closedir(dp);
    
    // 按序列号排序文件
    for (int i = 0; i < file_count - 1; i++) {
        for (int j = i + 1; j < file_count; j++) {
            if (files[i].start_seq > files[j].start_seq) {
                WalFileInfo tmp = files[i];
                files[i] = files[j];
                files[j] = tmp;
            }
        }
    }

    // 按顺序读取文件并重放
    int total_count = 0;
    for (int i = 0; i < file_count; i++) {
        int count = read_wal_file(files[i].path, callback, user_data, from_sequence);
        if (count < 0) {
            pthread_mutex_unlock(&g_wal.mutex);
            return -1;
        }
        total_count += count;
    }

    pthread_mutex_unlock(&g_wal.mutex);

    return total_count;
}

// 获取当前序列号
uint64_t wal_get_current_sequence(void) {
    if (!g_wal.initialized) {
        return 0;
    }

    pthread_mutex_lock(&g_wal.mutex);
    uint64_t seq = g_wal.current_sequence;
    pthread_mutex_unlock(&g_wal.mutex);

    return seq;
}

// 创建checkpoint
int wal_create_checkpoint(uint64_t checkpoint_seq, const char *checkpoint_data) {
    if (!g_wal.initialized) {
        return -1;
    }

    // checkpoint作为一条特殊的WAL记录
    char data[512];
    if (checkpoint_data) {
        snprintf(data, sizeof(data), "{\"sequence\":%lu,\"info\":%s}",
                checkpoint_seq, checkpoint_data);
    } else {
        snprintf(data, sizeof(data), "{\"sequence\":%lu}", checkpoint_seq);
    }

    uint64_t seq = wal_write(WAL_OP_CHECKPOINT, data, strlen(data));
    return (seq > 0) ? 0 : -1;
}

// 查找checkpoint的回调函数
static int find_checkpoint_callback(const WalEntry *entry, void *user_data) {
    if (entry->op_type == WAL_OP_CHECKPOINT) {
        uint64_t *latest = (uint64_t*)user_data;
        // TODO简单解析JSON获取sequence（简化实现）
        // TODO完整实现应该使用JSON解析器
        if (entry->data_len > 0) {
            char *seq_str = strstr((char*)entry->data, "\"sequence\":");
            if (seq_str) {
                uint64_t seq = strtoull(seq_str + 11, NULL, 10);
                if (seq > *latest) {
                    *latest = seq;
                }
            }
        }
    }
    return 0;
}

// 查找最新的checkpoint序列号
uint64_t wal_find_latest_checkpoint(void) {
    if (!g_wal.initialized) {
        return 0;
    }

    uint64_t latest_checkpoint = 0;

    // 重放所有日志，找到最后一个checkpoint
    wal_replay(0, find_checkpoint_callback, &latest_checkpoint);

    return latest_checkpoint;
}

// 手动刷新WAL到磁盘
int wal_flush(void) {
    if (!g_wal.initialized) {
        return -1;
    }

    pthread_mutex_lock(&g_wal.mutex);
    int ret = flush_wal_to_disk();
    pthread_mutex_unlock(&g_wal.mutex);

    return ret;
}

