//
// Created by yiyu on 2025/12/16.
//

#include "log.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include <pthread.h>

// 日志系统全局状态（仅控制台输出）
static struct {
    LogConfig config;             // 配置
    pthread_mutex_t mutex;        // 互斥锁（线程安全）
    bool initialized;             // 是否已初始化
} g_log = {
    .config = {0},
    .mutex = PTHREAD_MUTEX_INITIALIZER,
    .initialized = false
};

// 获取日志级别字符串
const char* log_level_to_string(LogLevel level) {
    switch (level) {
        case LOG_LEVEL_DEBUG: return "DEBUG";
        case LOG_LEVEL_INFO:  return "INFO";
        case LOG_LEVEL_WARN:  return "WARN";
        case LOG_LEVEL_ERROR: return "ERROR";
        case LOG_LEVEL_FATAL: return "FATAL";
        default: return "UNKNOWN";
    }
}

// 获取当前时间字符串
static void get_time_string(char *buffer, size_t size) {
    time_t now = time(NULL);
    struct tm *tm_info = localtime(&now);
    strftime(buffer, size, "%Y-%m-%d %H:%M:%S", tm_info);
}

// 初始化日志系统（仅控制台输出）
int log_init(const LogConfig *config) {
    if (g_log.initialized) {
        return 0; // 已经初始化
    }
    
    pthread_mutex_lock(&g_log.mutex);
    
    // 设置默认配置
    g_log.config.min_level = LOG_LEVEL_DEBUG;
    g_log.config.enable_console = true;
    
    // 如果提供了配置，使用用户配置
    if (config) {
        g_log.config.min_level = config->min_level;
        g_log.config.enable_console = config->enable_console;
    }
    
    g_log.initialized = true;
    
    pthread_mutex_unlock(&g_log.mutex);
    
    // 输出启动日志
    LOG_INFO("Log system initialized 喵喵喵日志系统启动成功");
    
    return 0;
}

// 清理日志系统
void log_cleanup(void) {
    if (!g_log.initialized) {
        return;
    }
    
    pthread_mutex_lock(&g_log.mutex);
    
    LOG_INFO("Log system shutting down");
    
    g_log.initialized = false;
    
    pthread_mutex_unlock(&g_log.mutex);
}

// 写日志（仅输出到控制台）
void log_write(LogLevel level, const char *file, int line, const char *func, const char *format, ...) {
    // 如果未初始化，直接输出到stderr
    if (!g_log.initialized) {
        va_list args;
        va_start(args, format);
        fprintf(stderr, "[UNINIT] ");
        vfprintf(stderr, format, args);
        va_end(args);
        fprintf(stderr, "\n");
        return;
    }
    
    // 检查日志级别
    if (level < g_log.config.min_level) {
        return;
    }
    
    // 如果禁用了控制台输出，直接返回
    if (!g_log.config.enable_console) {
        return;
    }
    
    pthread_mutex_lock(&g_log.mutex);
    
    // 格式化时间
    char time_str[64];
    get_time_string(time_str, sizeof(time_str));
    
    // 提取文件名（去掉路径）
    const char *filename = strrchr(file, '/');
    if (!filename) {
        filename = strrchr(file, '\\');
    }
    filename = filename ? filename + 1 : file;
    
    // 输出到控制台（stdout用于INFO/DEBUG，stderr用于WARN/ERROR/FATAL）
    FILE *output = (level >= LOG_LEVEL_WARN) ? stderr : stdout;
    
    // 写入日志头
    fprintf(output, "[%s] [%s] [%s:%d:%s] ",
            time_str,
            log_level_to_string(level),
            filename, line, func);
    
    // 写入日志内容
    va_list args;
    va_start(args, format);
    vfprintf(output, format, args);
    va_end(args);
    
    // 写入换行
    fprintf(output, "\n");
    
    pthread_mutex_unlock(&g_log.mutex);
}
