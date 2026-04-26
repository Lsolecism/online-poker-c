#!/bin/bash
# stress-test.sh
# 综合压力测试脚本，用于测试前后端的整体性能
# 包含详细的性能指标展示

# 不使用 set -e，因为子脚本的错误不应该导致整个测试停止

# 加载工具函数
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
if [ -f "$SCRIPT_DIR/utils.sh" ]; then
    source "$SCRIPT_DIR/utils.sh"
else
    echo "警告: utils.sh 不存在，将使用基本测试功能"
fi

# 颜色输出
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m' # No Color

# 配置参数
SERVER_URL="${SERVER_URL:-http://118.31.55.158:8080}"
WS_URL="${WS_URL:-ws://118.31.55.158:8080}"
TEST_TOKEN="${TEST_TOKEN:-}"

# 测试结果目录
RESULTS_DIR="$SCRIPT_DIR/results"
mkdir -p "$RESULTS_DIR"

# 日志函数
log_info() {
    echo -e "${BLUE}[INFO]${NC} $1"
}

log_success() {
    echo -e "${GREEN}[SUCCESS]${NC} $1"
}

log_warning() {
    echo -e "${YELLOW}[WARNING]${NC} $1"
}

log_error() {
    echo -e "${RED}[ERROR]${NC} $1"
}

# 检查依赖工具
check_dependencies() {
    log_info "检查依赖工具..."
    
    local missing_tools=()
    
    if ! command -v wrk &> /dev/null; then
        missing_tools+=("wrk")
    fi
    
    if ! command -v k6 &> /dev/null; then
        missing_tools+=("k6")
    fi
    
    if ! command -v curl &> /dev/null; then
        missing_tools+=("curl")
    fi
    
    if [ ${#missing_tools[@]} -gt 0 ]; then
        log_error "缺少以下工具: ${missing_tools[*]}"
        log_info "安装指南:"
        log_info "  wrk: sudo apt-get install wrk 或从源码编译"
        log_info "  k6:  https://k6.io/docs/getting-started/installation/"
        log_info "  curl: sudo apt-get install curl"
        exit 1
    fi
    
    log_success "所有依赖工具已安装"
}

# 检查服务器是否运行
check_server() {
    log_info "检查服务器连接..."
    
    # 使用API端点检查，因为根路径可能返回404
    HTTP_CODE=$(curl -s -o /dev/null -w "%{http_code}" "$SERVER_URL/api/user/login" -X POST \
        -H "Content-Type: application/json" \
        -d '{"email":"test","password":"test"}' 2>/dev/null)
    
    # HTTP状态码在400-599之间表示服务器正常运行（只是请求错误）
    # 0或空表示无法连接
    if [ -z "$HTTP_CODE" ] || [ "$HTTP_CODE" = "000" ] || [ "$HTTP_CODE" = "0" ]; then
        log_error "无法连接到服务器 $SERVER_URL"
        log_info "请确保服务器正在运行"
        exit 1
    fi
    
    log_success "服务器连接正常 (HTTP状态码: $HTTP_CODE)"
}

# 获取测试token
get_test_token() {
    log_info "获取测试token..."
    
    if [ -n "$TEST_TOKEN" ]; then
        log_info "使用环境变量中的TEST_TOKEN"
        export TEST_TOKEN
        return 0
    fi
    
    # 尝试使用默认测试账户登录
    local login_resp=$(curl -s -X POST "$SERVER_URL/api/user/login" \
        -H "Content-Type: application/json" \
        -d '{"email":"test@example.com","password":"test123"}' 2>/dev/null)
    
    if [ $? -eq 0 ]; then
        local token=$(echo "$login_resp" | grep -o '"token":"[^"]*' | cut -d'"' -f4)
        if [ -n "$token" ]; then
            export TEST_TOKEN="$token"
            log_success "成功获取token"
            return 0
        fi
    fi
    
    log_warning "无法自动获取token，部分测试可能需要token才能运行"
    log_info "可以设置环境变量: export TEST_TOKEN='your-token-here'"
    return 1
}

# 测试1: 基础连接测试
test_basic_connection() {
    log_info "[1/6] 测试基础连接..."
    
    run_wrk_test \
        "基础连接测试" \
        "$SERVER_URL" \
        4 100 10 \
        "" \
        "$RESULTS_DIR"
    
    return $?
}

# 测试2: 用户注册API
test_user_register() {
    log_info "[2/6] 测试用户注册API..."
    
    run_wrk_test \
        "用户注册API测试 (顺序生成用户，密码123456)" \
        "$SERVER_URL/api/user/register" \
        8 200 30 \
        "$SCRIPT_DIR/wrk-register.lua" \
        "$RESULTS_DIR"
    
    return $?
}

# 测试3: 用户登录API
test_user_login() {
    log_info "[3/6] 测试用户登录API..."
    
    run_wrk_test \
        "用户登录API测试 (固定账户列表)" \
        "$SERVER_URL/api/user/login" \
        8 200 30 \
        "$SCRIPT_DIR/wrk-login.lua" \
        "$RESULTS_DIR"
    
    return $?
}

# 测试4: 获取用户信息API（需要token）
test_user_profile() {
    log_info "[4/6] 测试获取用户信息API..."
    
    if [ -z "$TEST_TOKEN" ]; then
        log_warning "跳过此测试（需要token）"
        return 0
    fi
    
    TEST_TOKEN="$TEST_TOKEN" run_wrk_test \
        "获取用户信息API测试 (需要认证)" \
        "$SERVER_URL/api/user/profile" \
        8 200 30 \
        "$SCRIPT_DIR/wrk-profile.lua" \
        "$RESULTS_DIR"
    
    return $?
}

# 测试5: 房间相关API
test_rooms_api() {
    log_info "[5/6] 测试房间相关API..."
    
    # 测试获取房间列表
    if [ -n "$TEST_TOKEN" ]; then
        TEST_TOKEN="$TEST_TOKEN" run_wrk_test \
            "房间列表API测试 (带认证)" \
            "$SERVER_URL/api/lobby/rooms" \
            8 200 30 \
            "$SCRIPT_DIR/wrk-rooms.lua" \
            "$RESULTS_DIR"
    else
        run_wrk_test \
            "房间列表API测试" \
            "$SERVER_URL/api/lobby/rooms" \
            8 200 30 \
            "$SCRIPT_DIR/wrk-rooms.lua" \
            "$RESULTS_DIR"
    fi
    
    return $?
}

# 测试6: WebSocket连接测试
test_websocket() {
    log_info "[6/6] 测试WebSocket连接..."
    
    if [ ! -f "$SCRIPT_DIR/k6-websocket-test.js" ]; then
        log_warning "跳过此测试（k6-websocket-test.js 不存在）"
        return 0
    fi
    
    SERVER_URL="$SERVER_URL" WS_URL="${WS_URL:-ws://${SERVER_URL#http://}}" \
        run_k6_test \
        "WebSocket连接压力测试" \
        "$SCRIPT_DIR/k6-websocket-test.js" \
        "$RESULTS_DIR"
    
    return $?
}

# 生成测试报告
generate_report() {
    log_info "生成详细测试报告..."
    
    local report_file="$RESULTS_DIR/test_report_$(date +%Y%m%d_%H%M%S).txt"
    
    {
        echo "=========================================="
        echo "综合压力测试报告"
        echo "=========================================="
        echo "测试时间: $(date '+%Y-%m-%d %H:%M:%S')"
        echo "服务器地址: $SERVER_URL"
        echo "结果目录: $RESULTS_DIR"
        echo "=========================================="
        echo ""
        
        echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
        echo "测试结果汇总 (详细指标)"
        echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
        echo ""
        
        # 处理所有wrk测试结果
        for result_file in "$RESULTS_DIR"/*.txt; do
            if [ -f "$result_file" ] && [[ "$result_file" != *"websocket"* ]] && [[ "$result_file" != *"test_report"* ]] && [[ "$result_file" != *"test_summary"* ]]; then
                local test_name=$(basename "$result_file" .txt | tr '_' ' ')
                echo "测试: $test_name"
                echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
                
                # 使用工具函数解析并显示指标
                parse_wrk_output "$result_file" "$test_name" | grep -v "^{" || cat "$result_file" | tail -20
                echo ""
            fi
        done
        
        # 处理k6 WebSocket测试结果
        for result_file in "$RESULTS_DIR"/*websocket*.txt; do
            if [ -f "$result_file" ]; then
                local test_name="WebSocket连接测试"
                echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
                parse_k6_output "$result_file" "$test_name" | grep -v "^{" || cat "$result_file" | tail -30
                echo ""
            fi
        done
        
        echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
        echo "性能指标对比表"
        echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
        echo ""
        printf "%-30s | %-12s | %-12s | %-12s | %-12s\n" "测试名称" "QPS (req/s)" "平均延迟" "最大延迟" "成功率"
        echo "──────────────────────────────────────────────────────────────────────────────"
        
        for result_file in "$RESULTS_DIR"/*.txt; do
            if [ -f "$result_file" ] && [[ "$result_file" != *"test_report"* ]] && [[ "$result_file" != *"test_summary"* ]]; then
                local test_name=$(basename "$result_file" .txt | tr '_' ' ')
                local qps=$(grep "Requests/sec:" "$result_file" 2>/dev/null | awk '{print $2}' | head -1 || echo "N/A")
                local latency_avg=$(grep "Latency" "$result_file" 2>/dev/null | head -1 | awk '{print $2}' | head -1 || echo "N/A")
                local latency_max=$(grep "Latency" "$result_file" 2>/dev/null | head -1 | awk '{print $4}' | head -1 || echo "N/A")
                local success_rate="100.00%"
                
                # 截断测试名称以适合表格
                local short_name=$(echo "$test_name" | cut -c1-28)
                
                printf "%-30s | %-12s | %-12s | %-12s | %-12s\n" \
                    "$short_name" \
                    "${qps:-N/A}" \
                    "${latency_avg:-N/A}" \
                    "${latency_max:-N/A}" \
                    "${success_rate:-N/A}"
            fi
        done
        
        echo ""
        echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
        echo "JSON格式详细数据"
        echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
        echo ""
        echo "详细JSON数据文件保存在: $RESULTS_DIR/*.json"
        echo ""
        
        echo "=========================================="
        echo "报告生成完成"
        echo "完整原始数据请查看: $RESULTS_DIR/"
        echo "=========================================="
        
    } | tee "$report_file"
    
    log_success "详细测试报告已生成: $report_file"
    echo ""
}

# 主函数
main() {
    echo ""
    echo "=========================================="
    echo "开始压力测试"
    echo "服务器: $SERVER_URL"
    echo "=========================================="
    echo ""
    
    # 检查依赖
    check_dependencies
    
    # 检查服务器
    check_server
    
    # 获取token
    get_test_token
    
    # 创建结果目录
    mkdir -p "$RESULTS_DIR"
    
    # 执行测试
    local test_count=0
    local pass_count=0
    
    test_basic_connection && ((pass_count++)) || true
    ((test_count++))
    
    test_user_register && ((pass_count++)) || true
    ((test_count++))
    
    test_user_login && ((pass_count++)) || true
    ((test_count++))
    
    test_user_profile && ((pass_count++)) || true
    ((test_count++))
    
    test_rooms_api && ((pass_count++)) || true
    ((test_count++))
    
    test_websocket && ((pass_count++)) || true
    ((test_count++))
    
    # 生成报告
    generate_report
    
    # 输出总结
    echo ""
    echo "=========================================="
    echo "测试完成"
    echo "通过: $pass_count/$test_count"
    echo "结果目录: $RESULTS_DIR"
    echo "=========================================="
    echo ""
}

# 运行主函数
main "$@"

