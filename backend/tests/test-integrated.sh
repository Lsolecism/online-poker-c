#!/bin/bash
# 测试integrated-test.sh是否正确调用子脚本

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

echo "测试调用 prepare-test-users.sh..."
if USER_COUNT=3 bash "$SCRIPT_DIR/prepare-test-users.sh" 2>&1 | head -20; then
    echo "子脚本返回成功"
else
    echo "子脚本返回失败，退出码: $?"
fi

echo "测试完成，integrated-test.sh 应该继续执行"
