//
// Created by yiyu on 2025/12/16.
//

#ifndef PUKER_HTTP_HANDLER_H
#define PUKER_HTTP_HANDLER_H
#include <stddef.h>

typedef enum {
    HTTP_GET,
    HTTP_POST,
    HTTP_PUT,
    HTTP_DELETE,
    HTTP_HEAD,
    HTTP_OPTIONS,
    HTTP_CONNECT,
    HTTP_TRACE,
    HTTP_PATCH
}HttpMethod;

typedef struct {
    HttpMethod method;
    char *url;
    char *version;
    char *headers[100][2];
    int header_count;
    char *body;
    int content_length;
}HttpRequest;

typedef struct {
    int status_code;
    char *status_message;
    char *headers[100][2];
    int header_count;
    char *body;
    int content_length;
} HttpResponse;

HttpRequest* parse_http_request(const char *raw_request);// 解析HTTP请求
void free_http_request(HttpRequest *request);// 释放HTTP请求
HttpResponse* create_http_response(int status_code,const char *body);// 创建HTTP响应
void add_response_header(HttpResponse *response,const char *key,const char *value);// 添加响应头
char* serialize_response(HttpResponse *response, size_t *out_len);// 序列化HTTP响应，out_len 返回实际长度
void free_http_response(HttpResponse *response);// 释放HTTP响应

char* http_method_to_string(HttpMethod method);// 将HTTP方法转换为字符串
HttpMethod string_to_http_method(const char *method_str);// 将字符串转换为HTTP方法
int get_content_length_from_headers(char *headers[100][2], int header_count);// 从HTTP头中获取内容长度
void add_cors_headers(HttpResponse *response, HttpRequest *request);// 添加CORS头
HttpResponse* create_response_with_cors(int status_code, const char *body, HttpRequest *request);// 创建带有CORS头的HTTP响应
#endif //PUKER_HTTP_HANDLER_H