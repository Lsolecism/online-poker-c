//
// Created by yiyu on 2025/12/15.
//

// 线程池实现（处理业务逻辑）

#ifndef PUKER_THREAD_POOL_H
#define PUKER_THREAD_POOL_H
#include <stdbool.h>
#include <pthread.h>

//任务函数
typedef void (*TaskFunc)(void *arg);

// 任务结构
typedef struct Task {
    TaskFunc func;        // 任务函数
    void *arg;            // 任务参数
    struct Task *next;    // 下一个任务
} Task;

typedef struct {
    pthread_t *threads;
    int thread_count;//线程数量
    Task *task_queue_head;
    Task *task_queue_tail;
    pthread_mutex_t mutex;
    pthread_cond_t cond;
    bool shutdown;
    int pending_tasks;//待处理任务数
}ThreadPool;

ThreadPool* thread_pool_create(int thread_count);
void thread_pool_destroy(ThreadPool* pool);
// 提交任务（异步，立即返回）
int thread_pool_submit(ThreadPool *pool, TaskFunc func, void *arg);
void thread_pool_wait(ThreadPool *pool);

#endif //PUKER_THREAD_POOL_H