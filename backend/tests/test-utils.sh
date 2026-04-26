#!/bin/bash
# 测试工具函数是否能正确提取指标

source utils.sh

# 创建一个测试输出文件
TEST_OUTPUT="test_wrk_output.txt"
cat > "$TEST_OUTPUT" << 'WRKOUT'
Running 30s test @ http://localhost:8080
  4 threads and 100 connections
  Thread Stats   Avg      Stdev     Max   +/- Stdev
    Latency    89.45ms   12.34ms  234.56ms   89.12%
    Req/Sec   552.34    123.45   789.01     67.89%
  66234 requests in 30.00s, 12.34MB read
  Non-2xx or 3xx responses: 123
Requests/sec:   2207.80
Transfer/sec:    421.23KB
WRKOUT

echo "测试指标提取功能..."
echo ""
parse_wrk_output "$TEST_OUTPUT" "测试API"
echo ""
rm -f "$TEST_OUTPUT"
