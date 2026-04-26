#!/bin/bash
# metrics-demo.sh
# 演示如何使用新的指标提取功能

# 加载工具函数
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/utils.sh"

# 颜色输出
CYAN='\033[0;36m'
BOLD='\033[1m'
NC='\033[0m'

echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo -e "${BOLD}压力测试指标提取演示${NC}"
echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo ""
echo "这个脚本演示了如何使用工具函数提取和显示详细的性能指标。"
echo ""
echo "可用的工具函数："
echo "  1. run_wrk_test - 运行wrk测试并自动提取指标"
echo "  2. run_k6_test - 运行k6测试并自动提取指标"
echo "  3. parse_wrk_output - 解析wrk输出文件"
echo "  4. parse_k6_output - 解析k6输出文件"
echo "  5. generate_test_summary - 生成测试报告摘要"
echo ""

echo "示例：运行一个简单的wrk测试并显示详细指标"
echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
echo ""

SERVER_URL="${SERVER_URL:-http://118.31.55.158:8080}"

# 检查服务器
HTTP_CODE=$(curl -s -o /dev/null -w "%{http_code}" "$SERVER_URL/api/user/login" -X POST \
    -H "Content-Type: application/json" \
    -d '{"email":"test","password":"test"}' 2>/dev/null)

if [ -z "$HTTP_CODE" ] || [ "$HTTP_CODE" = "000" ] || [ "$HTTP_CODE" = "0" ]; then
    echo "⚠ 无法连接到服务器，跳过实际测试"
    echo ""
    echo "工具函数使用示例："
    echo ""
    echo "# 运行wrk测试并显示指标"
    echo "run_wrk_test \\"
    echo "    \"测试名称\" \\"
    echo "    \"http://localhost:8080/api/endpoint\" \\"
    echo "    4 100 30 \\"
    echo "    \"wrk-script.lua\" \\"
    echo "    \"results/\""
    echo ""
    exit 0
fi

# 运行一个简短的测试
echo "正在运行简短的测试（5秒）..."
echo ""
run_wrk_test \
    "演示测试" \
    "$SERVER_URL" \
    2 20 5 \
    "" \
    "$SCRIPT_DIR/results"

echo ""
echo "✅ 演示完成！"
echo ""
echo "所有测试结果已保存到: $SCRIPT_DIR/results/"
echo "JSON格式的详细指标: $SCRIPT_DIR/results/*.json"


