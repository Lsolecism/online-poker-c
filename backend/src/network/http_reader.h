//
// Created by yiyu on 2025/12/16.
//
/*
功能：

    http_reader：非阻塞HTTP请求读取器

    从buffer中读取完整的HTTP请求

    支持分片接收（TCP流式特性）

    与http_handler配合使用（http_reader提取完整请求字符串，http_handler解析）
 */

#ifndef PUKER_HTTP_READER_H
#define PUKER_HTTP_READER_H

#include "buffer.h"
#include <stddef.h>
#include <stdbool.h>

// HTTP读取状态
typedef enum {
    HTTP_READER_INCOMPLETE,    // 请求不完整，需要继续读取
    HTTP_READER_COMPLETE,      // 请求完整，可以解析
    HTTP_READER_ERROR,         // 读取错误
    HTTP_READER_TOO_LARGE      // 请求过大
} HttpReaderStatus;

// HTTP读取器结构（用于跟踪读取状态）
typedef struct {
    size_t expected_body_len;  // 期望的请求体长度（从Content-Length解析）
    bool header_complete;      // 头部是否已完整读取
} HttpReader;

// 初始化HTTP读取器
// reader: 读取器指针（需要调用者分配）
void http_reader_init(HttpReader *reader);

// 重置HTTP读取器状态（处理完一个请求后调用）
// reader: 读取器指针
void http_reader_reset(HttpReader *reader);

// 从buffer中尝试提取完整的HTTP请求
// reader: 读取器指针
// buffer: 输入缓冲区（包含从socket读取的原始数据）
// request_str: 输出参数，完整HTTP请求字符串（调用者需要free）
// request_len: 输出参数，请求字符串长度
// 返回HttpReaderStatus状态
HttpReaderStatus http_reader_try_extract(HttpReader *reader, 
                                         const Buffer *buffer,
                                         char **request_str, 
                                         size_t *request_len);

// 从buffer中提取HTTP请求（如果完整），并从buffer中移除已提取的数据
// reader: 读取器指针
// buffer: 输入输出缓冲区（会修改buffer，移除已提取的数据）
// request_str: 输出参数，完整HTTP请求字符串（调用者需要free）
// request_len: 输出参数，请求字符串长度
// 返回HttpReaderStatus状态
HttpReaderStatus http_reader_extract_and_consume(HttpReader *reader,
                                                   Buffer *buffer,
                                                   char **request_str,
                                                   size_t *request_len);

// 获取状态描述字符串（用于调试）
const char* http_reader_status_to_string(HttpReaderStatus status);

#endif //PUKER_HTTP_READER_H
