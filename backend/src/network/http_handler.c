//
// Created by yiyu on 2025/12/16.
//

#include "http_handler.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include <strings.h>
#include <unistd.h>
#include <sys/socket.h>

// 解析HTTP请求
HttpRequest* parse_http_request(const char *raw_request) {
    HttpRequest *req = malloc(sizeof(HttpRequest));
    if (!req) return NULL;
    // 初始化
    memset(req, 0, sizeof(HttpRequest));

    // 复制请求字符串以便处理（不修改原数据）
    char *request_copy = strdup(raw_request);
    if (!request_copy) {
        free(req);
        return NULL;
    }

    // 解析请求行
    char *line = strtok(request_copy, "\r\n");
    if (line) {
        // 复制请求行到临时缓冲区，避免修改 request_copy 影响后续 strtok
        char request_line[512];
        strncpy(request_line, line, sizeof(request_line) - 1);
        request_line[sizeof(request_line) - 1] = '\0';

        // 解析方法、URL和版本
        char *method_str = request_line;
        char *url = strchr(request_line, ' ');
        if (url) {
            *url = '\0';  // 分割方法和URL
            url++;
            char *version = strchr(url, ' ');
            if (version) {
                *version = '\0';  // 分割URL和版本
                version++;
                req->method = string_to_http_method(method_str);
                req->url = strdup(url);
                req->version = strdup(version);
            }
        }
    }

    // 解析头部 - 使用原始字符串 raw_request，因为 request_copy 已被 strtok 修改
    req->header_count = 0;

    // 在原始字符串中找到请求行的结束位置
    const char *header_start = strstr(raw_request, "\r\n");
    if (!header_start) {
        header_start = strchr(raw_request, '\n');
    }
    if (header_start) {
        header_start += (header_start[0] == '\r' && header_start[1] == '\n') ? 2 : 1;
    } else {
        header_start = raw_request + strlen(raw_request);
    }

    // 手动逐行解析头部，直到遇到空行
    const char *pos = header_start;
    while (req->header_count < 100 && pos && *pos) {
        // 检查是否到达空行（\r\n\r\n 或 \n\n）
        if ((*pos == '\r' && *(pos + 1) == '\n' && *(pos + 2) == '\r' && *(pos + 3) == '\n') ||
            (*pos == '\n' && *(pos + 1) == '\n')) {
            break; // 遇到空行，停止解析头部
        }

        // 找到当前行的结束位置
        const char *line_end = strstr(pos, "\r\n");
        if (!line_end) {
            line_end = strchr(pos, '\n');
        }
        if (!line_end) {
            line_end = pos + strlen(pos); // 最后一行
        }

        // 提取当前行
        size_t line_len = line_end - pos;
        if (line_len == 0) break; // 空行，停止解析

        char line_buf[512];
        if (line_len >= sizeof(line_buf)) line_len = sizeof(line_buf) - 1;
        memcpy(line_buf, pos, line_len);
        line_buf[line_len] = '\0';

        // 解析头部（键值对）
        // 验证这是有效的 HTTP 头部格式：头部名应该是字母、数字、连字符等
        char *colon = strchr(line_buf, ':');
        if (colon && colon > line_buf) {
            // 验证头部名称是有效的（只包含字母、数字、连字符、下划线）
            int valid_header = 1;
            for (char *p = line_buf; p < colon; p++) {
                if (!isalnum((unsigned char)*p) && *p != '-' && *p != '_') {
                    valid_header = 0;
                    break;
                }
            }

            if (valid_header) {
                *colon = '\0';
                req->headers[req->header_count][0] = strdup(line_buf);
                // 跳过冒号和空格
                char *value = colon + 1;
                while (*value == ' ') value++;
                req->headers[req->header_count][1] = strdup(value);
                req->header_count++;
            } else {
                // 不符合头部格式，应该是请求体的开始
                break;
            }
        } else {
            // 没有冒号，不是头部，停止解析
            break;
        }

        // 移动到下一行
        if (*line_end == '\r' && *(line_end + 1) == '\n') {
            pos = line_end + 2;
        } else if (*line_end == '\n') {
            pos = line_end + 1;
        } else {
            break; // 没有更多行了
        }
    }

    // 从头部中提取Content-Length（直接使用前端传来的值）
    req->content_length = get_content_length_from_headers(req->headers, req->header_count);

    // 解析请求体
    // 找到空行后的位置（\r\n\r\n）
    const char *body_start = strstr(raw_request, "\r\n\r\n");
    if (!body_start) {
        // 如果没有找到 \r\n\r\n，尝试找 \n\n
        body_start = strstr(raw_request, "\n\n");
        if (body_start) {
            body_start += 2; // 跳过 \n\n
        }
    } else {
        body_start += 4; // 跳过 \r\n\r\n
    }

    // 根据Content-Length读取请求体（直接使用前端传来的值）
    if (body_start && req->content_length > 0) {
        req->body = malloc(req->content_length + 1);
        if (req->body) {
            size_t actual_body_len = strlen(raw_request) - (body_start - raw_request);
            size_t copy_len = (actual_body_len < (size_t)req->content_length) ? actual_body_len : (size_t)req->content_length;
            memcpy(req->body, body_start, copy_len);
            req->body[copy_len] = '\0';
            // 使用前端传来的Content-Length，不修改
        }
    }

    free(request_copy);
    return req;
}

// 释放HTTP请求
void free_http_request(HttpRequest *request) {
    if (!request) return;

    free(request->url);
    free(request->version);

    for (int i = 0; i < request->header_count; i++) {
        free(request->headers[i][0]);
        free(request->headers[i][1]);
    }

    free(request->body);
    free(request);
}

// 创建HTTP响应
HttpResponse* create_http_response(int status_code, const char *body) {
    HttpResponse *resp = malloc(sizeof(HttpResponse));
    if (!resp) return NULL;

    memset(resp, 0, sizeof(HttpResponse));
    resp->status_code = status_code;

    // 设置状态消息
    switch (status_code) {
        case 200: resp->status_message = "OK"; break;
        case 201: resp->status_message = "Created"; break;
        case 400: resp->status_message = "Bad Request"; break;
        case 404: resp->status_message = "Not Found"; break;
        case 500: resp->status_message = "Internal Server Error"; break;
        default: resp->status_message = "Unknown"; break;
    }

    // 复制body
    if (body) {
        resp->body = strdup(body);
        resp->content_length = strlen(body);

        // 添加Content-Type头部
        add_response_header(resp, "Content-Type", "text/html; charset=utf-8");
        add_response_header(resp, "Content-Length", "0"); // 稍后更新
    }

    // 添加通用头部
    add_response_header(resp, "Server", "C-HTTP-Server/1.0");
    add_response_header(resp, "Connection", "close");

    return resp;
}

// 添加响应头
void add_response_header(HttpResponse *response, const char *key, const char *value) {
    if (response->header_count >= 100) return;

    response->headers[response->header_count][0] = strdup(key);
    response->headers[response->header_count][1] = strdup(value);
    response->header_count++;

    // 如果是Content-Length，更新值
    if (strcasecmp(key, "Content-Length") == 0) {
        char length_str[20];
        snprintf(length_str, sizeof(length_str), "%d", response->content_length);
        free(response->headers[response->header_count-1][1]);
        response->headers[response->header_count-1][1] = strdup(length_str);
    }
}

// 序列化响应
char* serialize_response(HttpResponse *response, size_t *out_len) {
    if (!response) {
        if (out_len) *out_len = 0;
        return NULL;
    }

    // 计算总长度（更精确的计算）
    size_t total_length = 100; // 基础长度（状态行 + 空行）
    if (response->status_message) {
        total_length += strlen(response->status_message);
    }

    if (response->body) total_length += response->content_length;

    for (int i = 0; i < response->header_count; i++) {
        if (response->headers[i][0] && response->headers[i][1]) {
            total_length += strlen(response->headers[i][0]) +
                           strlen(response->headers[i][1]) + 4; // ": \r\n"
        }
    }

    // 增加一些缓冲区以防止溢出
    total_length += 100;

    // 分配内存
    char *buffer = malloc(total_length);
    if (!buffer) {
        if (out_len) *out_len = 0;
        return NULL;
    }

    // 构建响应
    size_t offset = snprintf(buffer, total_length,
                         "HTTP/1.1 %d %s\r\n",
                         response->status_code,
                         response->status_message ? response->status_message : "Unknown");

    // 添加头部
    for (int i = 0; i < response->header_count; i++) {
        offset += snprintf(buffer + offset, total_length - offset,
                          "%s: %s\r\n",
                          response->headers[i][0],
                          response->headers[i][1]);
    }

    // 空行
    offset += snprintf(buffer + offset, total_length - offset, "\r\n");

    // 添加body（使用memcpy，因为body可能包含二进制数据）
    if (response->body) {
        memcpy(buffer + offset, response->body, response->content_length);
        offset += response->content_length;
    }

    // 返回实际长度（不包含末尾的\0，因为HTTP响应是二进制数据）
    if (out_len) {
        *out_len = offset;
    }
    
    return buffer;
}

// 释放HTTP响应
void free_http_response(HttpResponse *response) {
    if (!response) return;

    for (int i = 0; i < response->header_count; i++) {
        free(response->headers[i][0]);
        free(response->headers[i][1]);
    }

    free(response->body);
    free(response);
}

// 辅助函数
char* http_method_to_string(HttpMethod method) {
    switch (method) {
        case HTTP_GET: return "GET";
        case HTTP_POST: return "POST";
        case HTTP_PUT: return "PUT";
        case HTTP_DELETE: return "DELETE";
        case HTTP_OPTIONS: return "OPTIONS";
        case HTTP_HEAD: return "HEAD";
        case HTTP_PATCH: return "PATCH";
        default: return "UNKNOWN";
    }
}

HttpMethod string_to_http_method(const char *method_str) {
    if (!method_str) return HTTP_GET; // 默认值
    if (strcmp(method_str, "GET") == 0) return HTTP_GET;
    if (strcmp(method_str, "POST") == 0) return HTTP_POST;
    if (strcmp(method_str, "PUT") == 0) return HTTP_PUT;
    if (strcmp(method_str, "DELETE") == 0) return HTTP_DELETE;
    if (strcmp(method_str, "OPTIONS") == 0) return HTTP_OPTIONS;
    if (strcmp(method_str, "HEAD") == 0) return HTTP_HEAD;
    if (strcmp(method_str, "PATCH") == 0) return HTTP_PATCH;
    return HTTP_GET; // 默认
}

int get_content_length_from_headers(char *headers[100][2], int header_count) {
    for (int i = 0; i < header_count; i++) {
        if (strcasecmp(headers[i][0], "Content-Length") == 0) {
            return atoi(headers[i][1]);
        }
    }
    return 0;
}


// 创建响应并自动添加 CORS 头部
HttpResponse* create_response_with_cors(int status_code, const char *body, HttpRequest *request) {
    HttpResponse *response = create_http_response(status_code, body);
    if (response) {
        add_cors_headers(response, request);
    }
    return response;
}

// 添加或更新 CORS 头部到响应（避免重复添加）
static void set_or_update_header(HttpResponse *response, const char *key, const char *value) {
    if (!response || !key || !value) return;
    
    // 检查头部是否已存在
    for (int i = 0; i < response->header_count; i++) {
        if (response->headers[i][0] && strcasecmp(response->headers[i][0], key) == 0) {
            // 头部已存在，更新值
            free(response->headers[i][1]);
            response->headers[i][1] = strdup(value);
            return;
        }
    }
    
    // 头部不存在，添加新头部
    add_response_header(response, key, value);
}

// 添加 CORS 头部到响应
void add_cors_headers(HttpResponse *response, HttpRequest *request) {
    if (!response) return;

    // 获取 Origin 头部
    const char *origin = NULL;
    if (request) {
        for (int i = 0; i < request->header_count; i++) {
            if (request->headers[i][0] && strcasecmp(request->headers[i][0], "Origin") == 0) {
                origin = request->headers[i][1];
                break;
            }
        }
    }

    // 设置 Access-Control-Allow-Origin（如果已存在则更新，避免重复）
    // 如果有 Origin 头部，使用它；否则允许所有来源（开发环境）
    if (origin) {
        set_or_update_header(response, "Access-Control-Allow-Origin", origin);
    } else {
        set_or_update_header(response, "Access-Control-Allow-Origin", "*");
    }

    // 设置允许的方法
    set_or_update_header(response, "Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS, PATCH");

    // 设置允许的头部
    set_or_update_header(response, "Access-Control-Allow-Headers", "Content-Type, Authorization, Accept, X-Requested-With, Origin");

    // 暴露自定义响应头，允许前端读取 token 刷新相关的头部
    set_or_update_header(response, "Access-Control-Expose-Headers", "X-New-Token, X-Token-Refreshed, X-Token-Info, X-Token-Status");

    // 设置允许携带凭证（如果需要）
    // set_or_update_header(response, "Access-Control-Allow-Credentials", "true");

    // 设置预检请求的缓存时间（秒）
    set_or_update_header(response, "Access-Control-Max-Age", "3600");
}