#!/bin/bash
# example-usage.sh
# 使用示例脚本，展示如何使用测试工具

echo "=========================================="
echo "压力测试工具使用示例"
echo "=========================================="
echo ""

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

echo "1. 快速测试（推荐新手）"
echo "   cd $SCRIPT_DIR"
echo "   ./quick-test.sh"
echo ""

echo "2. 完整压力测试"
echo "   cd $SCRIPT_DIR"
echo "   ./stress-test.sh"
echo ""

echo "3. 获取测试token"
echo "   cd $SCRIPT_DIR"
echo "   ./get-token.sh"
echo "   export TEST_TOKEN=\$(./get-token.sh | grep 'Token:' | cut -d' ' -f2)"
echo ""

echo "4. 单独运行HTTP API测试"
echo "   # 用户注册测试"
echo "   wrk -t8 -c200 -d30s -s $SCRIPT_DIR/wrk-register.lua http://localhost:8080/api/user/register"
echo ""
echo "   # 用户登录测试"
echo "   wrk -t8 -c200 -d30s -s $SCRIPT_DIR/wrk-login.lua http://localhost:8080/api/user/login"
echo ""

echo "5. 单独运行WebSocket测试"
echo "   cd $SCRIPT_DIR"
echo "   k6 run k6-websocket-test.js"
echo ""

echo "6. 自定义服务器地址测试"
echo "   SERVER_URL=http://your-server:8080 WS_URL=ws://your-server:8080 ./stress-test.sh"
echo ""

echo "更多信息请查看: $SCRIPT_DIR/README.md"


