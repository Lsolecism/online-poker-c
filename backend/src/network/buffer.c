//
// Created by yiyu on 2025/12/16.
//

#include "buffer.h"
#include "../utils/config.h"
#include <stdlib.h>
#include <string.h>
#include <errno.h>

// 使用配置中的常量
#define BUFFER_DEFAULT_INITIAL_SIZE CONFIG_BUFFER_DEFAULT_SIZE
#define BUFFER_MAX_CAPACITY CONFIG_BUFFER_MAX_CAPACITY

// 初始化缓冲区
int buffer_init(Buffer *buffer, size_t initial_size) {
    if (!buffer) {
        return -1;
    }

    if (initial_size == 0) {
        initial_size = BUFFER_DEFAULT_INITIAL_SIZE;
    }

    buffer->data = (char*)malloc(initial_size);
    if (!buffer->data) {
        return -1;
    }

    buffer->capacity = initial_size;
    buffer->read_pos = 0;
    buffer->write_pos = 0;

    return 0;
}

// 销毁缓冲区
void buffer_destroy(Buffer *buffer) {
    if (buffer && buffer->data) {
        free(buffer->data);
        buffer->data = NULL;
        buffer->capacity = 0;
        buffer->read_pos = 0;
        buffer->write_pos = 0;
    }
}

// 获取可读数据长度
size_t buffer_readable_size(const Buffer *buffer) {
    if (!buffer) return 0;
    return buffer->write_pos - buffer->read_pos;
}

// 获取可写空间长度
size_t buffer_writable_size(const Buffer *buffer) {
    if (!buffer) return 0;
    return buffer->capacity - buffer->write_pos;
}

// 确保缓冲区有足够的可写空间（自动扩容）
int buffer_ensure_writable(Buffer *buffer, size_t min_size) {
    if (!buffer || !buffer->data) {
        return -1;
    }

    size_t current_writable = buffer_writable_size(buffer);
    if (current_writable >= min_size) {
        return 0;  // 空间足够
    }

    // 检查是否需要整理（如果read_pos前面有空间，先尝试移动数据）
    size_t readable_size = buffer_readable_size(buffer);
    if (buffer->read_pos > 0 && readable_size > 0) {
        // 移动数据到缓冲区开头
        memmove(buffer->data, buffer->data + buffer->read_pos, readable_size);
        buffer->write_pos = readable_size;
        buffer->read_pos = 0;
        current_writable = buffer->capacity - buffer->write_pos;
        
        if (current_writable >= min_size) {
            return 0;  // 整理后空间足够
        }
    }

    // 需要扩容
    size_t new_capacity = buffer->capacity;
    while (new_capacity - buffer->write_pos < min_size) {
        if (new_capacity >= BUFFER_MAX_CAPACITY) {
            return -1;  // 超过最大容量
        }
        new_capacity *= 2;
        if (new_capacity > BUFFER_MAX_CAPACITY) {
            new_capacity = BUFFER_MAX_CAPACITY;
        }
    }

    char *new_data = (char*)realloc(buffer->data, new_capacity);
    if (!new_data) {
        return -1;
    }

    buffer->data = new_data;
    buffer->capacity = new_capacity;

    return 0;
}

// 追加数据到缓冲区
int buffer_append(Buffer *buffer, const char *data, size_t len) {
    if (!buffer || !data || len == 0) {
        return -1;
    }

    // 确保有足够空间
    if (buffer_ensure_writable(buffer, len) != 0) {
        return -1;
    }

    // 复制数据
    memcpy(buffer->data + buffer->write_pos, data, len);
    buffer->write_pos += len;

    return 0;
}

// 从缓冲区读取数据（不移动读指针）
size_t buffer_peek(const Buffer *buffer, char *out, size_t len) {
    if (!buffer || !out || len == 0) {
        return 0;
    }

    size_t readable = buffer_readable_size(buffer);
    if (readable == 0) {
        return 0;
    }

    size_t to_read = (len < readable) ? len : readable;
    memcpy(out, buffer->data + buffer->read_pos, to_read);

    return to_read;
}

// 从缓冲区读取数据（移动读指针）
size_t buffer_read(Buffer *buffer, char *out, size_t len) {
    size_t read = buffer_peek(buffer, out, len);
    if (read > 0) {
        buffer->read_pos += read;
    }
    return read;
}

// 丢弃已读取的数据
size_t buffer_discard(Buffer *buffer, size_t len) {
    if (!buffer) {
        return 0;
    }

    size_t readable = buffer_readable_size(buffer);
    size_t to_discard = (len < readable) ? len : readable;
    buffer->read_pos += to_discard;

    return to_discard;
}

// 清空缓冲区
void buffer_clear(Buffer *buffer) {
    if (buffer) {
        buffer->read_pos = 0;
        buffer->write_pos = 0;
    }
}

// 查找指定字符串在缓冲区中的位置
const char* buffer_find(const Buffer *buffer, const char *str) {
    if (!buffer || !str || !buffer->data) {
        return NULL;
    }

    size_t readable = buffer_readable_size(buffer);
    if (readable == 0) {
        return NULL;
    }

    // 在可读数据范围内查找
    const char *start = buffer->data + buffer->read_pos;
    const char *result = (const char*)memmem(start, readable, str, strlen(str));

    return result;
}
