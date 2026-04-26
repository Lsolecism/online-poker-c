//
// Created by yiyu on 2025/12/15.
//

#include "room_service.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <cJSON.h>

#include "../utils/log.h"
#include "../utils/config.h"
#include "auth_service.h"
#include "friend_service.h"
#include "game_service.h"
#include "../storage/friend_store.h"
#include "../storage/room_store.h"
#include "../storage/room_message_store.h"
#include "../storage/user_store.h"

// 将 Room 转换为 JSON 对象
static cJSON* room_to_json(const Room *room) {
    if (!room) {
        return NULL;
    }
    
    cJSON *json = cJSON_CreateObject();
    if (!json) {
        return NULL;
    }
    
    cJSON_AddNumberToObject(json, "room_id", (double)room->room_id);
    cJSON_AddStringToObject(json, "name", room->name);
    cJSON_AddBoolToObject(json, "is_private", room->is_private);
    cJSON_AddBoolToObject(json, "is_full", room->is_full);
    cJSON_AddBoolToObject(json, "is_started", room->is_started);
    cJSON_AddNumberToObject(json, "player_count", room->player_count);
    cJSON_AddNumberToObject(json, "room_chat_id", (double)room->room_chat_id);
    cJSON_AddNumberToObject(json, "owner_id", (double)room->owner_id);
    cJSON_AddNumberToObject(json, "created_at", (double)room->created_at);
    cJSON_AddNumberToObject(json, "updated_at", (double)room->updated_at);
    
    // 添加玩家ID数组
    cJSON *player_ids_array = cJSON_CreateArray();
    if (player_ids_array) {
        for (int i = 0; i < room->player_count; i++) {
            cJSON_AddItemToArray(player_ids_array, cJSON_CreateNumber((double)room->player_ids[i]));
        }
        cJSON_AddItemToObject(json, "player_ids", player_ids_array);
    }
    
    // 添加玩家准备状态数组
    cJSON *player_ready_array = cJSON_CreateArray();
    if (player_ready_array) {
        for (int i = 0; i < room->player_count; i++) {
            cJSON_AddItemToArray(player_ready_array, cJSON_CreateBool(room->player_ready[i]));
        }
        cJSON_AddItemToObject(json, "player_ready", player_ready_array);
    }
    
    // 添加玩家名字数组
    cJSON *player_names_array = cJSON_CreateArray();
    if (player_names_array) {
        for (int i = 0; i < room->player_count; i++) {
            User user = {0};
            const char *player_name = "未知玩家";
            if (user_store_get(room->player_ids[i], &user) == 0) {
                player_name = user.name[0] != '\0' ? user.name : "未知玩家";
            }
            cJSON_AddItemToArray(player_names_array, cJSON_CreateString(player_name));
        }
        cJSON_AddItemToObject(json, "player_names", player_names_array);
    }
    
    return json;
}

// 将 RoomList 转换为 JSON 对象
static cJSON* room_list_to_json(const RoomList *list) {
    if (!list) {
        return NULL;
    }
    
    cJSON *json = cJSON_CreateObject();
    if (!json) {
        return NULL;
    }
    
    cJSON_AddNumberToObject(json, "room_count", (double)list->room_count);
    
    cJSON *rooms_array = cJSON_CreateArray();
    if (!rooms_array) {
        cJSON_Delete(json);
        return NULL;
    }
    
    if (list->rooms) {
        for (uint32_t i = 0; i < list->room_count; i++) {
            cJSON *room_json = room_to_json(&list->rooms[i]);
            if (room_json) {
                cJSON_AddItemToArray(rooms_array, room_json);
            }
        }
    }
    
    cJSON_AddItemToObject(json, "rooms", rooms_array);
    
    return json;
}

// 创建房间（服务层）
// 返回房间ID，失败返回0
static uint64_t room_service_create(uint64_t uid, const char *name, bool is_private) {
    if (uid == 0 || !name) {
        LOG_ERROR("room_service_create: 无效的参数");
        return 0;
    }
    
    // 获取下一个房间ID
    uint64_t room_id = room_store_get_next_uid();
    if (room_id == 0) {
        LOG_ERROR("room_service_create: 获取房间ID失败");
        return 0;
    }
    
    // 创建房间结构
    Room room = {0};
    room.room_id = room_id;
    strncpy(room.name, name, sizeof(room.name) - 1);
    room.name[sizeof(room.name) - 1] = '\0';
    room.is_private = is_private;
    room.is_full = false;
    room.is_started = false;
    room.player_count = 1;
    room.player_ids[0] = uid;
    room.player_ready[0] = false;
    room.owner_id = uid;
    room.room_chat_id = room_id;  // 使用房间ID作为聊天ID
    room.created_at = time(NULL);
    room.updated_at = time(NULL);

    // 创建房间
    if (room_store_create(&room) != 0) {
        LOG_ERROR("room_service_create: 创建房间失败, room_id=%lu", room_id);
        return 0;
    }
    
    LOG_DEBUG("room_service_create: 房间创建成功, room_id=%lu, uid=%lu", room_id, uid);
    return room_id;
}

// 加入房间（服务层）
static int room_service_join(uint64_t room_id, uint64_t uid) {
    if (room_id == 0 || uid == 0) {
        LOG_ERROR("room_service_join: 无效的参数");
        return -1;
    }
    
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("room_service_join: 房间不存在, room_id=%lu", room_id);
        return -1;
    }
    
    // 检查房间是否已满
    if (room.is_full || room.player_count >= MAX_ROOM_PLAYERS) {
        LOG_ERROR("room_service_join: 房间已满, room_id=%lu", room_id);
        return -1;
    }
    
    // 检查房间是否已开始游戏
    if (room.is_started) {
        LOG_ERROR("room_service_join: 房间已开始游戏，无法加入, room_id=%lu", room_id);
        return -1;
    }
    
    // 检查用户是否已在房间中
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == uid) {
            LOG_ERROR("room_service_join: 用户已在房间中, room_id=%lu, uid=%lu", room_id, uid);
            return -1;
        }
    }
    
    // 添加玩家
    room.player_ids[room.player_count] = uid;
    room.player_ready[room.player_count] = false;
    room.player_count++;
    room.is_full = (room.player_count >= MAX_ROOM_PLAYERS);

    // 更新房间
    if (room_store_update(room_id, &room) != 0) {
        LOG_ERROR("room_service_join: 更新房间失败, room_id=%lu", room_id);
        return -1;
    }
    
    LOG_DEBUG("room_service_join: 加入房间成功, room_id=%lu, uid=%lu", room_id, uid);
    return 0;
}

int room_service_leave(uint64_t room_id, uint64_t uid) {
    if (room_id == 0 || uid == 0) {
        LOG_ERROR("room_service_leave: 无效的参数");
        return -1;
    }
    
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("room_service_leave: 获取房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    // 查找玩家在数组中的位置
    int player_index = -1;
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == uid) {
            player_index = i;
            break;
        }
    }
    
    if (player_index == -1) {
        LOG_ERROR("room_service_leave: 玩家不在房间中, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }

    // 从数组中移除该玩家（将后面的元素前移）
    for (int i = player_index; i < room.player_count - 1; i++) {
        room.player_ids[i] = room.player_ids[i + 1];
        room.player_ready[i] = room.player_ready[i + 1];
    }
    
    // 清空最后一个位置
    room.player_ids[room.player_count - 1] = 0;
    room.player_ready[room.player_count - 1] = false;
    room.player_count--;
    room.is_full = false;
    
    // 如果房主离开，选择新的房主（选择第一个玩家）
    if (room.owner_id == uid) {
        if (room.player_count > 0) {
            room.owner_id = room.player_ids[0];
            LOG_DEBUG("room_service_leave: 房主离开，新房主为 uid=%lu", room.owner_id);
        } else {
            // 房间为空，删除房间
            // 清理房间消息
            room_message_store_clear(room_id);
            
            if (room_store_delete(room_id) != 0) {
                LOG_ERROR("room_service_leave: 删除空房间失败, room_id=%lu", room_id);
                return -1;
            }
            LOG_DEBUG("room_service_leave: 房间为空，已删除, room_id=%lu", room_id);
            return 0;
        }
    }
    
    // 更新房间信息
    if (room_store_update(room_id, &room) != 0) {
        LOG_ERROR("room_service_leave: 更新房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    LOG_DEBUG("room_service_leave: 玩家离开成功, room_id=%lu, uid=%lu, player_count=%d", 
              room_id, uid, room.player_count);
    return 0;
}

int room_service_update_is_private(uint64_t room_id, bool is_private) {
    if (room_id == 0) {
        LOG_ERROR("room_service_update_is_private: 无效的参数");
        return -1;
    }
    
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("room_service_update_is_private: 获取房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    room.is_private = is_private;
    
    if (room_store_update(room_id, &room) != 0) {
        LOG_ERROR("room_service_update_is_private: 更新房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    LOG_DEBUG("room_service_update_is_private: 更新成功, room_id=%lu, is_private=%s", 
              room_id, is_private ? "true" : "false");
    return 0;
}

int room_service_update_is_full(uint64_t room_id, bool is_full) {
    if (room_id == 0) {
        LOG_ERROR("room_service_update_is_full: 无效的参数");
        return -1;
    }
    
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("room_service_update_is_full: 获取房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    room.is_full = is_full;
    
    if (room_store_update(room_id, &room) != 0) {
        LOG_ERROR("room_service_update_is_full: 更新房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    LOG_DEBUG("room_service_update_is_full: 更新成功, room_id=%lu, is_full=%s", 
              room_id, is_full ? "true" : "false");
    return 0;
}

int room_service_update_owner_id(uint64_t room_id, uint64_t owner_id) {
    if (room_id == 0 || owner_id == 0) {
        LOG_ERROR("room_service_update_owner_id: 无效的参数");
        return -1;
    }
    
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("room_service_update_owner_id: 获取房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    // 检查新房主是否在房间中
    bool found = false;
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == owner_id) {
            found = true;
            break;
        }
    }
    
    if (!found) {
        LOG_ERROR("room_service_update_owner_id: 新房主不在房间中, room_id=%lu, owner_id=%lu", 
                  room_id, owner_id);
        return -1;
    }
    
    room.owner_id = owner_id;
    
    if (room_store_update(room_id, &room) != 0) {
        LOG_ERROR("room_service_update_owner_id: 更新房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    LOG_DEBUG("room_service_update_owner_id: 更新成功, room_id=%lu, owner_id=%lu", 
              room_id, owner_id);
    return 0;
}

int room_service_update_player_ids(uint64_t room_id, const uint64_t *player_ids, int count) {
    if (room_id == 0 || !player_ids || count < 0 || count > MAX_ROOM_PLAYERS) {
        LOG_ERROR("room_service_update_player_ids: 无效的参数");
        return -1;
    }
    
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("room_service_update_player_ids: 获取房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    // 复制玩家ID数组
    memset(room.player_ids, 0, sizeof(room.player_ids));
    memset(room.player_ready, 0, sizeof(room.player_ready));
    for (int i = 0; i < count; i++) {
        room.player_ids[i] = player_ids[i];
        room.player_ready[i] = false;  // 重置准备状态
    }
    
    room.player_count = count;
    room.is_full = (count >= MAX_ROOM_PLAYERS);
    
    if (room_store_update(room_id, &room) != 0) {
        LOG_ERROR("room_service_update_player_ids: 更新房间信息失败, room_id=%lu", room_id);
        return -1;
    }
    
    LOG_DEBUG("room_service_update_player_ids: 更新成功, room_id=%lu, player_count=%d", 
              room_id, count);
    return 0;
}

int room_service_list_public(RoomList **list, int page) {
    if (!list || page < 1) {
        LOG_ERROR("room_service_list_public: 无效的参数");
        return -1;
    }
    
    RoomList *all_rooms_list = NULL;
    
    // 获取所有公开房间
    if (room_store_list_public(&all_rooms_list) != 0) {
        LOG_ERROR("room_service_list_public: 获取房间列表失败");
        return -1;
    }
    
    if (!all_rooms_list || all_rooms_list->room_count == 0) {
        *list = all_rooms_list;
        return 0;
    }
    
    // 分页参数
    const int page_size = CONFIG_ROOM_PAGE_SIZE;
    uint32_t total_count = all_rooms_list->room_count;
    int start_index = (page - 1) * page_size;
    int end_index = start_index + page_size;
    
    if (start_index >= (int)total_count) {
        // 请求的页数超出范围
        room_store_free_room_list(all_rooms_list);
        RoomList *empty_list = malloc(sizeof(RoomList));
        if (!empty_list) {
            return -1;
        }
        empty_list->room_count = 0;
        empty_list->rooms = NULL;
        *list = empty_list;
        return 0;
    }
    
    if (end_index > (int)total_count) {
        end_index = (int)total_count;
    }
    
    int page_count = end_index - start_index;
    
    // 分配结果结构体
    RoomList *page_list = malloc(sizeof(RoomList));
    if (!page_list) {
        room_store_free_room_list(all_rooms_list);
        LOG_ERROR("room_service_list_public: 分配内存失败");
        return -1;
    }
    
    // 分配房间数组
    page_list->rooms = malloc(sizeof(Room) * page_count);
    if (!page_list->rooms) {
        free(page_list);
        room_store_free_room_list(all_rooms_list);
        LOG_ERROR("room_service_list_public: 分配内存失败");
        return -1;
    }
    
    page_list->room_count = (uint32_t)page_count;
    
    // 复制当前页的房间
    for (int i = 0; i < page_count; i++) {
        page_list->rooms[i] = all_rooms_list->rooms[start_index + i];
    }
    
    room_store_free_room_list(all_rooms_list);
    
    *list = page_list;
    
    LOG_DEBUG("room_service_list_public: 获取成功, page=%d, count=%d", page, page_count);
    return 0;
}

int room_service_search_by_name(char *room_name, RoomList **list) {
    if (!room_name || !list) {
        LOG_ERROR("room_service_search_by_name: 无效的参数");
        return -1;
    }
    
    RoomList *all_rooms_list = NULL;
    
    // 获取所有公开房间
    if (room_store_list_public(&all_rooms_list) != 0) {
        LOG_ERROR("room_service_search_by_name: 获取房间列表失败");
        return -1;
    }
    
    if (!all_rooms_list || all_rooms_list->room_count == 0) {
        *list = all_rooms_list;
        return 0;
    }
    
    // 统计匹配的房间数量
    uint32_t match_count = 0;
    for (uint32_t i = 0; i < all_rooms_list->room_count; i++) {
        if (strstr(all_rooms_list->rooms[i].name, room_name) != NULL) {
            match_count++;
        }
    }
    
    if (match_count == 0) {
        room_store_free_room_list(all_rooms_list);
        RoomList *empty_list = malloc(sizeof(RoomList));
        if (!empty_list) {
            return -1;
        }
        empty_list->room_count = 0;
        empty_list->rooms = NULL;
        *list = empty_list;
        return 0;
    }
    
    // 分配结果结构体
    RoomList *result_list = malloc(sizeof(RoomList));
    if (!result_list) {
        room_store_free_room_list(all_rooms_list);
        LOG_ERROR("room_service_search_by_name: 分配内存失败");
        return -1;
    }
    
    // 分配房间数组
    result_list->rooms = malloc(sizeof(Room) * match_count);
    if (!result_list->rooms) {
        free(result_list);
        room_store_free_room_list(all_rooms_list);
        LOG_ERROR("room_service_search_by_name: 分配内存失败");
        return -1;
    }
    
    result_list->room_count = match_count;
    
    // 复制匹配的房间
    uint32_t idx = 0;
    for (uint32_t i = 0; i < all_rooms_list->room_count; i++) {
        if (strstr(all_rooms_list->rooms[i].name, room_name) != NULL) {
            result_list->rooms[idx++] = all_rooms_list->rooms[i];
        }
    }
    
    room_store_free_room_list(all_rooms_list);
    
    *list = result_list;
    
    LOG_DEBUG("room_service_search_by_name: 搜索成功, room_name=%s, count=%u", room_name, match_count);
    return 0;
}

int room_service_search_by_count(int room_number, RoomList **list) {
    if (room_number < 0 || room_number > MAX_ROOM_PLAYERS || !list) {
        LOG_ERROR("room_service_search_by_count: 无效的参数");
        return -1;
    }
    
    RoomList *all_rooms_list = NULL;
    
    // 获取所有公开房间
    if (room_store_list_public(&all_rooms_list) != 0) {
        LOG_ERROR("room_service_search_by_count: 获取房间列表失败");
        return -1;
    }
    
    if (!all_rooms_list || all_rooms_list->room_count == 0) {
        *list = all_rooms_list;
        return 0;
    }
    
    // 统计匹配的房间数量
    uint32_t match_count = 0;
    for (uint32_t i = 0; i < all_rooms_list->room_count; i++) {
        if (all_rooms_list->rooms[i].player_count == room_number) {
            match_count++;
        }
    }
    
    if (match_count == 0) {
        room_store_free_room_list(all_rooms_list);
        RoomList *empty_list = malloc(sizeof(RoomList));
        if (!empty_list) {
            return -1;
        }
        empty_list->room_count = 0;
        empty_list->rooms = NULL;
        *list = empty_list;
        return 0;
    }
    
    // 分配结果结构体
    RoomList *result_list = malloc(sizeof(RoomList));
    if (!result_list) {
        room_store_free_room_list(all_rooms_list);
        LOG_ERROR("room_service_search_by_count: 分配内存失败");
        return -1;
    }
    
    // 分配房间数组
    result_list->rooms = malloc(sizeof(Room) * match_count);
    if (!result_list->rooms) {
        free(result_list);
        room_store_free_room_list(all_rooms_list);
        LOG_ERROR("room_service_search_by_count: 分配内存失败");
        return -1;
    }
    
    result_list->room_count = match_count;
    
    // 复制匹配的房间
    uint32_t idx = 0;
    for (uint32_t i = 0; i < all_rooms_list->room_count; i++) {
        if (all_rooms_list->rooms[i].player_count == room_number) {
            result_list->rooms[idx++] = all_rooms_list->rooms[i];
        }
    }
    
    room_store_free_room_list(all_rooms_list);
    
    *list = result_list;
    
    LOG_DEBUG("room_service_search_by_count: 搜索成功, room_number=%d, count=%u", room_number, match_count);
    return 0;
}

int room_service_chat(uint64_t room_id, uint64_t uid, const char *message) {
    if (room_id == 0 || uid == 0 || !message) {
        LOG_ERROR("room_service_chat: 无效的参数");
        return -1;
    }
    
    size_t msg_len = strlen(message);
    if (msg_len == 0) {
        LOG_ERROR("room_service_chat: 消息内容为空");
        return -1;
    }
    
    // 检查房间是否存在
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("room_service_chat: 房间不存在, room_id=%lu", room_id);
        return -1;
    }
    
    // 检查用户是否在房间中
    bool user_in_room = false;
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == uid) {
            user_in_room = true;
            break;
        }
    }
    
    if (!user_in_room) {
        LOG_ERROR("room_service_chat: 用户不在房间中, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    // 获取用户名称（用于消息显示）
    char user_name[64] = {0};
    User user = {0};
    if (user_store_get(uid, &user) == 0) {
        strncpy(user_name, user.name, sizeof(user_name) - 1);
        user_name[sizeof(user_name) - 1] = '\0';
    } else {
        // 如果获取用户信息失败，使用默认名称
        snprintf(user_name, sizeof(user_name), "用户%lu", uid);
    }
    
    // 添加到内存消息存储（不写入文件）
    if (room_message_store_add(room_id, uid, user_name, message) != 0) {
        LOG_ERROR("room_service_chat: 添加消息到内存存储失败, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    LOG_DEBUG("room_service_chat: 发送消息成功, room_id=%lu, uid=%lu", room_id, uid);
    return 0;
}

int room_service_add_friend(uint64_t room_id, uint64_t uid, uint64_t friend_id) {
    if (room_id == 0 || uid == 0 || friend_id == 0) {
        LOG_ERROR("room_service_add_friend: 无效的参数");
        return -1;
    }
    
    // 检查房间是否存在
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("room_service_add_friend: 房间不存在, room_id=%lu", room_id);
        return -1;
    }
    
    // 检查用户是否在房间中
    bool user_in_room = false;
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == uid) {
            user_in_room = true;
            break;
        }
    }
    
    if (!user_in_room) {
        LOG_ERROR("room_service_add_friend: 用户不在房间中, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    // 检查是否已经是好友
    if (friend_store_exists(uid, friend_id)) {
        LOG_DEBUG("room_service_add_friend: 已经是好友, uid=%lu, friend_id=%lu", uid, friend_id);
        return 0;  // 已经是好友，返回成功
    }
    
    // 发送好友请求
    if (friend_service_send_request(uid, friend_id) != 0) {
        LOG_ERROR("room_service_add_friend: 发送好友请求失败, uid=%lu, friend_id=%lu", uid, friend_id);
        return -1;
    }
    
    LOG_DEBUG("room_service_add_friend: 发送好友请求成功, room_id=%lu, uid=%lu, friend_id=%lu", 
              room_id, uid, friend_id);
    return 0;
}

int room_service_player_ready(uint64_t room_id, uint64_t uid, bool ready) {
    if (room_id == 0 || uid == 0) {
        LOG_ERROR("room_service_player_ready: 无效的参数");
        return -1;
    }
    
    // 检查房间是否存在
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        LOG_ERROR("room_service_player_ready: 房间不存在, room_id=%lu", room_id);
        return -1;
    }
    
    // 检查房间是否已开始游戏
    if (room.is_started) {
        LOG_ERROR("room_service_player_ready: 房间已开始游戏，不能修改准备状态, room_id=%lu", room_id);
        return -1;
    }
    
    // 调用存储层函数设置准备状态
    if (room_store_set_player_ready(room_id, uid, ready) != 0) {
        LOG_ERROR("room_service_player_ready: 设置准备状态失败, room_id=%lu, uid=%lu", room_id, uid);
        return -1;
    }
    
    LOG_DEBUG("room_service_player_ready: 设置准备状态成功, room_id=%lu, uid=%lu, ready=%s", 
              room_id, uid, ready ? "true" : "false");
    return 0;
}





void handle_room_create(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_room_create: 开始处理创建房间请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_room_create: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 name 字段
    cJSON *name_json = cJSON_GetObjectItemCaseSensitive(json, "name");
    if (!name_json || !cJSON_IsString(name_json) || !name_json->valuestring) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 name 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 在删除JSON之前复制字符串，因为cJSON_Delete会释放所有内存
    const char *name_ptr = name_json->valuestring;
    char *name = strdup(name_ptr);
    if (!name) {
        cJSON_Delete(json);
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"内存分配失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 is_private 字段（可选，默认为false）
    bool is_private = false;
    cJSON *is_private_json = cJSON_GetObjectItemCaseSensitive(json, "is_private");
    if (is_private_json && cJSON_IsBool(is_private_json)) {
        is_private = cJSON_IsTrue(is_private_json);
    }
    
    // 释放 JSON 对象（注意：name 已经保存了字符串的副本）
    cJSON_Delete(json);
    
    // 创建房间
    uint64_t room_id = room_service_create(uid, name, is_private);
    
    // 释放复制的字符串
    free(name);
    if (room_id == 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"创建房间失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取房间信息
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"获取房间信息失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 转换为 JSON
    cJSON *room_json = room_to_json(&room);
    if (!room_json) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"生成房间JSON失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    char *json_body = cJSON_Print(room_json);
    cJSON_Delete(room_json);
    
    if (!json_body) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"序列化房间信息失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 设置响应
    res->status_code = 200;
    res->status_message = "OK";
    res->body = json_body;
    res->content_length = (int)strlen(json_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_room_create: 创建房间成功, uid=%lu, room_id=%lu", uid, room_id);
}

// 创建测试房间（自动添加3个玩家，设置测试牌，自动开始游戏）
void handle_room_create_test(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_room_create_test: 开始处理创建测试房间请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 创建测试房间（名称固定为"测试房间"）
    uint64_t room_id = room_service_create(uid, "测试房间", false);
    if (room_id == 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"创建测试房间失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    LOG_INFO("handle_room_create_test: 测试房间创建成功, room_id=%lu, uid=%lu", room_id, uid);
    
    // 获取房间信息
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"获取房间信息失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 转换为 JSON
    cJSON *room_json = room_to_json(&room);
    if (!room_json) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"生成房间JSON失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    char *json_body = cJSON_Print(room_json);
    cJSON_Delete(room_json);
    
    if (!json_body) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"序列化房间信息失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 设置响应
    res->status_code = 200;
    res->status_message = "OK";
    res->body = json_body;
    res->content_length = (int)strlen(json_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_room_create_test: 测试房间创建成功（等待3个玩家加入后开始游戏）, room_id=%lu, uid=%lu", room_id, uid);
}

void handle_room_get_list(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_room_get_list: 开始处理获取房间列表请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取page参数（从请求体或查询参数，这里假设从请求体）
    int page = 1;
    if (req->body) {
        cJSON *json = cJSON_Parse(req->body);
        if (json) {
            cJSON *page_json = cJSON_GetObjectItemCaseSensitive(json, "page");
            if (page_json && cJSON_IsNumber(page_json)) {
                page = (int)page_json->valuedouble;
                if (page < 1) {
                    page = 1;
                }
            }
            cJSON_Delete(json);
        }
    }
    
    // 获取房间列表
    RoomList *room_list = NULL;
    int result = room_service_list_public(&room_list, page);
    if (result != 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"获取房间列表失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 转换为 JSON
    cJSON *room_list_json = room_list_to_json(room_list);
    if (!room_list_json) {
        room_store_free_room_list(room_list);
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"生成房间列表JSON失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    char *json_body = cJSON_Print(room_list_json);
    cJSON_Delete(room_list_json);
    room_store_free_room_list(room_list);
    
    if (!json_body) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"序列化房间列表失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 设置响应
    res->status_code = 200;
    res->status_message = "OK";
    res->body = json_body;
    res->content_length = (int)strlen(json_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_room_get_list: 获取房间列表成功, uid=%lu, page=%d", uid, page);
}
void handle_room_leave(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_room_leave: 开始处理离开房间请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_room_leave: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 room_id 字段
    cJSON *room_id_json = cJSON_GetObjectItemCaseSensitive(json, "room_id");
    if (!room_id_json || !cJSON_IsNumber(room_id_json)) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 room_id 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    uint64_t room_id = (uint64_t)room_id_json->valuedouble;
    cJSON_Delete(json);
    
    // 离开房间
    int result = room_service_leave(room_id, uid);
    if (result != 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"离开房间失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 成功
    res->status_code = 200;
    res->status_message = "OK";
    char *success_body = "{\"code\":200,\"message\":\"离开房间成功\"}";
    res->body = strdup(success_body);
    res->content_length = (int)strlen(success_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_room_leave: 离开房间成功, uid=%lu, room_id=%lu", uid, room_id);
}
void handle_room_update(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_room_update: 开始处理更新房间信息请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_room_update: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 room_id 字段
    cJSON *room_id_json = cJSON_GetObjectItemCaseSensitive(json, "room_id");
    if (!room_id_json || !cJSON_IsNumber(room_id_json)) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 room_id 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    uint64_t room_id = (uint64_t)room_id_json->valuedouble;
    
    // 获取房间信息并检查是否是房主
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        cJSON_Delete(json);
        res->status_code = 404;
        res->status_message = "Not Found";
        char *error_body = "{\"code\":404,\"message\":\"房间不存在\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    if (room.owner_id != uid) {
        cJSON_Delete(json);
        res->status_code = 403;
        res->status_message = "Forbidden";
        char *error_body = "{\"code\":403,\"message\":\"只有房主才能更新房间信息\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 更新房间信息（支持更新name和is_private）
    bool updated = false;
    
    cJSON *name_json = cJSON_GetObjectItemCaseSensitive(json, "name");
    if (name_json && cJSON_IsString(name_json) && name_json->valuestring) {
        strncpy(room.name, name_json->valuestring, sizeof(room.name) - 1);
        room.name[sizeof(room.name) - 1] = '\0';
        updated = true;
    }
    
    cJSON *is_private_json = cJSON_GetObjectItemCaseSensitive(json, "is_private");
    if (is_private_json && cJSON_IsBool(is_private_json)) {
        room.is_private = cJSON_IsTrue(is_private_json);
        updated = true;
    }
    
    cJSON_Delete(json);
    
    if (!updated) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"没有提供可更新的字段\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 更新房间
    if (room_store_update(room_id, &room) != 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"更新房间信息失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取更新后的房间信息
    if (room_store_get(room_id, &room) != 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"获取更新后的房间信息失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 转换为 JSON
    cJSON *room_json = room_to_json(&room);
    if (!room_json) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"生成房间JSON失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    char *json_body = cJSON_Print(room_json);
    cJSON_Delete(room_json);
    
    if (!json_body) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"序列化房间信息失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 设置响应
    res->status_code = 200;
    res->status_message = "OK";
    res->body = json_body;
    res->content_length = (int)strlen(json_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_room_update: 更新房间信息成功, uid=%lu, room_id=%lu", uid, room_id);
}
void handle_room_search(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_room_search: 开始处理搜索房间请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_room_search: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    RoomList *room_list = NULL;
    int result = -1;
    char *name_copy = NULL;  // 用于保存复制的房间名称
    
    // 检查是否有name字段
    cJSON *name_json = cJSON_GetObjectItemCaseSensitive(json, "name");
    if (name_json && cJSON_IsString(name_json) && name_json->valuestring) {
        // 在删除JSON之前复制字符串，因为cJSON_Delete会释放所有内存
        name_copy = strdup(name_json->valuestring);
        if (!name_copy) {
            cJSON_Delete(json);
            res->status_code = 500;
            res->status_message = "Internal Server Error";
            char *error_body = "{\"code\":500,\"message\":\"内存分配失败\"}";
            res->body = strdup(error_body);
            res->content_length = (int)strlen(error_body);
            add_response_header(res, "Content-Type", "application/json");
            return;
        }
        // 使用search_by_name
        result = room_service_search_by_name(name_copy, &room_list);
    } else {
        // 检查是否有count字段
        cJSON *count_json = cJSON_GetObjectItemCaseSensitive(json, "count");
        if (count_json && cJSON_IsNumber(count_json)) {
            int room_number = (int)count_json->valuedouble;
            result = room_service_search_by_count(room_number, &room_list);
        } else {
            cJSON_Delete(json);
            res->status_code = 400;
            res->status_message = "Bad Request";
            char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 name 或 count\"}";
            res->body = strdup(error_body);
            res->content_length = (int)strlen(error_body);
            add_response_header(res, "Content-Type", "application/json");
            return;
        }
    }
    
    // 释放 JSON 对象（注意：name_copy 已经保存了字符串的副本）
    cJSON_Delete(json);
    
    // 释放复制的字符串
    if (name_copy) {
        free(name_copy);
    }
    
    if (result != 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"搜索房间失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 转换为 JSON
    cJSON *room_list_json = room_list_to_json(room_list);
    if (!room_list_json) {
        room_store_free_room_list(room_list);
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"生成房间列表JSON失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    char *json_body = cJSON_Print(room_list_json);
    cJSON_Delete(room_list_json);
    room_store_free_room_list(room_list);
    
    if (!json_body) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"序列化房间列表失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 设置响应
    res->status_code = 200;
    res->status_message = "OK";
    res->body = json_body;
    res->content_length = (int)strlen(json_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_room_search: 搜索房间成功, uid=%lu", uid);
}
void handle_room_get_room(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_room_get_room: 开始处理获取房间信息请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_room_get_room: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 room_id 字段
    cJSON *room_id_json = cJSON_GetObjectItemCaseSensitive(json, "room_id");
    if (!room_id_json || !cJSON_IsNumber(room_id_json)) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 room_id 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    uint64_t room_id = (uint64_t)room_id_json->valuedouble;
    cJSON_Delete(json);
    
    // 获取房间信息
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        res->status_code = 404;
        res->status_message = "Not Found";
        char *error_body = "{\"code\":404,\"message\":\"房间不存在\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 转换为 JSON
    cJSON *room_json = room_to_json(&room);
    if (!room_json) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"生成房间JSON失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    char *json_body = cJSON_Print(room_json);
    cJSON_Delete(room_json);
    
    if (!json_body) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"序列化房间信息失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 设置响应
    res->status_code = 200;
    res->status_message = "OK";
    res->body = json_body;
    res->content_length = (int)strlen(json_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_room_get_room: 获取房间信息成功, uid=%lu, room_id=%lu", uid, room_id);
}
void handle_room_invite_friend(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_room_invite_friend: 开始处理邀请好友加入房间请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_room_invite_friend: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 room_id 和 friend_id 字段
    cJSON *room_id_json = cJSON_GetObjectItemCaseSensitive(json, "room_id");
    cJSON *friend_id_json = cJSON_GetObjectItemCaseSensitive(json, "friend_id");
    
    if (!room_id_json || !cJSON_IsNumber(room_id_json) || 
        !friend_id_json || !cJSON_IsNumber(friend_id_json)) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 room_id 或 friend_id 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    uint64_t room_id = (uint64_t)room_id_json->valuedouble;
    uint64_t friend_id = (uint64_t)friend_id_json->valuedouble;
    cJSON_Delete(json);
    
    // 检查房间是否存在
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        res->status_code = 404;
        res->status_message = "Not Found";
        char *error_body = "{\"code\":404,\"message\":\"房间不存在\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查用户是否在房间中
    bool user_in_room = false;
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == uid) {
            user_in_room = true;
            break;
        }
    }
    
    if (!user_in_room) {
        res->status_code = 403;
        res->status_message = "Forbidden";
        char *error_body = "{\"code\":403,\"message\":\"您不在房间中，无法邀请好友\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查是否是好友关系
    if (!friend_store_exists(uid, friend_id)) {
        res->status_code = 403;
        res->status_message = "Forbidden";
        char *error_body = "{\"code\":403,\"message\":\"不是好友关系，无法邀请\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查好友是否已在房间中
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == friend_id) {
            res->status_code = 400;
            res->status_message = "Bad Request";
            char *error_body = "{\"code\":400,\"message\":\"好友已在房间中\"}";
            res->body = strdup(error_body);
            res->content_length = (int)strlen(error_body);
            add_response_header(res, "Content-Type", "application/json");
            return;
        }
    }
    
    // 检查房间是否已满
    if (room.is_full || room.player_count >= MAX_ROOM_PLAYERS) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"房间已满，无法邀请\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 发送邀请消息（使用特殊格式的消息）
    char invite_message[256];
    snprintf(invite_message, sizeof(invite_message), "{\"type\":\"room_invite\",\"room_id\":%lu}", room_id);
    
    if (friend_service_send_message(uid, friend_id, invite_message) != 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"发送邀请消息失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 成功
    res->status_code = 200;
    res->status_message = "OK";
    char *success_body = "{\"code\":200,\"message\":\"邀请消息发送成功\"}";
    res->body = strdup(success_body);
    res->content_length = (int)strlen(success_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_room_invite_friend: 邀请好友成功, uid=%lu, room_id=%lu, friend_id=%lu", uid, room_id, friend_id);
}
void handle_room_accept_invite(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_room_accept_invite: 开始处理接受邀请加入房间请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_room_accept_invite: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 room_id 字段
    cJSON *room_id_json = cJSON_GetObjectItemCaseSensitive(json, "room_id");
    if (!room_id_json || !cJSON_IsNumber(room_id_json)) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 room_id 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    uint64_t room_id = (uint64_t)room_id_json->valuedouble;
    cJSON_Delete(json);
    
    // 加入房间
    int result = room_service_join(room_id, uid);
    if (result != 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"加入房间失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取房间信息
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"获取房间信息失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 转换为 JSON
    cJSON *room_json = room_to_json(&room);
    if (!room_json) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"生成房间JSON失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    char *json_body = cJSON_Print(room_json);
    cJSON_Delete(room_json);
    
    if (!json_body) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"序列化房间信息失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 设置响应
    res->status_code = 200;
    res->status_message = "OK";
    res->body = json_body;
    res->content_length = (int)strlen(json_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_room_accept_invite: 接受邀请加入房间成功, uid=%lu, room_id=%lu", uid, room_id);
}
void handle_room_send_message(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_room_send_message: 开始处理发送房间消息请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_room_send_message: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 room_id 和 message 字段
    cJSON *room_id_json = cJSON_GetObjectItemCaseSensitive(json, "room_id");
    cJSON *message_json = cJSON_GetObjectItemCaseSensitive(json, "message");
    
    if (!room_id_json || !cJSON_IsNumber(room_id_json) || 
        !message_json || !cJSON_IsString(message_json) || !message_json->valuestring) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 room_id 或 message 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    uint64_t room_id = (uint64_t)room_id_json->valuedouble;
    
    // 在删除JSON之前复制字符串，因为cJSON_Delete会释放所有内存
    const char *message_ptr = message_json->valuestring;
    char *message = strdup(message_ptr);
    if (!message) {
        cJSON_Delete(json);
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"内存分配失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 释放 JSON 对象（注意：message 已经保存了字符串的副本）
    cJSON_Delete(json);
    
    // 发送房间消息
    int result = room_service_chat(room_id, uid, message);
    
    // 释放复制的字符串
    free(message);
    if (result != 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"发送消息失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 成功
    res->status_code = 200;
    res->status_message = "OK";
    char *success_body = "{\"code\":200,\"message\":\"消息发送成功\"}";
    res->body = strdup(success_body);
    res->content_length = (int)strlen(success_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_room_send_message: 发送房间消息成功, uid=%lu, room_id=%lu", uid, room_id);
}

// 获取房间消息
void handle_room_get_messages(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_room_get_messages: 开始处理获取房间消息请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 从请求体获取room_id和since
    uint64_t room_id = 0;
    uint64_t since_timestamp = 0;
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_room_get_messages: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 room_id 和 since 字段
    cJSON *room_id_json = cJSON_GetObjectItemCaseSensitive(json, "room_id");
    cJSON *since_json = cJSON_GetObjectItemCaseSensitive(json, "since");
    
    if (!room_id_json || !cJSON_IsNumber(room_id_json)) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 room_id 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    room_id = (uint64_t)room_id_json->valuedouble;
    if (since_json && cJSON_IsNumber(since_json)) {
        since_timestamp = (uint64_t)since_json->valuedouble;
    }
    
    cJSON_Delete(json);
    
    // 检查房间是否存在
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        res->status_code = 404;
        res->status_message = "Not Found";
        char *error_body = "{\"code\":404,\"message\":\"房间不存在\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查用户是否在房间中
    bool user_in_room = false;
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == uid) {
            user_in_room = true;
            break;
        }
    }
    
    if (!user_in_room) {
        res->status_code = 403;
        res->status_message = "Forbidden";
        char *error_body = "{\"code\":403,\"message\":\"您不在房间中，无法获取消息\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取新消息
    RoomMessageList *message_list = NULL;
    if (room_message_store_get_new(room_id, since_timestamp, &message_list) != 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"获取消息失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 转换为JSON响应
    cJSON *response_json = cJSON_CreateObject();
    if (!response_json) {
        room_message_store_free_list(message_list);
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"生成JSON失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    cJSON *messages_array = cJSON_CreateArray();
    if (!messages_array) {
        cJSON_Delete(response_json);
        room_message_store_free_list(message_list);
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"创建消息数组失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 添加消息到数组
    uint32_t msg_count = message_list ? message_list->message_count : 0;
    for (uint32_t i = 0; i < msg_count; i++) {
        cJSON *msg_json = cJSON_CreateObject();
        if (!msg_json) {
            continue;
        }
        
        cJSON_AddNumberToObject(msg_json, "uid", (double)message_list->messages[i].uid);
        cJSON_AddStringToObject(msg_json, "user_name", message_list->messages[i].user_name);
        cJSON_AddStringToObject(msg_json, "message", message_list->messages[i].message);
        cJSON_AddNumberToObject(msg_json, "timestamp", (double)message_list->messages[i].timestamp);

        cJSON_AddItemToArray(messages_array, msg_json);
    }

    cJSON_AddItemToObject(response_json, "messages", messages_array);
    cJSON_AddNumberToObject(response_json, "count", msg_count);
    
    // 释放消息列表
    room_message_store_free_list(message_list);
    
    char *json_body = cJSON_Print(response_json);
    cJSON_Delete(response_json);
    
    if (!json_body) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"序列化消息失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 设置响应
    res->status_code = 200;
    res->status_message = "OK";
    res->body = json_body;
    res->content_length = (int)strlen(json_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_room_get_messages: 获取房间消息成功, uid=%lu, room_id=%lu, count=%u", 
             uid, room_id, msg_count);
}

void handle_room_add_friend(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_room_add_friend: 开始处理在房间内添加好友请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_room_add_friend: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 room_id 和 friend_id 字段
    cJSON *room_id_json = cJSON_GetObjectItemCaseSensitive(json, "room_id");
    cJSON *friend_id_json = cJSON_GetObjectItemCaseSensitive(json, "friend_id");
    
    if (!room_id_json || !cJSON_IsNumber(room_id_json) || 
        !friend_id_json || !cJSON_IsNumber(friend_id_json)) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 room_id 或 friend_id 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    uint64_t room_id = (uint64_t)room_id_json->valuedouble;
    uint64_t friend_id = (uint64_t)friend_id_json->valuedouble;
    cJSON_Delete(json);
    
    // 在房间内添加好友
    int result = room_service_add_friend(room_id, uid, friend_id);
    if (result != 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"添加好友失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 成功
    res->status_code = 200;
    res->status_message = "OK";
    char *success_body = "{\"code\":200,\"message\":\"好友请求发送成功\"}";
    res->body = strdup(success_body);
    res->content_length = (int)strlen(success_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_room_add_friend: 在房间内添加好友成功, uid=%lu, room_id=%lu, friend_id=%lu", uid, room_id, friend_id);
}
void handle_room_player_ready(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_room_player_ready: 开始处理玩家准备请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_room_player_ready: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 room_id 和 ready 字段
    cJSON *room_id_json = cJSON_GetObjectItemCaseSensitive(json, "room_id");
    cJSON *ready_json = cJSON_GetObjectItemCaseSensitive(json, "ready");
    
    if (!room_id_json || !cJSON_IsNumber(room_id_json) || 
        !ready_json || !cJSON_IsBool(ready_json)) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 room_id 或 ready 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    uint64_t room_id = (uint64_t)room_id_json->valuedouble;
    bool ready = cJSON_IsTrue(ready_json);
    cJSON_Delete(json);
    
    LOG_INFO("handle_room_player_ready: 收到准备状态请求, uid=%lu (从token解析), room_id=%lu, ready=%s", 
             uid, room_id, ready ? "true" : "false");
    
    // 设置玩家准备状态
    int result = room_service_player_ready(room_id, uid, ready);
    if (result != 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"设置准备状态失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 成功
    res->status_code = 200;
    res->status_message = "OK";
    char *success_body = "{\"code\":200,\"message\":\"准备状态设置成功\"}";
    res->body = strdup(success_body);
    res->content_length = (int)strlen(success_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_room_player_ready: 玩家准备状态设置成功, uid=%lu, room_id=%lu, ready=%s", 
             uid, room_id, ready ? "true" : "false");
}

void handle_room_join(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_room_join: 开始处理加入房间请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_room_join: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 room_id 字段
    cJSON *room_id_json = cJSON_GetObjectItemCaseSensitive(json, "room_id");
    if (!room_id_json || !cJSON_IsNumber(room_id_json)) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 room_id 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    uint64_t room_id = (uint64_t)room_id_json->valuedouble;
    cJSON_Delete(json);
    
    // 获取房间信息
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        res->status_code = 404;
        res->status_message = "Not Found";
        char *error_body = "{\"code\":404,\"message\":\"房间不存在\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查房间是否是私人的（私人房间需要通过邀请加入）
    if (room.is_private) {
        res->status_code = 403;
        res->status_message = "Forbidden";
        char *error_body = "{\"code\":403,\"message\":\"私人房间需要通过邀请加入\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查用户是否已在房间中
    bool user_in_room = false;
    for (int i = 0; i < room.player_count; i++) {
        if (room.player_ids[i] == uid) {
            user_in_room = true;
            break;
        }
    }
    
    if (user_in_room) {
        // 用户已在房间中，直接返回房间信息
        cJSON *room_json = room_to_json(&room);
        if (!room_json) {
            res->status_code = 500;
            res->status_message = "Internal Server Error";
            char *error_body = "{\"code\":500,\"message\":\"生成房间JSON失败\"}";
            res->body = strdup(error_body);
            res->content_length = (int)strlen(error_body);
            add_response_header(res, "Content-Type", "application/json");
            return;
        }
        
        char *json_body = cJSON_Print(room_json);
        cJSON_Delete(room_json);
        
        if (!json_body) {
            res->status_code = 500;
            res->status_message = "Internal Server Error";
            char *error_body = "{\"code\":500,\"message\":\"序列化房间信息失败\"}";
            res->body = strdup(error_body);
            res->content_length = (int)strlen(error_body);
            add_response_header(res, "Content-Type", "application/json");
            return;
        }
        
        res->status_code = 200;
        res->status_message = "OK";
        res->body = json_body;
        res->content_length = (int)strlen(json_body);
        add_response_header(res, "Content-Type", "application/json");
        
        LOG_INFO("handle_room_join: 用户已在房间中, uid=%lu, room_id=%lu", uid, room_id);
        return;
    }
    
    // 加入房间
    int result = room_service_join(room_id, uid);
    if (result != 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"加入房间失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取更新后的房间信息
    if (room_store_get(room_id, &room) != 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"获取房间信息失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 转换为 JSON
    cJSON *room_json = room_to_json(&room);
    if (!room_json) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"生成房间JSON失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    char *json_body = cJSON_Print(room_json);
    cJSON_Delete(room_json);
    
    if (!json_body) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"序列化房间信息失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 设置响应
    res->status_code = 200;
    res->status_message = "OK";
    res->body = json_body;
    res->content_length = (int)strlen(json_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_room_join: 加入房间成功, uid=%lu, room_id=%lu", uid, room_id);
}

// 开始游戏（仅房主可调用）
void handle_room_start_game(HttpRequest *req, HttpResponse *res) {
    LOG_INFO("handle_room_start_game: 开始处理开始游戏请求");
    
    // 从请求中获取用户ID
    uint64_t uid = auth_service_get_uid_from_request(req);
    if (uid == 0) {
        res->status_code = 401;
        res->status_message = "Unauthorized";
        char *error_body = "{\"code\":401,\"message\":\"未提供认证token或token无效\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查请求体是否为空
    if (!req->body) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"请求体为空\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 解析 JSON
    cJSON *json = cJSON_Parse(req->body);
    if (!json) {
        const char *error_ptr = cJSON_GetErrorPtr();
        LOG_ERROR("handle_room_start_game: JSON 解析失败: %s", error_ptr ? error_ptr : "未知错误");
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"JSON 格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 获取 room_id 字段
    cJSON *room_id_json = cJSON_GetObjectItemCaseSensitive(json, "room_id");
    if (!room_id_json || !cJSON_IsNumber(room_id_json)) {
        cJSON_Delete(json);
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"缺少必要的字段 room_id 或格式错误\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    uint64_t room_id = (uint64_t)room_id_json->valuedouble;
    cJSON_Delete(json);
    
    LOG_INFO("handle_room_start_game: 收到开始游戏请求, uid=%lu, room_id=%lu", uid, room_id);
    
    // 获取房间信息
    Room room = {0};
    if (room_store_get(room_id, &room) != 0) {
        res->status_code = 404;
        res->status_message = "Not Found";
        char *error_body = "{\"code\":404,\"message\":\"房间不存在\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 验证是否是房主
    if (room.owner_id != uid) {
        res->status_code = 403;
        res->status_message = "Forbidden";
        char *error_body = "{\"code\":403,\"message\":\"只有房主可以开始游戏\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查是否所有玩家都准备好
    if (!room_store_all_players_ready(room_id)) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"不是所有玩家都准备好\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查游戏是否已开始
    if (room.is_started) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"游戏已开始\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 检查房间是否满员
    if (room.player_count != 3) {
        res->status_code = 400;
        res->status_message = "Bad Request";
        char *error_body = "{\"code\":400,\"message\":\"房间未满员，无法开始游戏\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 初始化游戏（发牌）
    if (game_service_start(room_id) != 0) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"游戏初始化失败，请稍后重试\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 如果是测试房间，设置测试牌（覆盖随机发牌结果）
    if (strcmp(room.name, "测试房间") == 0) {
        LOG_INFO("handle_room_start_game: 检测到测试房间，设置测试牌, room_id=%lu", room_id);
        
        // 设置测试牌（预设的测试牌配置）
        // 玩家0：包含对10(29,30)和对7(17,18)，用于测试对10压对7
        uint8_t test_player_cards[3][17] = {
            // 玩家0：对10和对7，以及其他牌
            {29, 30, 17, 18, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13},  // 对10(29,30)和对7(17,18)
            // 玩家1：其他牌
            {21, 22, 23, 24, 25, 26, 27, 28, 33, 34, 35, 36, 37, 38, 39, 40, 41},
            // 玩家2：其他牌
            {42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 14, 15, 16, 19, 20, 31}
        };
        int test_player_card_counts[3] = {17, 17, 17};
        uint8_t test_bottom_cards[3] = {32, 53, 54};  // 底牌：10, 小王, 大王
        
        if (game_service_set_test_cards(room_id, test_player_cards, test_player_card_counts, test_bottom_cards) != 0) {
            LOG_WARN("handle_room_start_game: 设置测试牌失败, room_id=%lu", room_id);
            // 不返回错误，继续执行（因为游戏已经开始）
        } else {
            LOG_INFO("handle_room_start_game: 测试牌设置成功, room_id=%lu", room_id);
        }
    }
    
    // 更新房间状态
    room.is_started = true;
    room.updated_at = time(NULL);
    if (room_store_update(room_id, &room) != 0) {
        LOG_ERROR("handle_room_start_game: 更新房间状态失败, room_id=%lu", room_id);
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"更新房间状态失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    // 构建成功响应，包含 WebSocket 连接信息
    cJSON *response_json = cJSON_CreateObject();
    cJSON_AddNumberToObject(response_json, "code", 200);
    cJSON_AddStringToObject(response_json, "message", "游戏已开始");
    cJSON_AddBoolToObject(response_json, "game_started", true);
    
    // 构建 WebSocket URL
    char ws_url[256];
    if (config_get_websocket_url(ws_url, sizeof(ws_url), room_id) < 0) {
        LOG_ERROR("构建WebSocket URL失败");
        cJSON_Delete(response_json);
        res->status_code = 500;
        char *error_body = "{\"code\":500,\"message\":\"生成响应失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    cJSON_AddStringToObject(response_json, "ws_url", ws_url);
    
    char *response_body = cJSON_Print(response_json);
    cJSON_Delete(response_json);
    
    if (!response_body) {
        res->status_code = 500;
        res->status_message = "Internal Server Error";
        char *error_body = "{\"code\":500,\"message\":\"生成响应失败\"}";
        res->body = strdup(error_body);
        res->content_length = (int)strlen(error_body);
        add_response_header(res, "Content-Type", "application/json");
        return;
    }
    
    res->status_code = 200;
    res->status_message = "OK";
    res->body = response_body;
    res->content_length = (int)strlen(response_body);
    add_response_header(res, "Content-Type", "application/json");
    
    LOG_INFO("handle_room_start_game: 游戏开始成功, uid=%lu, room_id=%lu", uid, room_id);
}