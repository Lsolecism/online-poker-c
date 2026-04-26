//
// Created by yiyu on 2025/12/16.
//
/*
功能：

    实现非阻塞I/O的读写缓冲区

    避免频繁的系统调用

    支持动态扩容

    线程安全（如果多个线程访问同一连接）
 */

#ifndef PUKER_BUFFER_H
#define PUKER_BUFFER_H

#include <stddef.h>

// 缓冲区结构
typedef struct {
    char *data;           // 缓冲区数据
    size_t capacity;      // 缓冲区容量
    size_t read_pos;      // 读指针位置（已读取的数据位置）
    size_t write_pos;     // 写指针位置（已写入的数据位置）
} Buffer;

// 初始化缓冲区
// buffer: 缓冲区指针（需要调用者分配）
// initial_size: 初始容量
// 返回0表示成功，-1表示失败
int buffer_init(Buffer *buffer, size_t initial_size);

// 销毁缓冲区
// buffer: 缓冲区指针
void buffer_destroy(Buffer *buffer);

// 获取可读数据长度
// buffer: 缓冲区指针
// 返回可读数据的字节数
size_t buffer_readable_size(const Buffer *buffer);

// 获取可写空间长度
// buffer: 缓冲区指针
// 返回可写空间的字节数
size_t buffer_writable_size(const Buffer *buffer);

// 追加数据到缓冲区（从socket读取的数据）
// buffer: 缓冲区指针
// data: 要追加的数据
// len: 数据长度
// 返回0表示成功，-1表示失败
int buffer_append(Buffer *buffer, const char *data, size_t len);

// 从缓冲区读取数据（不移动读指针，用于查看数据）
// buffer: 缓冲区指针
// out: 输出缓冲区
// len: 要读取的长度
// 返回实际读取的字节数
size_t buffer_peek(const Buffer *buffer, char *out, size_t len);

// 从缓冲区读取数据（移动读指针，用于消费数据）
// buffer: 缓冲区指针
// out: 输出缓冲区
// len: 要读取的长度
// 返回实际读取的字节数
size_t buffer_read(Buffer *buffer, char *out, size_t len);

// 丢弃已读取的数据（内部使用，用于优化）
// buffer: 缓冲区指针
// len: 要丢弃的长度
// 返回实际丢弃的字节数
size_t buffer_discard(Buffer *buffer, size_t len);

// 清空缓冲区
// buffer: 缓冲区指针
void buffer_clear(Buffer *buffer);

// 查找指定字符串在缓冲区中的位置（用于查找HTTP头部结束标记）
// buffer: 缓冲区指针
// str: 要查找的字符串
// 返回字符串的位置，如果未找到返回NULL
const char* buffer_find(const Buffer *buffer, const char *str);

// 确保缓冲区有足够的可写空间（自动扩容）
// buffer: 缓冲区指针
// min_size: 需要的最小可写空间
// 返回0表示成功，-1表示失败
int buffer_ensure_writable(Buffer *buffer, size_t min_size);

#endif //PUKER_BUFFER_H
