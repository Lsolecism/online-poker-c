#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>

#include "core/server.h"
#include "core/thread_pool.h"
#include "utils/log.h"
#include "utils/wal.h"
#include "utils/wal_recovery.h"
#include "utils/config.h"
#include "storage/user_store.h"
#include "storage/room_store.h"
#include "storage/room_message_store.h"

static Server g_server;

// 存储线程池（用于异步写入用户数据）
ThreadPool *g_storage_thread_pool = NULL;

// 信号处理函数（用于优雅关闭）
void signal_handler(int sig) {
    if (sig == SIGINT || sig == SIGTERM) {
        LOG_INFO("收到停止信号，正在关闭服务器...");
        server_stop(&g_server);
    }
}

// 打印使用帮助
static void print_usage(const char *program_name) {
    printf("用法: %s [选项]\n", program_name);
    printf("\n选项:\n");
    printf("  --recover, -r      强制执行 WAL 恢复（即使检测到正常关闭）\n");
    printf("  --no-recover, -n   跳过 WAL 恢复（即使检测到可能崩溃）\n");
    printf("  --help, -h         显示此帮助信息\n");
    printf("\n默认行为：自动检测是否需要恢复\n");
    printf("  - 如果检测到正常关闭，跳过恢复\n");
    printf("  - 如果检测到可能崩溃，自动执行恢复\n");
}

int main(int argc, char *argv[]) {
    // 解析命令行参数
    bool force_recover = false;
    bool skip_recover = false;
    
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--recover") == 0 || strcmp(argv[i], "-r") == 0) {
            force_recover = true;
        } else if (strcmp(argv[i], "--no-recover") == 0 || strcmp(argv[i], "-n") == 0) {
            skip_recover = true;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        } else {
            fprintf(stderr, "未知参数: %s\n", argv[i]);
            fprintf(stderr, "使用 --help 查看帮助信息\n");
            return 1;
        }
    }
    
    // 配置日志系统
    LogConfig log_config = {
        .min_level = LOG_LEVEL_DEBUG,
        .enable_console = true,
    };

    if (log_init(&log_config) != 0) {
        fprintf(stderr, "初始化日志系统失败\n");
        return 1;
    }

    // 初始化WAL系统
    WalConfig wal_config = {
        .wal_dir = CONFIG_WAL_DIR,
        .wal_prefix = CONFIG_WAL_PREFIX,
        .max_file_size = CONFIG_WAL_MAX_FILE_SIZE,
        .checkpoint_interval = CONFIG_WAL_CHECKPOINT_INTERVAL
    };
    
    if (wal_init(&wal_config) != 0) {
        LOG_ERROR("初始化WAL系统失败");
        log_cleanup();
        return 1;
    }
    LOG_INFO("WAL系统初始化成功，目录: %s", wal_config.wal_dir);

    // 初始化用户存储系统（恢复需要用到这些功能）
    // 1. 初始化UID生成器（从文件恢复）
    if (user_store_uid_init() != 0) {
        LOG_ERROR("初始化UID生成器失败");
        wal_cleanup();
        log_cleanup();
        return 1;
    }
    LOG_INFO("UID生成器初始化成功");

    // 2. 初始化用户缓存
    if (user_store_cache_init() != 0) {
        LOG_ERROR("初始化用户缓存失败");
        wal_cleanup();
        log_cleanup();
        return 1;
    }
    LOG_INFO("用户缓存初始化成功");

    // 3. 初始化email->uid索引
    if (user_store_index_init() != 0) {
        LOG_ERROR("初始化email索引失败");
        wal_cleanup();
        log_cleanup();
        return 1;
    }
    LOG_INFO("Email索引初始化成功");

    // 初始化房间存储系统
    // 1. 初始化房间ID生成器（从文件恢复）
    if (room_store_uid_init() != 0) {
        LOG_ERROR("初始化房间ID生成器失败");
        wal_cleanup();
        log_cleanup();
        return 1;
    }
    LOG_INFO("房间ID生成器初始化成功");

    // 2. 初始化房间存储系统
    if (room_store_init() != 0) {
        LOG_ERROR("初始化房间存储系统失败");
        wal_cleanup();
        log_cleanup();
        return 1;
    }
    LOG_INFO("房间存储系统初始化成功");

    // 3. 初始化房间消息存储系统
    if (room_message_store_init() != 0) {
        LOG_ERROR("初始化房间消息存储系统失败");
        wal_cleanup();
        log_cleanup();
        return 1;
    }
    LOG_INFO("房间消息存储系统初始化成功");

    // 智能决定是否执行 WAL 恢复
    bool should_recover = false;
    if (force_recover) {
        should_recover = true;
        LOG_INFO("强制执行 WAL 恢复（命令行参数 --recover）");
    } else if (skip_recover) {
        should_recover = false;
        LOG_INFO("跳过 WAL 恢复（命令行参数 --no-recover）");
    } else {
        // 自动检测是否需要恢复
        should_recover = wal_need_recovery();
        if (should_recover) {
            LOG_INFO("检测到可能需要恢复，将执行 WAL 恢复");
        } else {
            LOG_INFO("检测到正常关闭，跳过 WAL 恢复");
        }
    }

    // 执行恢复（如果需要）
    if (should_recover) {
        LOG_INFO("开始执行 WAL 恢复...");
        int recovery_count = wal_recovery_execute();
        if (recovery_count < 0) {
            LOG_ERROR("WAL 恢复失败，但继续启动服务器");
        } else if (recovery_count > 0) {
            LOG_INFO("WAL 恢复完成，恢复了 %d 条操作", recovery_count);
        } else {
            LOG_INFO("WAL 恢复完成，没有需要恢复的操作");
        }
    }

    // 配置服务器
    ServerConfig config = {
        .host = NULL,  // NULL表示监听所有地址 (0.0.0.0)
        .port = CONFIG_SERVER_PORT,
        .max_connections = CONFIG_SERVER_MAX_CONNECTIONS,
        .epoll_max_events = CONFIG_SERVER_EPOLL_MAX_EVENTS,
        .use_et_mode = false,  // 使用水平触发模式（LT）
        .thread_pool_size = CONFIG_SERVER_THREAD_POOL_SIZE,
        .connection_timeout = CONFIG_SERVER_CONNECTION_TIMEOUT
    };
    

    // 注册信号处理
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    // 初始化存储线程池（用于异步写入用户数据）
    g_storage_thread_pool = thread_pool_create(CONFIG_SERVER_STORAGE_THREAD_POOL_SIZE);
    if (!g_storage_thread_pool) {
        LOG_ERROR("创建存储线程池失败");
        wal_cleanup();
        log_cleanup();
        return 1;
    }

    // 初始化服务器
    if (server_init(&g_server, &config) != 0) {
        LOG_ERROR("服务器初始化失败");
        thread_pool_destroy(g_storage_thread_pool);
        wal_cleanup();
        log_cleanup();
        return 1;
    }

    LOG_INFO("========================================");
    LOG_INFO("HTTP服务器启动成功");
    LOG_INFO("监听地址: 0.0.0.0:%d", config.port);
    LOG_INFO("最大连接数: %d", config.max_connections);
    LOG_INFO("Epoll模式: %s", config.use_et_mode ? "ET" : "LT");
    LOG_INFO("线程池大小: %d", config.thread_pool_size);
    LOG_INFO("存储线程池: 已启动");
    LOG_INFO("按 Ctrl+C 停止服务器");
    LOG_INFO("========================================");

    // 运行服务器（阻塞）
    int ret = server_run(&g_server);

    // 清理资源
    server_destroy(&g_server);
    if (g_storage_thread_pool) {
        thread_pool_destroy(g_storage_thread_pool);
        g_storage_thread_pool = NULL;
    }
    // 保存UID计数器
    user_store_uid_save();
    // 保存房间ID计数器
    room_store_uid_save();
    // 清理email索引
    user_store_index_cleanup();
    // 清理房间存储系统
    room_store_cleanup();
    // 清理房间消息存储系统
    room_message_store_cleanup();
    
    // 标记正常关闭（在 WAL cleanup 之前，确保序列号已更新）
    wal_mark_clean_shutdown();
    
    wal_cleanup();
    log_cleanup();

    LOG_INFO("服务器已关闭");
    return ret;
}