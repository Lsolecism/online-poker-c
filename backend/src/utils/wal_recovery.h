//
// Created by yiyu on 2025/12/25.
//
// WAL 恢复模块

#ifndef PUKER_WAL_RECOVERY_H
#define PUKER_WAL_RECOVERY_H

#include <stdbool.h>

// 执行 WAL 恢复
// 从最新的 checkpoint 开始重放日志，恢复数据
// 返回成功重放的日志条数，失败返回 -1
int wal_recovery_execute(void);

// 检查是否需要执行 WAL 恢复
// 通过检查关闭标志文件来判断是否是正常关闭
// 返回 true 表示需要恢复（可能是崩溃），false 表示不需要恢复（正常关闭）
bool wal_need_recovery(void);

// 标记正常关闭
// 在服务器正常关闭时调用，创建标志文件记录当前序列号
void wal_mark_clean_shutdown(void);

#endif //PUKER_WAL_RECOVERY_H

