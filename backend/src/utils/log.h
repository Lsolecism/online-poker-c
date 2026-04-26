//
// Created by yiyu on 2025/12/16.
//

#ifndef PUKER_LOG_H
#define PUKER_LOG_H

#include <stdbool.h>

// 日志级别
typedef enum {
    LOG_LEVEL_DEBUG = 0,
    LOG_LEVEL_INFO,
    LOG_LEVEL_WARN,
    LOG_LEVEL_ERROR,
    LOG_LEVEL_FATAL
} LogLevel;

// 日志配置（仅控制台输出）
typedef struct {
    LogLevel min_level;           // 最小日志级别（低于此级别的日志不输出）
    bool enable_console;          // 是否输出到控制台（默认true）
} LogConfig;

// 日志系统初始化
// config可以为NULL，使用默认配置（输出所有级别到控制台）
int log_init(const LogConfig *config);

// 日志系统清理
void log_cleanup(void);

// 写日志（仅输出到控制台）
void log_write(LogLevel level, const char *file, int line, const char *func, const char *format, ...);

// 便捷宏定义
#define LOG_DEBUG(...) log_write(LOG_LEVEL_DEBUG, __FILE__, __LINE__, __FUNCTION__, __VA_ARGS__)
#define LOG_INFO(...)  log_write(LOG_LEVEL_INFO,  __FILE__, __LINE__, __FUNCTION__, __VA_ARGS__)
#define LOG_WARN(...)  log_write(LOG_LEVEL_WARN,  __FILE__, __LINE__, __FUNCTION__, __VA_ARGS__)
#define LOG_ERROR(...) log_write(LOG_LEVEL_ERROR, __FILE__, __LINE__, __FUNCTION__, __VA_ARGS__)
#define LOG_FATAL(...) log_write(LOG_LEVEL_FATAL, __FILE__, __LINE__, __FUNCTION__, __VA_ARGS__)

// 获取日志级别字符串
const char* log_level_to_string(LogLevel level);

#endif //PUKER_LOG_H
