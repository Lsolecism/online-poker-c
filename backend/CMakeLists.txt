cmake_minimum_required(VERSION 4.1)
project(puker C)

set(CMAKE_C_STANDARD 11)

# 查找 OpenSSL 库（用于密码加密）
find_package(OpenSSL REQUIRED)

# 查找 cJSON 库（用于JSON解析）
find_package(PkgConfig REQUIRED)
pkg_check_modules(CJSON REQUIRED libcjson)
add_executable(puker src/main.c
        src/main.c
        src/core/server.c
        src/core/server.h
        src/core/connection.c
        src/core/connection.h
        src/core/thread_pool.c
        src/core/thread_pool.h
        src/storage/user_store.c
        src/storage/user_store.h
        src/storage/room_store.c
        src/storage/room_store.h
        src/storage/chat_store.c
        src/storage/chat_store.h
        src/storage/friend_store.c
        src/storage/friend_store.h
        src/router/router.c
        src/router/router.h
        src/service/user_service.c
        src/service/user_service.h
        src/service/game_service.c
        src/service/game_service.h
        src/service/room_service.c
        src/service/room_service.h
        src/service/friend_service.c
        src/service/friend_service.h
        src/service/websocket_service.c
        src/service/websocket_service.h
        src/utils/log.c
        src/utils/log.h
        src/utils/config.c
        src/utils/config.h
        src/utils/lru_cache.c
        src/utils/lru_cache.h
        src/network/http_handler.c
        src/network/http_handler.h
        src/network/http_reader.c
        src/network/http_reader.h
        src/network/websocket_handler.c
        src/network/websocket_handler.h
        src/network/buffer.c
        src/network/buffer.h
        src/network/epoll_handler.c
        src/network/epoll_handler.h
        src/utils/wal.c
        src/utils/wal.h
        src/utils/wal_recovery.c
        src/utils/wal_recovery.h
        src/service/auth_service.c
        src/service/auth_service.h
        src/utils/token.c
        src/utils/token.h
        src/utils/encrypt.c
        src/storage/room_message_store.c
        src/storage/room_message_store.h
)

# 链接 OpenSSL 库
target_link_libraries(puker OpenSSL::SSL OpenSSL::Crypto)

# 链接 cJSON 库
target_include_directories(puker PRIVATE ${CJSON_INCLUDE_DIRS})
target_link_libraries(puker ${CJSON_LIBRARIES})
