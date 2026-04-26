#!/bin/bash
# integrated-test.sh
# 综合测试脚本：先注册用户，然后进行登录和其他需要token的测试
# 包含详细的性能指标展示

# 不使用 set -e，因为子脚本的错误不应该导致整个测试停止
# 改用显式错误处理

# 加载工具函数
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/utils.sh"

# 颜色输出
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
RED='\033[0;31m'
CYAN='\033[0;36m'
NC='\033[0m'
BOLD='\033[1m'

SERVER_URL="${SERVER_URL:-http://118.31.55.158:8080}"
USER_COUNT="${USER_COUNT:-100}"  # 默认注册50个用户用于测试
RESULTS_DIR="$SCRIPT_DIR/results"
mkdir -p "$RESULTS_DIR"

# 测试结果汇总
declare -A TEST_RESULTS

echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo -e "${BOLD}综合压力测试${NC}"
echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo -e "服务器: ${BOLD}${SERVER_URL}${NC}"
echo -e "测试时间: $(date '+%Y-%m-%d %H:%M:%S')"
echo -e "结果目录: ${RESULTS_DIR}"
echo ""

# 检查服务器
echo -e "${BLUE}[阶段1] 检查服务器连接...${NC}"
HTTP_CODE=$(curl -s -o /dev/null -w "%{http_code}" "$SERVER_URL/api/user/login" -X POST \
    -H "Content-Type: application/json" \
    -d '{"email":"test","password":"test"}' 2>/dev/null)

if [ -z "$HTTP_CODE" ] || [ "$HTTP_CODE" = "000" ] || [ "$HTTP_CODE" = "0" ]; then
    echo -e "${RED}无法连接到服务器，请确保服务器正在运行${NC}"
    exit 1
fi

echo -e "${GREEN}✓ 服务器连接正常 (HTTP状态码: $HTTP_CODE)${NC}"
echo ""

# 准备测试用户
echo -e "${BLUE}[阶段2] 准备测试用户 (注册 $USER_COUNT 个用户)...${NC}"
if [ -f "$SCRIPT_DIR/prepare-test-users.sh" ]; then
    set +e
    USER_COUNT=$USER_COUNT bash "$SCRIPT_DIR/prepare-test-users.sh"
    PREPARE_EXIT_CODE=$?
    set -e 2>/dev/null || true
    
    if [ $PREPARE_EXIT_CODE -ne 0 ]; then
        echo -e "${YELLOW}⚠ 警告: 用户准备脚本返回退出码 $PREPARE_EXIT_CODE，但继续执行后续测试${NC}"
    else
        echo -e "${GREEN}✓ 用户准备完成${NC}"
    fi
    echo ""
else
    echo -e "${YELLOW}⚠ 警告: prepare-test-users.sh 不存在，跳过用户准备${NC}"
    echo "将使用已存在的测试账户进行测试"
    echo ""
fi

# 等待一下让用户注册完成
sleep 2

# 获取测试token
echo -e "${BLUE}[阶段3] 获取测试token...${NC}"
TEST_TOKEN=""
if [ -f "$SCRIPT_DIR/get-token.sh" ]; then
    TOKEN_OUTPUT=$(bash "$SCRIPT_DIR/get-token.sh" 2>/dev/null || true)
    TEST_TOKEN=$(echo "$TOKEN_OUTPUT" | grep -oP 'Token: \K[^\s]+' || echo "")
    
    if [ -n "$TEST_TOKEN" ]; then
        export TEST_TOKEN
        echo -e "${GREEN}✓ Token获取成功${NC}"
        echo "Token: ${TEST_TOKEN:0:50}..."
    else
        echo -e "${YELLOW}⚠ 警告: 无法自动获取token，某些测试可能会失败${NC}"
        echo "提示: 可以手动运行 ./get-token.sh 获取token"
    fi
else
    echo -e "${YELLOW}⚠ 警告: get-token.sh 不存在，跳过token获取${NC}"
fi
echo ""

# 开始性能测试
echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo -e "${BOLD}开始性能测试${NC}"
echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo ""

# 测试1: 基础连接测试（使用健康检查端点，而不是根路径）
run_wrk_test \
    "基础连接测试 (健康检查端点)" \
    "$SERVER_URL/api/user/login" \
    2 50 10 \
    "" \
    "$RESULTS_DIR"

echo ""

# 测试2: 用户注册测试（使用顺序生成）
run_wrk_test \
    "用户注册API测试 (顺序生成用户，密码123456)" \
    "$SERVER_URL/api/user/register" \
    4 100 20 \
    "$SCRIPT_DIR/wrk-register.lua" \
    "$RESULTS_DIR"

echo ""

# 测试3: 用户登录测试（使用固定账户列表）
run_wrk_test \
    "用户登录API测试 (固定账户列表)" \
    "$SERVER_URL/api/user/login" \
    4 100 20 \
    "$SCRIPT_DIR/wrk-login.lua" \
    "$RESULTS_DIR"

echo ""

# 测试4: 用户登录测试（使用顺序账户）
if [ -f "$SCRIPT_DIR/wrk-login-sequential.lua" ]; then
    run_wrk_test \
        "用户登录API测试 (顺序账户)" \
        "$SERVER_URL/api/user/login" \
        4 100 20 \
        "$SCRIPT_DIR/wrk-login-sequential.lua" \
        "$RESULTS_DIR"
    echo ""
fi

# 测试5: 获取用户信息测试（需要token）
if [ -n "$TEST_TOKEN" ]; then
    TEST_TOKEN="$TEST_TOKEN" run_wrk_test \
        "获取用户信息API测试 (需要认证)" \
        "$SERVER_URL/api/user/profile" \
        4 100 20 \
        "$SCRIPT_DIR/wrk-profile.lua" \
        "$RESULTS_DIR"
    echo ""
else
    echo -e "${YELLOW}⚠ 跳过: 获取用户信息测试 (缺少token)${NC}"
    echo ""
fi

# 测试6: 房间列表测试
run_wrk_test \
    "房间列表API测试" \
    "$SERVER_URL/api/lobby/rooms" \
    4 100 20 \
    "$SCRIPT_DIR/wrk-rooms.lua" \
    "$RESULTS_DIR"

echo ""

# 测试7: 创建房间测试（需要token）
if [ -n "$TEST_TOKEN" ]; then
    TEST_TOKEN="$TEST_TOKEN" run_wrk_test \
        "创建房间API测试 (需要认证)" \
        "$SERVER_URL/api/lobby/create" \
        4 50 20 \
        "$SCRIPT_DIR/wrk-create-room.lua" \
        "$RESULTS_DIR"
    echo ""
else
    echo -e "${YELLOW}⚠ 跳过: 创建房间测试 (缺少token)${NC}"
    echo ""
fi

# 测试8: WebSocket连接测试
if [ -f "$SCRIPT_DIR/k6-websocket-test.js" ]; then
    echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
    echo -e "${BOLD}[测试 8/8] WebSocket连接测试 (k6)${NC}"
    echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
    echo ""
    
    # 检查k6是否安装
    if ! command -v k6 >/dev/null 2>&1; then
        echo -e "${YELLOW}⚠ 警告: k6 未安装，跳过WebSocket测试${NC}"
        echo "提示: 安装k6: sudo apt-get install k6"
        echo ""
    else
        # 设置环境变量传递给k6
        SERVER_URL="$SERVER_URL" WS_URL="${WS_URL:-ws://${SERVER_URL#http://}}" \
            run_k6_test \
            "WebSocket连接压力测试" \
            "$SCRIPT_DIR/k6-websocket-test.js" \
            "$RESULTS_DIR"
        echo ""
    fi
else
    echo -e "${YELLOW}⚠ 跳过: WebSocket测试 (k6-websocket-test.js 不存在)${NC}"
    echo ""
fi

# 生成详细测试报告
echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo -e "${BOLD}生成详细测试报告${NC}"
echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo ""

# 汇总所有测试结果
REPORT_FILE="$RESULTS_DIR/test_summary_$(date +%Y%m%d_%H%M%S).txt"
MARKDOWN_REPORT="$RESULTS_DIR/performance_report_$(date +%Y%m%d_%H%M%S).md"

{
    echo "=========================================="
    echo "综合压力测试报告"
    echo "=========================================="
    echo "测试时间: $(date '+%Y-%m-%d %H:%M:%S')"
    echo "服务器: $SERVER_URL"
    echo "测试用户数: $USER_COUNT"
    echo "=========================================="
    echo ""
    echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
    echo "测试结果汇总 (详细指标)"
    echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
    echo ""
    
    # 遍历所有结果文件
    for result_file in "$RESULTS_DIR"/*.txt; do
        if [ -f "$result_file" ] && [[ "$result_file" != *"test_summary"* ]] && [[ "$result_file" != *"performance_report"* ]]; then
            local test_name=$(basename "$result_file" .txt | tr '_' ' ')
            echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
            echo "测试: $test_name"
            echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
            
            # 提取关键指标
            local qps=$(grep "Requests/sec:" "$result_file" 2>/dev/null | awk '{print $2}' | head -1)
            local total_requests=$(grep "requests in" "$result_file" 2>/dev/null | awk '{print $1}')
            local duration=$(grep "requests in" "$result_file" 2>/dev/null | awk '{print $4}' | sed 's/[^0-9.]//g' | head -1)
            local latency_avg=$(grep "Latency" "$result_file" 2>/dev/null | grep -v "Thread" | head -1 | awk '{print $2}')
            local latency_stdev=$(grep "Latency" "$result_file" 2>/dev/null | grep -v "Thread" | head -1 | awk '{print $3}')
            local latency_max=$(grep "Latency" "$result_file" 2>/dev/null | grep -v "Thread" | head -1 | awk '{print $4}')
            local transfer_per_sec=$(grep "Transfer/sec:" "$result_file" 2>/dev/null | awk '{print $2, $3}' | head -1)
            local non_2xx=$(grep "Non-2xx or 3xx responses:" "$result_file" 2>/dev/null | awk '{print $5}' | head -1)
            
            # 计算成功率
            local success_rate="100.00"
            if [ -n "$total_requests" ] && [ -n "$non_2xx" ] && [ "$total_requests" != "0" ] && [ "$non_2xx" != "0" ]; then
                local success_count=$((total_requests - non_2xx))
                success_rate=$(echo "scale=2; $success_count * 100 / $total_requests" | bc 2>/dev/null || echo "100.00")
            fi
            
            echo ""
            echo "📊 性能指标:"
            if [ -n "$qps" ] && [ "$qps" != "0" ]; then
                echo "  • QPS (每秒请求数):        $qps requests/sec"
            fi
            if [ -n "$total_requests" ]; then
                echo "  • 总请求数:                $total_requests requests"
                if [ -n "$non_2xx" ] && [ "$non_2xx" != "0" ]; then
                    local success_count=$((total_requests - non_2xx))
                    echo "    - 成功请求:              $success_count requests"
                    echo "    - 失败请求:              $non_2xx requests"
                fi
            fi
            if [ -n "$duration" ]; then
                echo "  • 测试时长:                ${duration}s"
            fi
            echo ""
            echo "⏳ 延迟统计:"
            if [ -n "$latency_avg" ]; then
                echo "  • 平均延迟:                $latency_avg"
            fi
            if [ -n "$latency_stdev" ]; then
                echo "  • 标准差:                  $latency_stdev"
            fi
            if [ -n "$latency_max" ]; then
                echo "  • 最大延迟:                $latency_max"
            fi
            echo ""
            echo "📡 网络传输:"
            if [ -n "$transfer_per_sec" ]; then
                echo "  • 传输速率:                $transfer_per_sec"
            fi
            echo ""
            echo "✅ 成功率:                  ${success_rate}%"
            if [ -n "$non_2xx" ] && [ "$non_2xx" != "0" ]; then
                echo "❌ 错误响应数:                $non_2xx"
            fi
            echo ""
        fi
    done
    
    # 处理k6测试结果
    for result_file in "$RESULTS_DIR"/*k6*.txt; do
        if [ -f "$result_file" ]; then
            local test_name=$(basename "$result_file" _k6.txt | tr '_' ' ')
            echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
            echo "测试: $test_name (k6)"
            echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
            echo ""
            echo "详细输出:"
            tail -50 "$result_file" | head -30
            echo ""
        fi
    done
    
    echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
    echo "性能指标对比表"
    echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
    echo ""
    printf "%-40s | %-12s | %-12s | %-12s | %-12s\n" "测试名称" "QPS (req/s)" "平均延迟" "最大延迟" "成功率"
    echo "────────────────────────────────────────────────────────────────────────────────────────────"
    
    for result_file in "$RESULTS_DIR"/*.txt; do
        if [ -f "$result_file" ] && [[ "$result_file" != *"test_summary"* ]] && [[ "$result_file" != *"performance_report"* ]] && [[ "$result_file" != *"k6"* ]]; then
            local test_name=$(basename "$result_file" .txt | tr '_' ' ')
            local qps=$(grep "Requests/sec:" "$result_file" 2>/dev/null | awk '{print $2}' | head -1 || echo "N/A")
            local latency_avg=$(grep "Latency" "$result_file" 2>/dev/null | grep -v "Thread" | head -1 | awk '{print $2}' || echo "N/A")
            local latency_max=$(grep "Latency" "$result_file" 2>/dev/null | grep -v "Thread" | head -1 | awk '{print $4}' || echo "N/A")
            local total_requests=$(grep "requests in" "$result_file" 2>/dev/null | awk '{print $1}')
            local non_2xx=$(grep "Non-2xx or 3xx responses:" "$result_file" 2>/dev/null | awk '{print $5}' | head -1)
            local success_rate="100.00%"
            if [ -n "$total_requests" ] && [ -n "$non_2xx" ] && [ "$total_requests" != "0" ] && [ "$non_2xx" != "0" ]; then
                local success_count=$((total_requests - non_2xx))
                success_rate=$(echo "scale=2; $success_count * 100 / $total_requests" | bc 2>/dev/null || echo "100.00")
                success_rate="${success_rate}%"
            fi
            
            # 截断测试名称以适合表格
            local short_name=$(echo "$test_name" | cut -c1-38)
            
            printf "%-40s | %-12s | %-12s | %-12s | %-12s\n" \
                "$short_name" \
                "${qps:-N/A}" \
                "${latency_avg:-N/A}" \
                "${latency_max:-N/A}" \
                "${success_rate:-N/A}"
        fi
    done
    
    echo ""
    echo "=========================================="
    echo "测试完成"
    echo "详细结果请查看: $RESULTS_DIR/"
    echo "JSON格式指标文件: $RESULTS_DIR/*.json"
    echo "=========================================="
    
} | tee "$REPORT_FILE"

echo ""
echo -e "${GREEN}✓ 测试报告已保存到: ${REPORT_FILE}${NC}"

# 生成Markdown格式报告
if [ -f "$SCRIPT_DIR/generate-report.sh" ]; then
    echo ""
    echo -e "${BLUE}正在生成Markdown格式详细报告...${NC}"
    bash "$SCRIPT_DIR/generate-report.sh" "$RESULTS_DIR" >/dev/null 2>&1 && {
        echo -e "${GREEN}✓ Markdown报告已生成${NC}"
    } || {
        echo -e "${YELLOW}⚠ Markdown报告生成失败，但文本报告已生成${NC}"
    }
fi

echo ""

# 显示测试提示信息
echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo -e "${BOLD}测试完成${NC}"
echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
echo ""
echo "提示信息:"
echo "  • 注册的用户格式: testuser-verdwadawdaaawdion2{1..$USER_COUNT}@test.com"
echo "  • 所有用户密码: 123456"
echo "  • 用户列表保存在: $SCRIPT_DIR/test-users.txt"
echo "  • 详细测试结果保存在: $RESULTS_DIR/"
echo "  • JSON格式指标文件: $RESULTS_DIR/*.json"
echo "  • 完整测试报告: $REPORT_FILE"
echo ""
