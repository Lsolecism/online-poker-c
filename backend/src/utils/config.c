//
// Created by yiyu on 2025/12/16.
// 统一配置管理实现
//

#include "config.h"
#include <stdio.h>
#include <string.h>

// 获取WebSocket URL（动态生成）
int config_get_websocket_url(char *url_buf, size_t url_size, uint64_t room_id) {
    if (!url_buf || url_size == 0) {
        return -1;
    }
    
    int len = snprintf(url_buf, url_size, "ws://%s:%d%s?room_id=%lu", 
                       CONFIG_WS_HOST, CONFIG_WS_PORT, CONFIG_WS_PATH, room_id);
    
    if (len < 0 || len >= (int)url_size) {
        return -1;
    }
    
    return len;
}

// 获取用户文件路径
int config_get_user_file_path(char *path_buf, size_t path_size, uint64_t uid) {
    if (!path_buf || path_size == 0) {
        return -1;
    }
    
    int len = snprintf(path_buf, path_size, "%s/users/%lu.dat", CONFIG_PATH_DATA_BASE, uid);
    
    if (len < 0 || len >= (int)path_size) {
        return -1;
    }
    
    return len;
}

// 获取房间文件路径
int config_get_room_file_path(char *path_buf, size_t path_size, uint64_t room_id) {
    if (!path_buf || path_size == 0) {
        return -1;
    }
    
    int len = snprintf(path_buf, path_size, "%s/rooms/%lu.dat", CONFIG_PATH_DATA_BASE, room_id);
    
    if (len < 0 || len >= (int)path_size) {
        return -1;
    }
    
    return len;
}

// 获取好友文件路径
int config_get_friend_file_path(char *path_buf, size_t path_size, uint64_t uid) {
    if (!path_buf || path_size == 0) {
        return -1;
    }
    
    int len = snprintf(path_buf, path_size, "%s/friends/%lu.friends", CONFIG_PATH_DATA_BASE, uid);
    
    if (len < 0 || len >= (int)path_size) {
        return -1;
    }
    
    return len;
}

// 获取私聊消息文件路径（确保 uid1 < uid2）
int config_get_chat_private_file_path(char *path_buf, size_t path_size, uint64_t uid1, uint64_t uid2) {
    if (!path_buf || path_size == 0) {
        return -1;
    }
    
    // 确保 uid1 < uid2
    if (uid1 > uid2) {
        uint64_t tmp = uid1;
        uid1 = uid2;
        uid2 = tmp;
    }
    
    int len = snprintf(path_buf, path_size, "%s/private/%lu_%lu.log", 
                       CONFIG_PATH_CHAT_DIR, uid1, uid2);
    
    if (len < 0 || len >= (int)path_size) {
        return -1;
    }
    
    return len;
}

// 获取房间消息文件路径
int config_get_chat_room_file_path(char *path_buf, size_t path_size, uint64_t room_id) {
    if (!path_buf || path_size == 0) {
        return -1;
    }
    
    int len = snprintf(path_buf, path_size, "%s/room/%lu.log", 
                       CONFIG_PATH_CHAT_DIR, room_id);
    
    if (len < 0 || len >= (int)path_size) {
        return -1;
    }
    
    return len;
}
