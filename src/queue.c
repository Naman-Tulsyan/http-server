#include "queue.h"

void push_task(task_queue_t *queue, task_t task, int epoll_fd)
{
	pthread_mutex_lock(&queue->mutex);
	if (queue->count < MAX_TASKS)
	{
		queue->tasks[queue->tail] = task;
		queue->tail = (queue->tail + 1) % MAX_TASKS;
		queue->count++;
		pthread_cond_signal(&queue->cond);
		pthread_mutex_unlock(&queue->mutex);
	}
	else
	{
		pthread_mutex_unlock(&queue->mutex);
		fprintf(stderr, "Task queue is full\n");
		disconnect_client(task.client, epoll_fd); // Disconnect the client if the task queue is full
	}
}

task_t pop_task(task_queue_t *queue)
{
	pthread_mutex_lock(&queue->mutex);
	while (queue->count == 0)
	{
		pthread_cond_wait(&queue->cond, &queue->mutex);
	}
	task_t task = queue->tasks[queue->head];
	queue->head = (queue->head + 1) % MAX_TASKS;
	queue->count--;
	pthread_mutex_unlock(&queue->mutex);
	return task;
}