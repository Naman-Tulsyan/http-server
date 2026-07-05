#ifndef EPOLL_UTILS_H
#define EPOLL_UTILS_H

#include "client.h"
#include <sys/epoll.h>

int enable_epollout(int epoll_fd, client_t *client);
int disable_epollout(int epoll_fd, client_t *client);
int enable_epollin(int epoll_fd, client_t *client);
int disable_epollin(int epoll_fd, client_t *client);

#endif