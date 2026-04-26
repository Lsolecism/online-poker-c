# 压力测试脚本使用指南

本目录包含用于测试 puker 前后端应用的完整压力测试工具集。

## 📋 目录结构

```
tests/
├── README.md                    # 本文件
├── METRICS_GUIDE.md            # 详细指标提取指南
├── stress-test.sh              # 综合压力测试脚本（完整测试，显示详细指标）
├── integrated-test.sh          # 集成测试脚本（🌟推荐，自动注册用户+测试+指标）
├── quick-test.sh               # 快速测试脚本（基本测试，显示详细指标）
├── prepare-test-users.sh       # 批量注册测试用户（密码固定123456）
├── get-token.sh                # 获取测试token
├── generate-report.sh          # 生成Markdown格式报告
├── utils.sh                    # 指标提取工具函数库（核心）
├── metrics-demo.sh             # 指标功能演示脚本
├── wrk-register.lua            # wrk脚本：用户注册API测试（顺序生成用户）
├── wrk-login.lua               # wrk脚本：用户登录API测试（固定账户列表）
├── wrk-login-sequential.lua    # wrk脚本：顺序账户登录测试
├── wrk-profile.lua             # wrk脚本：获取用户信息API测试
├── wrk-rooms.lua               # wrk脚本：房间列表API测试
├── wrk-create-room.lua         # wrk脚本：创建房间API测试
├── k6-websocket-test.js        # k6脚本：WebSocket连接测试
└── results/                    # 测试结果目录（自动生成）
    ├── *.txt                   # wrk原始输出
    ├── *.json                  # JSON格式指标数据
    ├── test_summary_*.txt      # 测试摘要
    └── performance_report_*.md # Markdown格式详细报告
```

## 🔧 依赖安装

### 1. 安装 wrk

```bash
# Ubuntu/Debian
sudo apt-get install wrk

# 或从源码编译
git clone https://github.com/wg/wrk.git
cd wrk
make
sudo cp wrk /usr/local/bin/
```

### 2. 安装 k6

```bash
# Linux (Debian/Ubuntu)
sudo gpg -k
sudo gpg --no-default-keyring \
  --keyring /usr/share/keyrings/k6-archive-keyring.gpg \
  --keyserver hkp://keyserver.ubuntu.com:80 \
  --recv-keys C5AD17C747E3415A3642D57D77C6C491D6AC1D69

echo "deb [signed-by=/usr/share/keyrings/k6-archive-keyring.gpg] https://dl.k6.io/deb stable main" | \
  sudo tee /etc/apt/sources.list.d/k6.list

sudo apt-get update
sudo apt-get install k6
```

### 3. 安装 curl 和 jq (可选，用于JSON处理)

```bash
sudo apt-get install curl jq
```

## 🚀 快速开始

### 方法1: 集成测试（🌟 推荐，一键完成所有测试）

```bash
cd /home/yiyu/CLionProjects/puker/tests
./integrated-test.sh
```

这个脚本会：
1. ✅ 自动注册测试用户（testuser-verdwadawdaaawdion21-50，密码123456）
2. ✅ 获取测试token
3. ✅ 运行所有压力测试
4. ✅ **自动提取并显示详细性能指标**
5. ✅ 生成汇总报告

### 方法2: 快速测试（适合快速验证）

```bash
cd /home/yiyu/CLionProjects/puker/tests
./quick-test.sh
```

这个脚本会进行基本的连接测试和API测试，**显示详细的性能指标**，大约需要1分钟。

### 方法3: 完整压力测试

```bash
cd /home/yiyu/CLionProjects/puker/tests
./stress-test.sh
```

这个脚本会执行所有测试，包括WebSocket测试，**包含详细的指标展示和性能对比表**，需要较长时间。

## 📝 单独运行测试

### 1. 基础HTTP连接测试

```bash
wrk -t4 -c100 -d30s http://localhost:8080
```

参数说明：
- `-t4`: 使用4个线程
- `-c100`: 保持100个并发连接
- `-d30s`: 持续30秒

### 2. 用户注册API测试

```bash
wrk -t8 -c200 -d60s -s wrk-register.lua http://localhost:8080/api/user/register
```

### 3. 用户登录API测试

```bash
wrk -t8 -c200 -d60s -s wrk-login.lua http://localhost:8080/api/user/login
```

### 4. 需要认证的API测试

首先获取token：

```bash
# 登录获取token
TOKEN=$(curl -s -X POST http://localhost:8080/api/user/login \
  -H "Content-Type: application/json" \
  -d '{"email":"test@example.com","password":"test123"}' \
  | jq -r '.token')

# 设置环境变量
export TEST_TOKEN="$TOKEN"

# 运行测试
wrk -t8 -c200 -d60s -s wrk-profile.lua http://localhost:8080/api/user/profile
```

### 5. WebSocket连接测试

```bash
# 基本测试
k6 run k6-websocket-test.js

# 自定义服务器地址
SERVER_URL=http://localhost:8080 WS_URL=ws://localhost:8080 k6 run k6-websocket-test.js

# 自定义并发数和持续时间（修改k6-websocket-test.js中的options）
```

## ⚙️ 配置参数

### 环境变量

测试脚本支持以下环境变量：

```bash
# 服务器地址（默认: http://localhost:8080）
export SERVER_URL="http://localhost:8080"

# WebSocket地址（默认: ws://localhost:8080）
export WS_URL="ws://localhost:8080"

# 测试token（用于需要认证的API）
export TEST_TOKEN="your-token-here"
```

### 修改测试参数

#### 修改 wrk 参数

编辑测试脚本中的 wrk 命令，调整以下参数：
- `-t`: 线程数（建议：CPU核心数）
- `-c`: 并发连接数（根据服务器性能调整）
- `-d`: 持续时间（如：30s, 1m, 5m）

#### 修改 k6 测试参数

编辑 `k6-websocket-test.js` 文件中的 `options` 对象：

```javascript
export let options = {
  stages: [
    { duration: '30s', target: 50 },   // 30秒内增加到50个连接
    { duration: '1m', target: 50 },    // 保持50个连接1分钟
    { duration: '30s', target: 100 },  // 增加到100个连接
    { duration: '1m', target: 100 },   // 保持100个连接1分钟
    { duration: '30s', target: 0 },    // 逐渐减少到0
  ],
  thresholds: {
    'http_req_duration': ['p(95)<500'], // 95%的请求应在500ms内
  },
};
```

## 📊 详细的性能指标展示

### 🆕 新增功能

所有测试脚本现在都会**自动提取并显示详细的性能指标**，包括：

#### wrk 测试指标：
- ✅ **QPS (每秒请求数)** - Requests/sec
- ✅ **总请求数** - Total requests  
- ✅ **测试配置** - 线程数、连接数、测试时长
- ✅ **延迟统计** - 平均值、标准差、最大值、分布百分比
- ✅ **吞吐量统计** - 每个线程的Req/Sec统计
- ✅ **网络传输** - 总传输量、传输速率
- ✅ **成功率** - 自动计算（基于错误响应数）
- ✅ **错误响应数** - Non-2xx or 3xx responses

#### k6 测试指标：
- ✅ **HTTP请求总数**、**延迟统计**（平均值、最小值、最大值、P90、P95）
- ✅ **WebSocket连接时间**、**消息统计**
- ✅ **数据传输统计**、**成功率/失败率**

#### 输出格式：
- 📺 **终端彩色输出** - 详细展示所有指标
- 📄 **JSON格式文件** - 便于程序处理和分析
- 📝 **Markdown报告** - 便于文档化

### wrk 输出示例（详细指标展示）

运行测试后，你会看到类似以下的详细输出：

```
━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
测试: 用户注册API测试
━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
📋 测试配置:
   线程数:   4
   连接数:   100
   时长:     30 seconds

📊 QPS (每秒请求数):     2234.56 requests/sec
📈 总请求数:            66234 requests
   成功请求:          66111 requests
   失败请求:          123 requests

⏳ 延迟统计 (Latency):
   平均值:   89.45ms
   标准差:   12.34ms
   最大值:   234.56ms
   分布:     89.12%

🚀 吞吐量统计 (Req/Sec):
   平均值:   552.34 req/sec
   标准差:   123.45
   最大值:   789.01 req/sec
   分布:     67.89%

📡 网络传输:
   总传输:   12.34MB read
   传输速率: 421.23KB

✅ 成功率:             99.81%
❌ 错误响应数:          123
━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
```

关键指标说明：
- **QPS (Requests/sec)**: 每秒请求数，越高越好
- **平均延迟 (Latency Avg)**: 所有请求的平均响应时间，越低越好
- **最大延迟 (Latency Max)**: 最慢的请求响应时间
- **成功率**: 成功响应的请求百分比，应该 > 99%
- **错误响应数**: 非2xx/3xx响应数，应该尽可能少

### k6 输出示例

```
     data_received..............: 1.2 MB  20 kB/s
     data_sent..................: 450 kB  7.5 kB/s
     http_req_duration..........: avg=234.56ms min=12.34ms med=189.45ms max=1234.56ms p(90)=456.78ms p(95)=567.89ms
     http_req_received..........: 3456    57.6/s
     http_reqs...................: 3456    57.6/s
     ws_connecting..............: avg=123.45ms min=12.34ms med=89.45ms max=1234.56ms
     ws_msgs_received...........: 12345   205.75/s
     ws_msgs_sent...............: 12345   205.75/s
```

关键指标：
- **http_req_duration**: HTTP请求延迟统计
- **p(95)**: 95%的请求延迟小于此值
- **ws_connecting**: WebSocket连接时间
- **ws_msgs_received/sent**: WebSocket消息收发速率

## 🎯 测试场景建议

### 场景1: 用户注册高峰期

```bash
# 高并发注册测试
wrk -t12 -c500 -d5m -s wrk-register.lua http://localhost:8080/api/user/register
```

### 场景2: 用户登录高峰期

```bash
# 高并发登录测试
wrk -t12 -c500 -d5m -s wrk-login.lua http://localhost:8080/api/user/login
```

### 场景3: 游戏房间并发

```bash
# WebSocket连接测试：模拟多个房间同时游戏
k6 run k6-websocket-test.js
```

### 场景4: 混合负载测试

```bash
# 同时运行多个测试（使用不同的终端窗口）
# 终端1: HTTP API测试
./stress-test.sh

# 终端2: WebSocket测试
k6 run k6-websocket-test.js
```

## 🔍 性能调优建议

1. **监控服务器资源**
   ```bash
   # 监控CPU和内存
   htop
   
   # 监控网络连接
   watch -n 1 'netstat -an | grep 8080 | wc -l'
   
   # 监控系统负载
   watch -n 1 uptime
   ```

2. **逐步增加压力**
   - 从低并发开始（如50个连接）
   - 逐步增加并发数，观察服务器响应
   - 找到性能拐点（响应时间急剧上升的点）

3. **关注错误率**
   - 如果错误率超过5%，说明服务器可能过载
   - 检查服务器日志，找出瓶颈

4. **测试不同场景**
   - 测试高峰期的表现
   - 测试长时间运行的稳定性
   - 测试并发连接数的上限

## 🐛 常见问题

### Q1: wrk测试时提示 "Address already in use"

**A:** 减少并发连接数 `-c` 参数，或者等待一段时间后重试。

### Q2: k6测试时WebSocket连接失败

**A:** 
- 检查服务器是否支持WebSocket
- 确认token是否有效
- 检查房间ID是否正确

### Q3: 测试结果不稳定

**A:** 
- 增加测试持续时间 `-d` 参数
- 关闭其他占用资源的程序
- 在独立的测试环境中运行

### Q4: 如何测试特定API端点？

**A:** 可以创建新的Lua脚本，参考现有的脚本格式：

```lua
function request()
   local body = '{"your":"data"}'
   return wrk.format("POST", "/api/your/endpoint", 
      {["Content-Type"] = "application/json"},
      body)
end
```

## 📚 更多资源

- [wrk官方文档](https://github.com/wg/wrk)
- [k6官方文档](https://k6.io/docs/)
- [性能测试最佳实践](https://k6.io/docs/test-types/stress-testing/)

## 📝 注意事项

1. ⚠️ **生产环境谨慎测试**: 压力测试会对服务器造成负载，建议在测试环境进行
2. ⚠️ **数据清理**: 测试可能会产生大量测试数据，定期清理
3. ⚠️ **资源限制**: 注意系统的文件描述符限制 (`ulimit -n`)
4. ⚠️ **网络安全**: 如果服务器部署在远程，注意网络带宽限制

