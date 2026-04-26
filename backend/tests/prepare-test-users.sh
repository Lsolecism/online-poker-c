#!/bin/bash
# prepare-test-users.sh
# 预注册一批测试用户，密码固定为123456

# 不使用 set -e，因为某些命令（如grep）在正常流程中也可能返回非零退出码
# 改用显式的错误处理

# 颜色输出
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
RED='\033[0;31m'
NC='\033[0m'

SERVER_URL="${SERVER_URL:-http://118.31.55.158:8080}"
USER_COUNT="${USER_COUNT:-50}"  # 默认注册50个用户
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

echo -e "${BLUE}=========================================="
echo "准备测试用户"
echo "服务器: $SERVER_URL"
echo "用户数量: $USER_COUNT"
echo "密码: 123456 (所有用户)"
echo "==========================================${NC}"
echo ""

# 检查服务器连接
echo -e "${BLUE}[1] 检查服务器连接...${NC}"
HTTP_CODE=$(curl -s -o /dev/null -w "%{http_code}" "$SERVER_URL/api/user/login" -X POST \
    -H "Content-Type: application/json" \
    -d '{"email":"test","password":"test"}' 2>/dev/null)

if [ -z "$HTTP_CODE" ] || [ "$HTTP_CODE" = "000" ] || [ "$HTTP_CODE" = "0" ]; then
    echo -e "${RED}无法连接到服务器，请确保服务器正在运行${NC}"
    exit 1
fi

echo -e "${GREEN}服务器连接正常${NC}"
echo ""

# 注册用户
echo -e "${BLUE}[2] 开始注册 $USER_COUNT 个测试用户...${NC}"
echo "格式: testuser1@test.com, testuser2@test.com, ..."
echo ""

SUCCESS_COUNT=0
FAIL_COUNT=0
EXISTING_COUNT=0

for i in $(seq 1 $USER_COUNT); do
    username="testuser-verdwadawdaarttawdion2$i"
    email="$username@test.com"
    password="123456"
    
    # 注册用户（使用 || true 确保curl失败也不中断循环）
    RESPONSE=$(curl -s -X POST "$SERVER_URL/api/user/register" \
        -H "Content-Type: application/json" \
        -d "{\"name\":\"$username\",\"email\":\"$email\",\"password\":\"$password\"}" 2>/dev/null || echo "")
    
    # 提取HTTP状态码（使用 || echo "0" 确保grep失败时有默认值）
    HTTP_CODE=$(echo "$RESPONSE" | grep -o '"code":[0-9]*' 2>/dev/null | grep -o '[0-9]*' 2>/dev/null || echo "0")
    
    if [ "$HTTP_CODE" = "200" ] || [ "$HTTP_CODE" = "201" ]; then
        echo -e "${GREEN}✓${NC} 注册成功: $email"
        SUCCESS_COUNT=$((SUCCESS_COUNT + 1))
    elif echo "$RESPONSE" 2>/dev/null | grep -q "已存在\|already exists\|duplicate" 2>/dev/null; then
        echo -e "${YELLOW}⊙${NC} 用户已存在: $email"
        EXISTING_COUNT=$((EXISTING_COUNT + 1))
    else
        echo -e "${RED}✗${NC} 注册失败: $email (HTTP_CODE: $HTTP_CODE)"
        FAIL_COUNT=$((FAIL_COUNT + 1))
    fi
    
    # 每10个用户显示一次进度
    if [ $((i % 10)) -eq 0 ]; then
        echo "进度: $i/$USER_COUNT (成功: $SUCCESS_COUNT, 已存在: $EXISTING_COUNT, 失败: $FAIL_COUNT)"
    fi
done

echo ""
echo -e "${GREEN}=========================================="
echo "用户注册完成"
echo "==========================================${NC}"
echo "总计: $USER_COUNT"
echo -e "${GREEN}成功: $SUCCESS_COUNT${NC}"
echo -e "${YELLOW}已存在: $EXISTING_COUNT${NC}"
echo -e "${RED}失败: $FAIL_COUNT${NC}"
echo ""

# 生成用户列表文件供后续测试使用
USER_LIST_FILE="$SCRIPT_DIR/test-users.txt"

echo -e "${BLUE}[3] 生成用户列表文件: $USER_LIST_FILE${NC}"
cat > "$USER_LIST_FILE" <<EOF
# 测试用户列表
# 格式: email:password
# 密码固定为: 123456
EOF

for i in $(seq 1 $USER_COUNT); do
    # 使用与注册时相同的用户名格式（必须与上面的username变量一致）
    username="testuser-verdwadawdaarttawdion2$i"
    echo "${username}@test.com:123456" >> "$USER_LIST_FILE"
done

echo -e "${GREEN}用户列表已保存到: $USER_LIST_FILE${NC}"
echo ""
echo "这些用户可以在后续测试中使用："
echo "  - 登录测试 (wrk-login-sequential.lua)"
echo "  - 需要认证的API测试"
echo ""

# 即使有一些失败，只要注册了一些用户，就返回成功
# 这样integrated-test.sh可以继续执行后续测试
if [ $SUCCESS_COUNT -gt 0 ] || [ $EXISTING_COUNT -gt 0 ]; then
    exit 0
else
    exit 1
fi

