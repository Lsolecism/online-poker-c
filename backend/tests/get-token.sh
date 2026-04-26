#!/bin/bash
# get-token.sh
# 快速获取测试token的辅助脚本

SERVER_URL="${SERVER_URL:-http://118.31.55.158:8080}"

# 默认测试账户
EMAIL="${TEST_EMAIL:-111@qq.com}"
PASSWORD="${TEST_PASSWORD:-123456}"

echo "正在登录获取token..."
echo "服务器: $SERVER_URL"
echo "邮箱: $EMAIL"
echo ""

# 尝试登录
RESPONSE=$(curl -s -X POST "$SERVER_URL/api/user/login" \
  -H "Content-Type: application/json" \
  -d "{\"email\":\"$EMAIL\",\"password\":\"$PASSWORD\"}")

# 检查响应
if [ $? -ne 0 ]; then
    echo "错误: 无法连接到服务器"
    exit 1
fi

# 检查响应是否为空
if [ -z "$RESPONSE" ]; then
    echo "错误: 服务器未返回响应"
    exit 1
fi

# 检查响应中是否包含错误信息
if echo "$RESPONSE" | grep -q '"code":\s*[45][0-9][0-9]'; then
    echo "登录失败，响应:"
    echo "$RESPONSE"
    echo ""
    echo "提示: 可能的原因:"
    echo "  1. 用户不存在，请先注册"
    echo "  2. 密码错误"
    echo "  3. 服务器错误"
    exit 1
fi

# 提取token（改进的提取方法，处理JSON中的制表符和空格）
# 方法1: 使用sed提取token值（更健壮）
TOKEN=$(echo "$RESPONSE" | sed -n 's/.*"token"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p')

# 方法2: 如果方法1失败，使用grep + tr处理
if [ -z "$TOKEN" ]; then
    TOKEN=$(echo "$RESPONSE" | grep -o '"token"[[:space:]]*:[[:space:]]*"[^"]*"' | sed 's/.*"\([^"]*\)"$/\1/')
fi

# 方法3: 如果还是失败，尝试更宽松的匹配
if [ -z "$TOKEN" ]; then
    TOKEN=$(echo "$RESPONSE" | grep -oP '"token"\s*:\s*"\K[^"]+' 2>/dev/null || \
            echo "$RESPONSE" | tr '\t' ' ' | grep -o '"token"[ ]*:[ ]*"[^"]*"' | sed 's/.*"\([^"]*\)".*/\1/')
fi

if [ -z "$TOKEN" ]; then
    echo "警告: 无法从响应中提取token"
    echo "响应内容:"
    echo "$RESPONSE"
    echo ""
    echo "提示: 响应格式可能已更改，请手动查看token"
    exit 1
fi

echo "登录成功！"
echo ""
echo "Token: $TOKEN"
echo ""
echo "使用方法:"
echo "  export TEST_TOKEN=\"$TOKEN\""
echo "  ./stress-test.sh"
echo ""
echo "或直接设置并运行:"
echo "  TEST_TOKEN=\"$TOKEN\" ./stress-test.sh"

