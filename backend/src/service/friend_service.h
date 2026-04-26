//
// Created by yiyu on 2025/12/15.
//

#ifndef PUKER_FRIEND_SERVICE_H
#define PUKER_FRIEND_SERVICE_H
#include <stdint.h>
#include "../storage/friend_store.h"
#include "../storage/chat_store.h"
#include "../service/user_service.h"
#include "../network/http_handler.h"
//=======================基础操作=================================
int friend_service_send_request(uint64_t uid1, uint64_t uid2);//用户1向用户2发送好友请求
int friend_service_search_user(uint64_t uid,User *user);//搜索用户连接到user_service
int friend_service_accept_request(uint64_t uid1, uint64_t uid2);//用户1接受用户2的好友请求
int friend_service_reject_request(uint64_t uid1, uint64_t uid2);//用户1拒绝用户2的好友请求
int friend_service_remove_friend(uint64_t uid1, uint64_t uid2);//用户1删除用户2为好友
int friend_service_get_list(uint64_t uid, FriendList **list);//获取用户好友列表
int friend_service_update_remark(uint64_t uid, uint64_t friend_id, const char *remark);//更新好友备注
//=======================业务逻辑操作=================================
int friend_service_send_message(uint64_t uid1, uint64_t uid2, const char *message);//发送好友消息

// 获取好友消息记录
// 如果start_index为0，则返回uid1与uid2之间的所有消息记录，否则返回从start_index开始的消息记录 固定20条
// 返回的 PrivateChatMessageList 需要调用 chat_store_free_message_list 释放
int friend_service_get_message_history(uint64_t uid1, uint64_t uid2,
                                      PrivateChatMessageList **list,
                                      uint64_t *start_index);
// ======================工具函数============================================
// 将 FriendList 转换为 JSON 字符串（需要调用者释放返回的字符串）
char* friend_list_to_json(FriendList *list);

// ======================handler============================================
void handle_friend_get_list(HttpRequest *req, HttpResponse *res);
void handle_friend_send_request(HttpRequest *req, HttpResponse *res);
void handle_friend_accept_request(HttpRequest *req, HttpResponse *res);
void handle_friend_reject_request(HttpRequest *req, HttpResponse *res);
void handle_friend_remove(HttpRequest *req, HttpResponse *res);
void handle_friend_search(HttpRequest *req, HttpResponse *res);
void handle_friend_send_message(HttpRequest *req, HttpResponse *res);
void handle_friend_update_remark(HttpRequest *req, HttpResponse *res);
void handle_friend_get_message_history(HttpRequest *req, HttpResponse *res);


#endif //PUKER_FRIEND_SERVICE_H