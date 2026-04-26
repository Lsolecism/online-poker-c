# Online Poker (斗地主)

基于 C 语言后端 + Vue 3 前端的在线斗地主游戏。

## 项目结构

```
online-poker-c/
├── backend/              # C 语言后端
│   ├── CMakeLists.txt    # CMake 构建配置
│   ├── src/
│   │   ├── main.c        # 入口
│   │   ├── core/         # 服务器核心（epoll、线程池、连接管理）
│   │   ├── network/      # HTTP/WebSocket 处理
│   │   ├── service/      # 业务逻辑（用户、房间、游戏、好友）
│   │   ├── storage/      # 数据存储（JSON 文件持久化）
│   │   ├── router/       # 路由分发
│   │   └── utils/        # 工具（日志、配置、加密、LRU缓存、WAL）
│   ├── tests/            # 测试脚本与压测工具
│   └── data/             # 运行时数据目录
├── frontend/             # Vue 3 前端
│   ├── src/
│   │   ├── pages/        # 页面组件
│   │   ├── components/   # 通用组件
│   │   ├── stores/       # Pinia 状态管理
│   │   ├── utils/        # API 工具函数
│   │   └── assets/       # 静态资源（扑克牌、头像、背景）
│   ├── vite.config.js
│   └── package.json
└── .gitignore
```

## 技术栈

**后端：**
- C11 + CMake
- epoll 多路复用 + 线程池
- WebSocket (RFC 6455)
- OpenSSL（密码加密）
- cJSON（JSON 解析）
- 自研 WAL 日志恢复

**前端：**
- Vue 3 (Composition API)
- Vite 7
- Pinia 状态管理
- GSAP 动画
- 原生 WebSocket

## 快速开始

### 后端

```bash
cd backend
mkdir build && cd build
cmake ..
make
./puker
```

### 前端

```bash
cd frontend
npm install
npm run dev
```

## API 端点

| 方法 | 路径 | 说明 |
|------|------|------|
| POST | /api/user/register | 用户注册 |
| POST | /api/user/login | 用户登录 |
| GET | /api/user/profile | 获取用户信息 |
| POST | /api/lobby/rooms | 房间列表 |
| POST | /api/lobby/create | 创建房间 |
| POST | /api/room/join | 加入房间 |
| WS | /ws | WebSocket 游戏通信 |
