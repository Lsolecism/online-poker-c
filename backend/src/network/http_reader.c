//
// Created by yiyu on 2025/12/16.
//

#include "http_reader.h"
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include "../utils/log.h"

// HTTP请求最大大小（防止内存攻击）
#define HTTP_REQUEST_MAX_SIZE (1024 * 1024)  // 1MB

// HTTP头部结束标记
#define HTTP_HEADER_END_CRLF "\r\n\r\n"
#define HTTP_HEADER_END_LF "\n\n"

// 初始化HTTP读取器
void http_reader_init(HttpReader *reader) {
    if (!reader) return;
    reader->expected_body_len = 0;
    reader->header_complete = false;
}

// 重置HTTP读取器状态
void http_reader_reset(HttpReader *reader) {
    if (!reader) return;
    reader->expected_body_len = 0;
    reader->header_complete = false;
}

// 从字符串中解析Content-Length头部值
static int parse_content_length(const char *header_str, size_t header_len, size_t *content_length) {
    // 查找Content-Length头部
    const char *content_length_str = (const char*)memmem(header_str, header_len, "Content-Length:", 15);
    if (!content_length_str) {
        content_length_str = (const char*)memmem(header_str, header_len, "content-length:", 15);
    }
    
    if (!content_length_str) {
        *content_length = 0;
        return 0;  // 没有Content-Length头部，这是正常的（GET请求通常没有）
    }

    // 跳过"Content-Length:"字符串
    content_length_str += 15;
    
    // 跳过空格
    while (*content_length_str == ' ' || *content_length_str == '\t') {
        content_length_str++;
    }

    // 解析数字
    size_t len = 0;
    while (isdigit((unsigned char)*content_length_str)) {
        len = len * 10 + (*content_length_str - '0');
        content_length_str++;
        
        // 防止溢出
        if (len > HTTP_REQUEST_MAX_SIZE) {
            return -1;
        }
    }

    *content_length = len;
    return 0;
}

// 从buffer中尝试提取完整的HTTP请求
HttpReaderStatus http_reader_try_extract(HttpReader *reader,
                                         const Buffer *buffer,
                                         char **request_str,
                                         size_t *request_len) {
    if (!reader || !buffer || !request_str || !request_len) {
        return HTTP_READER_ERROR;
    }

    *request_str = NULL;
    *request_len = 0;

    size_t readable = buffer_readable_size(buffer);
    if (readable == 0) {
        return HTTP_READER_INCOMPLETE;
    }

    // 查找HTTP头部结束标记
    const char *header_end = buffer_find(buffer, HTTP_HEADER_END_CRLF);
    size_t header_end_len = 4;  // "\r\n\r\n"

    if (!header_end) {
        header_end = buffer_find(buffer, HTTP_HEADER_END_LF);
        header_end_len = 2;  // "\n\n"
    }

    if (!header_end) {
        // 头部还不完整
        // 检查是否超过最大限制（防止恶意请求）
        if (readable > HTTP_REQUEST_MAX_SIZE) {
            return HTTP_READER_TOO_LARGE;
        }
        return HTTP_READER_INCOMPLETE;
    }

    // 计算头部长度
    const char *buffer_start = buffer->data + buffer->read_pos;
    size_t header_len = header_end - buffer_start + header_end_len;

    // 检查是否超过最大限制
    if (header_len > HTTP_REQUEST_MAX_SIZE) {
        return HTTP_READER_TOO_LARGE;
    }

    // 解析Content-Length（需要完整头部才能解析）
    size_t content_length = 0;
    if (parse_content_length(buffer_start, header_len, &content_length) != 0) {
        return HTTP_READER_ERROR;
    }

    // 计算完整的HTTP请求长度
    size_t total_request_len = header_len + content_length;

    // 检查是否超过最大限制
    if (total_request_len > HTTP_REQUEST_MAX_SIZE) {
        return HTTP_READER_TOO_LARGE;
    }

    // 检查buffer中是否有完整的数据
    if (readable < total_request_len) {
        // 数据还不完整，需要继续读取
        reader->expected_body_len = content_length;
        reader->header_complete = true;
        return HTTP_READER_INCOMPLETE;
    }

    // 数据完整，提取请求
    *request_str = (char*)malloc(total_request_len + 1);
    if (!*request_str) {
        LOG_ERROR("http_reader_try_extract: 分配内存失败");
        return HTTP_READER_ERROR;
    }

    // 从buffer中读取完整请求
    size_t read = buffer_peek(buffer, *request_str, total_request_len);
    if (read != total_request_len) {
        free(*request_str);
        *request_str = NULL;
        return HTTP_READER_ERROR;
    }

    (*request_str)[total_request_len] = '\0';
    *request_len = total_request_len;

    return HTTP_READER_COMPLETE;
}

// 从buffer中提取HTTP请求（如果完整），并从buffer中移除已提取的数据
HttpReaderStatus http_reader_extract_and_consume(HttpReader *reader,
                                                   Buffer *buffer,
                                                   char **request_str,
                                                   size_t *request_len) {
    if (!reader || !buffer || !request_str || !request_len) {
        return HTTP_READER_ERROR;
    }

    // 先尝试提取
    HttpReaderStatus status = http_reader_try_extract(reader, buffer, request_str, request_len);
    
    // 如果提取成功，从buffer中移除已读取的数据
    if (status == HTTP_READER_COMPLETE && *request_len > 0) {
        buffer_discard(buffer, *request_len);
        // 重置读取器状态，准备处理下一个请求
        http_reader_reset(reader);
    }

    return status;
}

// 获取状态描述字符串
const char* http_reader_status_to_string(HttpReaderStatus status) {
    switch (status) {
        case HTTP_READER_INCOMPLETE:
            return "INCOMPLETE";
        case HTTP_READER_COMPLETE:
            return "COMPLETE";
        case HTTP_READER_ERROR:
            return "ERROR";
        case HTTP_READER_TOO_LARGE:
            return "TOO_LARGE";
        default:
            return "UNKNOWN";
    }
}
