//
// Created by yiyu on 2025/12/15.
//
#include "thread_pool.h"
#include "../utils/log.h"
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

// 工作线程函数
static void* worker_thread(void *arg) {
    ThreadPool *pool = (ThreadPool*)arg;

    while (1) {
        pthread_mutex_lock(&pool->mutex);

        // 等待任务或关闭信号
        while (pool->task_queue_head == NULL && !pool->shutdown) {
            pthread_cond_wait(&pool->cond, &pool->mutex);
        }

        // 如果关闭且没有任务，退出
        if (pool->shutdown && pool->task_queue_head == NULL) {
            pthread_mutex_unlock(&pool->mutex);
            break;
        }

        // 取出任务
        Task *task = pool->task_queue_head;
        if (task) {
            pool->task_queue_head = task->next;
            if (!pool->task_queue_head) {
                pool->task_queue_tail = NULL;
            }
            pool->pending_tasks--;
        }

        pthread_mutex_unlock(&pool->mutex);

        // 执行任务
        if (task) {
            task->func(task->arg);
            free(task);
        }
    }

    return NULL;
}

// 创建线程池
ThreadPool* thread_pool_create(int thread_count) {
    if (thread_count <= 0) {
        thread_count = 4;  // 默认4个线程
    }

    ThreadPool *pool = malloc(sizeof(ThreadPool));
    if (!pool) {
        LOG_ERROR("创建线程池失败：内存分配失败");
        return NULL;
    }

    memset(pool, 0, sizeof(ThreadPool));
    pool->thread_count = thread_count;
    pool->shutdown = false;
    pool->pending_tasks = 0;
    pool->task_queue_head = NULL;
    pool->task_queue_tail = NULL;

    if (pthread_mutex_init(&pool->mutex, NULL) != 0) {
        LOG_ERROR("初始化线程池互斥锁失败");
        free(pool);
        return NULL;
    }

    if (pthread_cond_init(&pool->cond, NULL) != 0) {
        LOG_ERROR("初始化线程池条件变量失败");
        pthread_mutex_destroy(&pool->mutex);
        free(pool);
        return NULL;
    }

    // 创建工作线程
    pool->threads = malloc(sizeof(pthread_t) * thread_count);
    if (!pool->threads) {
        LOG_ERROR("分配线程数组失败");
        pthread_mutex_destroy(&pool->mutex);
        pthread_cond_destroy(&pool->cond);
        free(pool);
        return NULL;
    }

    for (int i = 0; i < thread_count; i++) {
        if (pthread_create(&pool->threads[i], NULL, worker_thread, pool) != 0) {
            LOG_ERROR("创建线程 %d 失败", i);
            // 清理已创建的线程
            pool->shutdown = true;
            pthread_cond_broadcast(&pool->cond);
            for (int j = 0; j < i; j++) {
                pthread_join(pool->threads[j], NULL);
            }
            free(pool->threads);
            pthread_mutex_destroy(&pool->mutex);
            pthread_cond_destroy(&pool->cond);
            free(pool);
            return NULL;
        }
    }

    LOG_INFO("线程池创建成功，线程数: %d", thread_count);
    return pool;
}

// 销毁线程池
void thread_pool_destroy(ThreadPool *pool) {
    if (!pool) {
        return;
    }

    // 关闭线程池
    pthread_mutex_lock(&pool->mutex);
    pool->shutdown = true;
    pthread_cond_broadcast(&pool->cond);
    pthread_mutex_unlock(&pool->mutex);

    // 等待所有线程退出
    for (int i = 0; i < pool->thread_count; i++) {
        pthread_join(pool->threads[i], NULL);
    }

    // 清理剩余任务
    Task *task = pool->task_queue_head;
    while (task) {
        Task *next = task->next;
        free(task);
        task = next;
    }

    free(pool->threads);
    pthread_mutex_destroy(&pool->mutex);
    pthread_cond_destroy(&pool->cond);
    free(pool);

    LOG_INFO("线程池已销毁");
}

// 提交任务
int thread_pool_submit(ThreadPool *pool, TaskFunc func, void *arg) {
    if (!pool || !func) {
        return -1;
    }

    // 创建任务
    Task *task = malloc(sizeof(Task));
    if (!task) {
        LOG_ERROR("分配任务内存失败");
        return -1;
    }

    task->func = func;
    task->arg = arg;
    task->next = NULL;

    // 加入队列
    pthread_mutex_lock(&pool->mutex);

    if (pool->shutdown) {
        pthread_mutex_unlock(&pool->mutex);
        free(task);
        return -1;
    }

    if (pool->task_queue_tail) {
        pool->task_queue_tail->next = task;
    } else {
        pool->task_queue_head = task;
    }
    pool->task_queue_tail = task;
    pool->pending_tasks++;

    pthread_cond_signal(&pool->cond);
    pthread_mutex_unlock(&pool->mutex);

    return 0;
}

// 等待所有任务完成
void thread_pool_wait(ThreadPool *pool) {
    if (!pool) {
        return;
    }

    pthread_mutex_lock(&pool->mutex);
    while (pool->pending_tasks > 0 || pool->task_queue_head != NULL) {
        pthread_cond_wait(&pool->cond, &pool->mutex);
    }
    pthread_mutex_unlock(&pool->mutex);
}