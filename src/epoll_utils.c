#include "epoll_utils.h"

int enable_epollout(int epoll_fd, client_t *client)
{
    struct epoll_event event;
    event.events = EPOLLIN | EPOLLOUT | EPOLLET; // use edge-triggered mode for the client socket
    event.data.ptr = client;                     // store the client struct pointer in the event

    if (epoll_ctl(epoll_fd, EPOLL_CTL_MOD, client->fd, &event) == -1) // modify the client socket in the epoll instance
    {
        perror("epoll_ctl failed");
        return -1;
    }

    return 0;
}

int disable_epollout(int epoll_fd, client_t *client)
{
    struct epoll_event event;
    event.events = EPOLLIN | EPOLLET; // use edge-triggered mode for the client socket
    event.data.ptr = client;          // store the client struct pointer in the event

    if (epoll_ctl(epoll_fd, EPOLL_CTL_MOD, client->fd, &event) == -1) // modify the client socket in the epoll instance
    {
        perror("epoll_ctl failed");
        return -1;
    }

    return 0;
}

int enable_epollin(int epoll_fd, client_t *client)
{
    struct epoll_event event;
    event.events = EPOLLIN | EPOLLET; // use edge-triggered mode for the client socket
    event.data.ptr = client;          // store the client struct pointer in the event

    if (epoll_ctl(epoll_fd, EPOLL_CTL_MOD, client->fd, &event) == -1) // modify the client socket in the epoll instance
    {
        perror("epoll_ctl failed");
        return -1;
    }

    return 0;
}

int disable_epollin(int epoll_fd, client_t *client)
{
    struct epoll_event event;
    event.events = EPOLLOUT | EPOLLET; // use edge-triggered mode for the client socket
    event.data.ptr = client;           // store the client struct pointer in the event

    if (epoll_ctl(epoll_fd, EPOLL_CTL_MOD, client->fd, &event) == -1) // modify the client socket in the epoll instance
    {
        perror("epoll_ctl failed");
        return -1;
    }

    return 0;
}