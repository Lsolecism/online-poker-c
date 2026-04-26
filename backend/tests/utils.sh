#!/bin/bash
# utils.sh
# 压力测试工具函数库，用于提取和展示性能指标

# 颜色输出
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
CYAN='\033[0;36m'
MAGENTA='\033[0;35m'
NC='\033[0m' # No Color
BOLD='\033[1m'

# 解析wrk输出并提取关键指标
# 用法: parse_wrk_output <wrk_output_file> <test_name>
parse_wrk_output() {
    local output_file="$1"
    local test_name="$2"
    
    if [ ! -f "$output_file" ]; then
        echo "错误: 文件不存在 $output_file"
        return 1
    fi
    
    # 提取关键指标
    local qps=$(grep "Requests/sec:" "$output_file" 2>/dev/null | awk '{print $2}' | head -1)
    local latency_avg=$(grep "Latency" "$output_file" 2>/dev/null | grep -v "Thread" | head -1 | awk '{print $2}')
    local latency_stdev=$(grep "Latency" "$output_file" 2>/dev/null | grep -v "Thread" | head -1 | awk '{print $3}')
    local latency_max=$(grep "Latency" "$output_file" 2>/dev/null | grep -v "Thread" | head -1 | awk '{print $4}')
    local latency_pct_stddev=$(grep "Latency" "$output_file" 2>/dev/null | grep -v "Thread" | head -1 | awk '{print $5}')
    
    local req_per_sec=$(grep "Req/Sec" "$output_file" 2>/dev/null | grep -v "Thread" | head -1 | awk '{print $2}')
    local req_per_sec_stdev=$(grep "Req/Sec" "$output_file" 2>/dev/null | grep -v "Thread" | head -1 | awk '{print $3}')
    local req_per_sec_max=$(grep "Req/Sec" "$output_file" 2>/dev/null | grep -v "Thread" | head -1 | awk '{print $4}')
    local req_per_sec_pct_stddev=$(grep "Req/Sec" "$output_file" 2>/dev/null | grep -v "Thread" | head -1 | awk '{print $5}')
    
    local total_requests=$(grep "requests in" "$output_file" 2>/dev/null | awk '{print $1}')
    local duration=$(grep "requests in" "$output_file" 2>/dev/null | awk '{print $4}' | sed 's/[^0-9.]//g' | head -1)
    local transfer_total=$(grep "requests in" "$output_file" 2>/dev/null | awk '{print $5, $6}' | head -1)
    local transfer_per_sec=$(grep "Transfer/sec:" "$output_file" 2>/dev/null | awk '{print $2, $3}' | head -1)
    
    # 提取错误响应数
    local non_2xx=$(grep "Non-2xx or 3xx responses:" "$output_file" 2>/dev/null | awk '{print $5}' | head -1)
    
    # 计算成功率
    local success_rate="100.00"
    if [ -n "$total_requests" ] && [ -n "$non_2xx" ] && [ "$total_requests" != "0" ] && [ "$non_2xx" != "0" ]; then
        local success_count=$((total_requests - non_2xx))
        success_rate=$(echo "scale=2; $success_count * 100 / $total_requests" | bc 2>/dev/null || echo "100.00")
    fi
    
    # 提取线程数和连接数
    local threads=$(grep "threads and" "$output_file" 2>/dev/null | awk '{print $1}')
    local connections=$(grep "threads and" "$output_file" 2>/dev/null | awk '{print $4}')
    
    # 格式化输出
    echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
    echo -e "${BOLD}测试: ${test_name}${NC}"
    echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
    
    echo -e "${YELLOW}📋 测试配置:${NC}"
    if [ -n "$threads" ]; then
        echo -e "   线程数:   ${BOLD}${threads}${NC}"
    fi
    if [ -n "$connections" ]; then
        echo -e "   连接数:   ${BOLD}${connections}${NC}"
    fi
    if [ -n "$duration" ]; then
        echo -e "   时长:     ${BOLD}${duration}${NC} seconds"
    fi
    echo ""
    
    if [ -n "$qps" ] && [ "$qps" != "0" ]; then
        echo -e "${GREEN}📊 QPS (每秒请求数):${NC}     ${BOLD}${qps}${NC} requests/sec"
    fi
    
    if [ -n "$total_requests" ]; then
        echo -e "${GREEN}📈 总请求数:${NC}            ${BOLD}${total_requests}${NC} requests"
        if [ -n "$non_2xx" ] && [ "$non_2xx" != "0" ]; then
            local success_count=$((total_requests - non_2xx))
            echo -e "${GREEN}   成功请求:${NC}          ${BOLD}${success_count}${NC} requests"
            echo -e "${RED}   失败请求:${NC}          ${BOLD}${non_2xx}${NC} requests"
        fi
    fi
    
    echo ""
    echo -e "${YELLOW}⏳ 延迟统计 (Latency):${NC}"
    if [ -n "$latency_avg" ]; then
        echo -e "   平均值:   ${BOLD}${latency_avg}${NC}"
    fi
    if [ -n "$latency_stdev" ]; then
        echo -e "   标准差:   ${latency_stdev}"
    fi
    if [ -n "$latency_max" ]; then
        echo -e "   最大值:   ${RED}${latency_max}${NC}"
    fi
    if [ -n "$latency_pct_stddev" ]; then
        echo -e "   分布:     ${latency_pct_stddev}"
    fi
    
    echo ""
    echo -e "${YELLOW}🚀 吞吐量统计 (Req/Sec):${NC}"
    if [ -n "$req_per_sec" ]; then
        echo -e "   平均值:   ${BOLD}${req_per_sec}${NC} req/sec"
    fi
    if [ -n "$req_per_sec_stdev" ]; then
        echo -e "   标准差:   ${req_per_sec_stdev}"
    fi
    if [ -n "$req_per_sec_max" ]; then
        echo -e "   最大值:   ${GREEN}${req_per_sec_max}${NC} req/sec"
    fi
    if [ -n "$req_per_sec_pct_stddev" ]; then
        echo -e "   分布:     ${req_per_sec_pct_stddev}"
    fi
    
    echo ""
    echo -e "${YELLOW}📡 网络传输:${NC}"
    if [ -n "$transfer_total" ]; then
        echo -e "   总传输:   ${transfer_total}"
    fi
    if [ -n "$transfer_per_sec" ]; then
        echo -e "   传输速率: ${BOLD}${transfer_per_sec}${NC}"
    fi
    
    echo ""
    if [ -n "$success_rate" ]; then
        if (( $(echo "$success_rate >= 99" | bc -l 2>/dev/null || echo 0) )); then
            echo -e "${YELLOW}✅ 成功率:${NC}             ${GREEN}${BOLD}${success_rate}%${NC}"
        elif (( $(echo "$success_rate >= 95" | bc -l 2>/dev/null || echo 0) )); then
            echo -e "${YELLOW}⚠️  成功率:${NC}             ${YELLOW}${BOLD}${success_rate}%${NC}"
        else
            echo -e "${YELLOW}❌ 成功率:${NC}             ${RED}${BOLD}${success_rate}%${NC}"
        fi
    fi
    
    if [ -n "$non_2xx" ] && [ "$non_2xx" != "0" ]; then
        echo -e "${YELLOW}❌ 错误响应数:${NC}          ${RED}${BOLD}${non_2xx}${NC}"
    fi
    
    echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
    echo ""
    
    # 返回JSON格式的数据（便于后续处理）
    cat << EOF
{
  "test_name": "$test_name",
  "qps": "$qps",
  "total_requests": "$total_requests",
  "duration": "$duration",
  "latency": {
    "avg": "$latency_avg",
    "stdev": "$latency_stdev",
    "max": "$latency_max",
    "pct_stddev": "$latency_pct_stddev"
  },
  "req_per_sec": {
    "avg": "$req_per_sec",
    "stdev": "$req_per_sec_stdev",
    "max": "$req_per_sec_max",
    "pct_stddev": "$req_per_sec_pct_stddev"
  },
  "transfer": {
    "total": "$transfer_total",
    "per_sec": "$transfer_per_sec"
  },
  "errors": {
    "non_2xx": "$non_2xx",
    "total_requests": "$total_requests"
  },
  "success_rate": "$success_rate",
  "config": {
    "threads": "$threads",
    "connections": "$connections",
    "duration": "$duration"
  }
}
EOF
}

# 运行wrk测试并提取指标
# 用法: run_wrk_test <test_name> <url> <threads> <connections> <duration> <script_file>
run_wrk_test() {
    local test_name="$1"
    local url="$2"
    local threads="$3"
    local connections="$4"
    local duration="$5"
    local script_file="${6:-}"
    local result_dir="${7:-$(pwd)/results}"
    
    mkdir -p "$result_dir"
    local result_file="$result_dir/$(echo "$test_name" | tr ' ' '_' | tr '/' '_').txt"
    local json_file="$result_dir/$(echo "$test_name" | tr ' ' '_' | tr '/' '_').json"
    
    echo -e "${BLUE}[测试] ${test_name}${NC}"
    echo -e "参数: 线程数=$threads, 连接数=$connections, 持续时间=${duration}s"
    echo ""
    
    # 运行wrk测试
    if [ -n "$script_file" ] && [ -f "$script_file" ]; then
        wrk -t"$threads" -c"$connections" -d"$duration" -s "$script_file" "$url" > "$result_file" 2>&1
    else
        wrk -t"$threads" -c"$connections" -d"$duration" "$url" > "$result_file" 2>&1
    fi
    
    local wrk_exit_code=$?
    
    # 提取并显示指标
    if [ $wrk_exit_code -eq 0 ]; then
        parse_wrk_output "$result_file" "$test_name" > "$json_file" 2>/dev/null || true
        parse_wrk_output "$result_file" "$test_name" | grep -v "^{"
        return 0
    else
        echo -e "${RED}测试失败 (退出码: $wrk_exit_code)${NC}"
        echo "详细输出:"
        tail -20 "$result_file"
        return 1
    fi
}

# 解析k6输出并提取关键指标
parse_k6_output() {
    local output_file="$1"
    local test_name="$2"
    
    if [ ! -f "$output_file" ]; then
        echo "错误: 文件不存在 $output_file"
        return 1
    fi
    
    # 提取HTTP请求相关指标
    local http_reqs=$(grep "http_reqs" "$output_file" | grep -oP '\d+' | head -1)
    local http_req_duration_avg=$(grep "http_req_duration" "$output_file" | grep -oP 'avg=[^,\s]+' | cut -d'=' -f2)
    local http_req_duration_min=$(grep "http_req_duration" "$output_file" | grep -oP 'min=[^,\s]+' | cut -d'=' -f2)
    local http_req_duration_max=$(grep "http_req_duration" "$output_file" | grep -oP 'max=[^,\s]+' | cut -d'=' -f2)
    local http_req_duration_p90=$(grep "http_req_duration" "$output_file" | grep -oP 'p\(90\)=[^,\s]+' | cut -d'=' -f2)
    local http_req_duration_p95=$(grep "http_req_duration" "$output_file" | grep -oP 'p\(95\)=[^,\s]+' | cut -d'=' -f2)
    
    # 提取WebSocket相关指标
    local ws_connecting=$(grep "ws_connecting" "$output_file" | grep -oP 'avg=[^,\s]+' | cut -d'=' -f2)
    local ws_msgs_received=$(grep "ws_msgs_received" "$output_file" | grep -oP '\d+' | head -1)
    local ws_msgs_sent=$(grep "ws_msgs_sent" "$output_file" | grep -oP '\d+' | head -1)
    
    # 提取数据统计
    local data_received=$(grep "data_received" "$output_file" | grep -oP '\d+[.\d]*\s+\w+' | head -1)
    local data_sent=$(grep "data_sent" "$output_file" | grep -oP '\d+[.\d]*\s+\w+' | head -1)
    
    # 提取错误率
    local http_req_failed=$(grep "http_req_failed" "$output_file" | grep -oP '\d+\.\d+%' | head -1 || echo "0.00%")
    local success_rate=$(echo "$http_req_failed" | awk '{print 100 - $1}' | sed 's/%//' || echo "100.00")
    
    # 格式化输出
    echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
    echo -e "${BOLD}测试: ${test_name} (k6)${NC}"
    echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
    
    if [ -n "$http_reqs" ]; then
        echo -e "${GREEN}📊 HTTP请求总数:${NC}       ${BOLD}${http_reqs}${NC}"
    fi
    
    echo ""
    echo -e "${YELLOW}⏳ HTTP请求延迟:${NC}"
    if [ -n "$http_req_duration_avg" ]; then
        echo -e "   平均值:   ${BOLD}${http_req_duration_avg}${NC}"
    fi
    if [ -n "$http_req_duration_min" ]; then
        echo -e "   最小值:   ${GREEN}${http_req_duration_min}${NC}"
    fi
    if [ -n "$http_req_duration_max" ]; then
        echo -e "   最大值:   ${RED}${http_req_duration_max}${NC}"
    fi
    if [ -n "$http_req_duration_p90" ]; then
        echo -e "   P90:      ${http_req_duration_p90}"
    fi
    if [ -n "$http_req_duration_p95" ]; then
        echo -e "   P95:      ${BOLD}${http_req_duration_p95}${NC}"
    fi
    
    if [ -n "$ws_connecting" ]; then
        echo ""
        echo -e "${YELLOW}🔌 WebSocket连接:${NC}"
        echo -e "   连接时间: ${ws_connecting}"
    fi
    
    if [ -n "$ws_msgs_received" ] || [ -n "$ws_msgs_sent" ]; then
        echo ""
        echo -e "${YELLOW}💬 WebSocket消息:${NC}"
        if [ -n "$ws_msgs_received" ]; then
            echo -e "   接收:     ${BOLD}${ws_msgs_received}${NC} 条"
        fi
        if [ -n "$ws_msgs_sent" ]; then
            echo -e "   发送:     ${BOLD}${ws_msgs_sent}${NC} 条"
        fi
    fi
    
    echo ""
    echo -e "${YELLOW}📡 数据传输:${NC}"
    if [ -n "$data_received" ]; then
        echo -e "   接收:     ${data_received}"
    fi
    if [ -n "$data_sent" ]; then
        echo -e "   发送:     ${data_sent}"
    fi
    
    echo ""
    echo -e "${YELLOW}✅ 成功率:${NC}               ${GREEN}${BOLD}${success_rate}%${NC}"
    if [ -n "$http_req_failed" ] && [ "$http_req_failed" != "0.00%" ]; then
        echo -e "${RED}❌ 失败率:${NC}               ${http_req_failed}"
    fi
    
    echo -e "${CYAN}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
    echo ""
}

# 运行k6测试并提取指标
run_k6_test() {
    local test_name="$1"
    local script_file="$2"
    local result_dir="${3:-$(pwd)/results}"
    
    mkdir -p "$result_dir"
    local result_file="$result_dir/$(echo "$test_name" | tr ' ' '_' | tr '/' '_')_k6.txt"
    
    # 检查k6是否安装
    if ! command -v k6 >/dev/null 2>&1; then
        echo -e "${RED}错误: k6 未安装${NC}"
        echo "提示: 安装k6: sudo apt-get install k6"
        return 1
    fi
    
    # 检查脚本文件是否存在
    if [ ! -f "$script_file" ]; then
        echo -e "${RED}错误: k6脚本文件不存在: $script_file${NC}"
        return 1
    fi
    
    echo -e "${BLUE}正在运行k6测试...${NC}"
    echo "脚本: $script_file"
    echo "结果将保存到: $result_file"
    echo ""
    
    # 运行k6测试（显示进度）
    echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
    k6 run "$script_file" 2>&1 | tee "$result_file"
    local k6_exit_code=${PIPESTATUS[0]}
    echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
    echo ""
    
    # 提取并显示指标
    if [ $k6_exit_code -eq 0 ]; then
        echo -e "${GREEN}✓ k6测试完成，正在提取指标...${NC}"
        echo ""
        parse_k6_output "$result_file" "$test_name"
        return 0
    else
        echo -e "${RED}✗ k6测试失败 (退出码: $k6_exit_code)${NC}"
        echo ""
        echo "详细错误信息:"
        tail -30 "$result_file"
        return 1
    fi
}

# 生成测试报告摘要
generate_test_summary() {
    local result_dir="$1"
    local report_file="$result_dir/test_summary_$(date +%Y%m%d_%H%M%S).txt"
    
    echo -e "${BLUE}正在生成测试报告摘要...${NC}"
    echo ""
    
    {
        echo "=========================================="
        echo "压力测试报告摘要"
        echo "生成时间: $(date '+%Y-%m-%d %H:%M:%S')"
        echo "=========================================="
        echo ""
        
        # 汇总所有测试结果
        for json_file in "$result_dir"/*.json; do
            if [ -f "$json_file" ]; then
                echo "测试: $(basename "$json_file" .json)"
                cat "$json_file" | grep -E "(test_name|qps|total_requests|success_rate)" | head -5
                echo ""
            fi
        done
    } > "$report_file"
    
    echo -e "${GREEN}报告已保存到: $report_file${NC}"
    cat "$report_file"
}

# 导出函数以便其他脚本使用
export -f parse_wrk_output
export -f run_wrk_test
export -f parse_k6_output
export -f run_k6_test
export -f generate_test_summary

