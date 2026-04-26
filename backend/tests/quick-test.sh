#!/bin/bash
# quick-test.sh
# 快速测试脚本，用于快速验证基本功能
# 包含详细的性能指标展示

# 不使用 set -e，避免错误导致提前退出

# 加载工具函数
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/utils.sh"

# 颜色输出
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
CYAN='\033[0;36m'
NC='\033[0m'
BOLD='\033[1m'

SERVER_URL="${SERVER_URL:-http://118.31.55.158:8080}"
RESULTS_DIR="$SCRIPT_DIR/results"
mkdir -p "$RESULTS_DIR"

echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo -e "${BOLD}快速压力测试${NC}"
echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo -e "服务器: ${BOLD}${SERVER_URL}${NC}"
echo -e "测试时间: $(date '+%Y-%m-%d %H:%M:%S')"
echo ""

# 检查服务器（使用API端点，因为根路径可能返回404）
echo -e "${BLUE}[1] 检查服务器连接...${NC}"
HTTP_CODE=$(curl -s -o /dev/null -w "%{http_code}" "$SERVER_URL/api/user/login" -X POST \
    -H "Content-Type: application/json" \
    -d '{"email":"test","password":"test"}' 2>/dev/null)

# HTTP状态码在400-599之间表示服务器正常运行（只是请求错误）
# 0或空表示无法连接
if [ -z "$HTTP_CODE" ] || [ "$HTTP_CODE" = "000" ] || [ "$HTTP_CODE" = "0" ]; then
    echo -e "${YELLOW}无法连接到服务器，请确保服务器正在运行${NC}"
    echo "提示: 请检查服务器地址 $SERVER_URL 是否正确"
    exit 1
fi

# 如果返回有效的HTTP状态码，说明服务器在运行
echo -e "${GREEN}✓ 服务器连接正常 (HTTP状态码: $HTTP_CODE)${NC}"
echo ""

# 准备测试用户（可选，如果用户已存在则跳过）
echo -e "${BLUE}[准备] 注册测试用户（20个，密码123456）...${NC}"
if [ -f "$SCRIPT_DIR/prepare-test-users.sh" ]; then
    USER_COUNT=20 bash "$SCRIPT_DIR/prepare-test-users.sh" 2>&1 | tail -15
    sleep 2  # 等待注册完成
    echo ""
else
    echo -e "${YELLOW}⚠ 跳过（prepare-test-users.sh 不存在）${NC}"
    echo ""
fi

# 测试1: 简单连接测试
echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo -e "${BOLD}[测试 1/3] 基础连接测试${NC}"
echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo ""
run_wrk_test \
    "基础连接测试" \
    "$SERVER_URL" \
    2 50 10 \
    "" \
    "$RESULTS_DIR"

echo ""

# 测试2: 用户注册测试
echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo -e "${BOLD}[测试 2/3] 用户注册测试 (顺序生成，密码123456)${NC}"
echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo ""
run_wrk_test \
    "用户注册API测试 (顺序生成)" \
    "$SERVER_URL/api/user/register" \
    4 100 20 \
    "$SCRIPT_DIR/wrk-register.lua" \
    "$RESULTS_DIR"

echo ""

# 测试3: 用户登录测试
echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo -e "${BOLD}[测试 3/3] 用户登录测试${NC}"
echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo ""
run_wrk_test \
    "用户登录API测试" \
    "$SERVER_URL/api/user/login" \
    4 100 20 \
    "$SCRIPT_DIR/wrk-login.lua" \
    "$RESULTS_DIR"

echo ""

echo -e "${GREEN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo -e "${BOLD}快速测试完成${NC}"
echo -e "${GREEN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo ""
echo "测试结果已保存到: $RESULTS_DIR/"
echo "详细指标文件: $RESULTS_DIR/*.json"
echo ""
