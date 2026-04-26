# 快速使用指南

## 🚀 三步开始测试

### 第一步: 确保服务器运行
```bash
# 启动你的服务器
cd /home/yiyu/CLionProjects/puker
./cmake-build-debug/puker
```

### 第二步: 运行快速测试
```bash
cd /home/yiyu/CLionProjects/puker/tests
./quick-test.sh
```

### 第三步: 运行完整测试（可选）
```bash
cd /home/yiyu/CLionProjects/puker/tests
./stress-test.sh
```

## 📋 文件说明

### Shell脚本
- `quick-test.sh` - 快速测试（约1分钟）
- `stress-test.sh` - 完整压力测试（包含所有测试）
- `get-token.sh` - 获取测试token的工具
- `example-usage.sh` - 使用示例说明

### wrk Lua脚本（HTTP API测试）
- `wrk-register.lua` - 用户注册API测试
- `wrk-login.lua` - 用户登录API测试
- `wrk-profile.lua` - 获取用户信息API测试（需要token）
- `wrk-rooms.lua` - 房间列表API测试
- `wrk-create-room.lua` - 创建房间API测试（需要token）

### k6 JavaScript脚本
- `k6-websocket-test.js` - WebSocket连接压力测试

## 💡 常用命令

### 获取测试token
```bash
./get-token.sh
export TEST_TOKEN="$(./get-token.sh | grep 'Token:' | cut -d' ' -f2)"
```

### 单独测试注册API
```bash
wrk -t8 -c200 -d30s -s wrk-register.lua http://localhost:8080/api/user/register
```

### 单独测试登录API
```bash
wrk -t8 -c200 -d30s -s wrk-login.lua http://localhost:8080/api/user/login
```

### 单独测试WebSocket
```bash
k6 run k6-websocket-test.js
```

## ⚙️ 自定义配置

### 修改服务器地址
```bash
export SERVER_URL="http://your-server:8080"
export WS_URL="ws://your-server:8080"
./stress-test.sh
```

### 修改测试参数
编辑相应的脚本文件，调整并发数、持续时间等参数。

## 📊 查看测试结果

测试结果会自动保存到 `results/` 目录：
```bash
ls -la results/
cat results/test_report.txt
```

更多详细信息请查看 `README.md`。
