#ifndef QUEUE_H
#define QUEUE_H

#include "client.h"
#include <pthread.h>
#include <stdio.h>
#include <errno.h>

#define MAX_TASKS 1024

typedef struct
{
    client_t *client;
} task_t;

typedef struct
{
    task_t tasks[MAX_TASKS];

    int head;
    int tail;
    int count;

    pthread_mutex_t mutex;
    pthread_cond_t cond;
} task_queue_t;

void push_task(task_queue_t *queue, task_t task, int epoll_fd);
task_t pop_task(task_queue_t *queue);

#endif