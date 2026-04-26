//
// Created by yiyu on 2025/12/15.
//

#ifndef PUKER_USER_SERVICE_H
#define PUKER_USER_SERVICE_H

#include <cJSON.h>

#include "../storage/user_store.h"
#include <stdint.h>
#include "../network/http_handler.h"
// TODO（Service层接口，业务逻辑中的写操作需要包含WAL）
//======================基础操作=================================
int user_service_create(const char *name,const char *password,const char *email);//创建用户
int user_service_update_money(uint64_t uid, int64_t delta);//更新用户金币
int user_service_update_passwd_hash(uint64_t uid, const char *passwd_hash);//更新用户密码
int user_service_update_age(uint64_t uid, int age);//更新用户年龄
int user_service_update_phone(uint64_t uid, const char *phone);//更新用户手机号
int user_service_update_name(uint64_t uid, const char *name);//更新用户姓名
int user_service_update_sex(uint64_t uid, int sex);//更新用户性别
int user_service_update_email(uint64_t uid, const char *email);//更新用户邮箱
int user_service_update_is_deleted(uint64_t uid, bool is_deleted);//更新用户是否删除
int user_service_update_is_online(uint64_t uid,bool is_online);//更新用户是否在线
int user_service_get(uint64_t uid, User *user);// 获取用户信息
int user_service_delete(uint64_t uid);// 删除用户
bool user_service_exists(uint64_t uid);// 检查用户是否存在并且是否有效
cJSON* user_to_json(User *user);// 用户转JSON
//======================业务逻辑操作=================================
void handle_user_create(HttpRequest *req, HttpResponse *res);
void handle_user_login(HttpRequest *req, HttpResponse *res);
void handle_user_logout(HttpRequest *req, HttpResponse *res);
void handle_get_profile(HttpRequest *req, HttpResponse *res);
void handle_update_profile(HttpRequest *req, HttpResponse *res);
void handle_change_password(HttpRequest *req, HttpResponse *res);
#endif //PUKER_USER_SERVICE_H