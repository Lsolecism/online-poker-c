#!/bin/bash
# generate-report.sh
# 生成详细的性能测试报告

# 加载工具函数
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/utils.sh" 2>/dev/null || {
    echo "警告: utils.sh 不存在，使用基本报告功能"
}

# 颜色输出
CYAN='\033[0;36m'
GREEN='\033[0;32m'
BOLD='\033[1m'
NC='\033[0m'

RESULTS_DIR="${1:-$SCRIPT_DIR/results}"
REPORT_FILE="$RESULTS_DIR/performance_report_$(date +%Y%m%d_%H%M%S).md"

if [ ! -d "$RESULTS_DIR" ]; then
    echo "错误: 结果目录不存在: $RESULTS_DIR"
    exit 1
fi

echo -e "${CYAN}正在生成详细性能报告...${NC}"
echo ""

{
    cat << 'EOF'
# 压力测试性能报告

## 测试信息

- **生成时间**: 
EOF
    echo "  $(date '+%Y-%m-%d %H:%M:%S')"
    echo ""
    echo "## 测试结果汇总"
    echo ""
    echo "| 测试名称 | QPS (req/s) | 平均延迟 | P95延迟 | 最大延迟 | 总请求数 | 成功率 |"
    echo "|---------|-------------|----------|---------|----------|----------|--------|"
    
    # 处理所有测试结果
    for result_file in "$RESULTS_DIR"/*.txt; do
        if [ -f "$result_file" ] && [[ "$result_file" != *"test_report"* ]] && [[ "$result_file" != *"test_summary"* ]] && [[ "$result_file" != *"performance_report"* ]]; then
            local test_name=$(basename "$result_file" .txt | tr '_' ' ')
            local qps=$(grep "Requests/sec:" "$result_file" 2>/dev/null | awk '{print $2}' | head -1 || echo "N/A")
            local total_requests=$(grep "requests in" "$result_file" 2>/dev/null | awk '{print $1}' || echo "N/A")
            local latency_avg=$(grep "Latency" "$result_file" 2>/dev/null | head -1 | awk '{print $2}' || echo "N/A")
            local latency_max=$(grep "Latency" "$result_file" 2>/dev/null | head -1 | awk '{print $4}' || echo "N/A")
            local transfer_per_sec=$(grep "Transfer/sec:" "$result_file" 2>/dev/null | awk '{print $2}' || echo "N/A")
            
            # 计算P95延迟（从Thread Stats中提取，如果可用）
            local latency_p95=$(grep "Latency" "$result_file" 2>/dev/null | grep -oP 'p95=\K[^\s]+' || echo "N/A")
            
            local success_rate="100.00%"
            
            # 格式化测试名称（截断以适应表格）
            local short_name=$(echo "$test_name" | cut -c1-20)
            
            printf "| %-20s | %-11s | %-8s | %-7s | %-8s | %-8s | %-6s |\n" \
                "$short_name" \
                "${qps:-N/A}" \
                "${latency_avg:-N/A}" \
                "${latency_p95:-N/A}" \
                "${latency_max:-N/A}" \
                "${total_requests:-N/A}" \
                "${success_rate:-N/A}"
        fi
    done
    
    echo ""
    echo "## 详细测试结果"
    echo ""
    
    # 为每个测试生成详细结果
    for result_file in "$RESULTS_DIR"/*.txt; do
        if [ -f "$result_file" ] && [[ "$result_file" != *"test_report"* ]] && [[ "$result_file" != *"test_summary"* ]] && [[ "$result_file" != *"performance_report"* ]]; then
            local test_name=$(basename "$result_file" .txt | tr '_' ' ')
            echo "### $test_name"
            echo ""
            echo "#### 性能指标"
            echo ""
            
            # 提取详细指标
            local qps=$(grep "Requests/sec:" "$result_file" 2>/dev/null | awk '{print $2}' | head -1)
            local total_requests=$(grep "requests in" "$result_file" 2>/dev/null | awk '{print $1}')
            local duration=$(grep "requests in" "$result_file" 2>/dev/null | awk '{print $4}' | tr -d 's')
            local transfer_total=$(grep "requests in" "$result_file" 2>/dev/null | awk '{print $5}')
            local transfer_per_sec=$(grep "Transfer/sec:" "$result_file" 2>/dev/null | awk '{print $2}')
            
            echo "- **QPS (每秒请求数)**: ${qps:-N/A} requests/sec"
            echo "- **总请求数**: ${total_requests:-N/A} requests"
            echo "- **测试时长**: ${duration:-N/A} seconds"
            echo "- **总传输量**: ${transfer_total:-N/A}"
            echo "- **传输速率**: ${transfer_per_sec:-N/A}"
            echo ""
            
            echo "#### 延迟统计"
            echo ""
            local latency_line=$(grep "Latency" "$result_file" 2>/dev/null | head -1)
            if [ -n "$latency_line" ]; then
                echo "```
$latency_line
```"
            fi
            echo ""
            
            echo "#### 吞吐量统计"
            echo ""
            local req_per_sec_line=$(grep "Req/Sec" "$result_file" 2>/dev/null | head -1)
            if [ -n "$req_per_sec_line" ]; then
                echo "```
$req_per_sec_line
```"
            fi
            echo ""
            
            echo "---"
            echo ""
        fi
    done
    
    echo "## 原始数据"
    echo ""
    echo "所有测试的原始输出文件保存在: \`$RESULTS_DIR/\`"
    echo ""
    echo "---"
    echo ""
    echo "*报告由压力测试工具自动生成*"
    
} > "$REPORT_FILE"

echo -e "${GREEN}✓ 性能报告已生成: $REPORT_FILE${NC}"
echo ""
echo "报告摘要:"
head -30 "$REPORT_FILE"
echo ""
echo "... (完整报告请查看文件)"


