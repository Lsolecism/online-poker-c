//
// Created by yiyu on 2025/12/15.
//

#ifndef PUKER_ROOM_SERVICE_H
#define PUKER_ROOM_SERVICE_H
#include "../storage/room_store.h"
#include "../storage/chat_store.h"
#include "../network/http_handler.h"
#include <stdbool.h>
#include <stdint.h>

// TODO 房间的数据结构肯定要进行修改就是我们还需要确定这个人是否是准备好了的
//=======================基础操作=================================
int room_service_leave(uint64_t room_id, uint64_t uid);//玩家离开房间
int room_service_update_is_private(uint64_t room_id, bool is_private);//更新房间是否是私人房间
int room_service_update_is_full(uint64_t room_id, bool is_full);//更新房间是否满员
int room_service_update_owner_id(uint64_t room_id, uint64_t owner_id);//更新房间的房主ID
int room_service_update_player_ids(uint64_t room_id, const uint64_t *player_ids, int count);//更新房间的玩家ID与数量
//=======================业务逻辑操作=================================
// 列出第几页的所有公开房间
// 返回的 RoomList 需要调用 room_store_free_room_list 释放
int room_service_list_public(RoomList **list, int page);
// 根据房间名字搜索房间
// 返回的 RoomList 需要调用 room_store_free_room_list 释放
int room_service_search_by_name(char *room_name, RoomList **list);
// 根据房间人数搜索房间
// 返回的 RoomList 需要调用 room_store_free_room_list 释放
int room_service_search_by_count(int room_number, RoomList **list);
int room_service_chat(uint64_t room_id, uint64_t uid, const char *message);//发送房间内消息
int room_service_add_friend(uint64_t room_id,uint64_t uid, uint64_t friend_id);//在房间内添加好友
int room_service_player_ready(uint64_t room_id, uint64_t uid, bool ready);//玩家准备
//==================================================================
void handle_room_create(HttpRequest *req, HttpResponse *res);//创建房间
void handle_room_create_test(HttpRequest *req, HttpResponse *res);//创建测试房间（自动添加3个玩家，设置测试牌，自动开始游戏）
void handle_room_get_list(HttpRequest *req, HttpResponse *res);//获取房间列表,调用room_service_list_public，里面应该是有page的参数
void handle_room_leave(HttpRequest *req, HttpResponse *res);//离开房间，直接退出
void handle_room_update(HttpRequest *req, HttpResponse *res);//房主更新房间信息需要有检查id是否是房主的id
void handle_room_search(HttpRequest *req, HttpResponse *res);//有name就用search_by_name函数，有count就用search_by_count函数，二选一
void handle_room_get_room(HttpRequest *req, HttpResponse *res);//获取房间信息，包括房间内的玩家信息
void handle_room_invite_friend(HttpRequest *req, HttpResponse *res);//邀请好友加入房间
void handle_room_accept_invite(HttpRequest *req, HttpResponse *res);//接受好友邀请加入房间
void handle_room_send_message(HttpRequest *req, HttpResponse *res);//发送房间内消息
void handle_room_add_friend(HttpRequest *req, HttpResponse *res);//在房间内添加好友
void handle_room_player_ready(HttpRequest *req, HttpResponse *res);//玩家准备
void handle_room_join(HttpRequest *req, HttpResponse *res);
void handle_room_get_messages(HttpRequest *req, HttpResponse *res);//获取房间消息
void handle_room_start_game(HttpRequest *req, HttpResponse *res);//开始游戏（仅房主）
#endif //PUKER_ROOM_SERVICE_H