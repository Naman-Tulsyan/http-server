#include <stdio.h>
#include <unistd.h>		// -> Linux System Call. eg- read(), write(), close()
#include <sys/socket.h> // -> socket(), bind(), listen(), accept()
#include <netinet/in.h> // -> sockaddr_in, IPv4 address family
#include <arpa/inet.h>	// -> provides definitions for internet operations, like converting IP addresses
#include <string.h>
#include <stdlib.h> // -> for memory allocation, process control, conversions and others

#include <fcntl.h>	   // -> File control options, like fcntl() for setting non-blocking mode
#include <sys/epoll.h> // -> epoll API for scalable I/O event notification
#include <errno.h>	   // -> Error number definitions, used for error handling
#include <stdbool.h>   // -> Boolean type support
#include <pthread.h>   // -> POSIX threads for multithreading support
#include <stdatomic.h> // -> Atomic operations for thread-safe counters and flags

#define PORT 8080
#define MAX_EVENTS 64

#define MAX_WORKERS 4

#include "utils.h"
#include "client.h"
#include "epoll_utils.h"
#include "http.h"
#include "queue.h"

task_queue_t task_queue;

void *worker_thread(void *arg)
{
	int *epoll_fd_ptr = (int *)arg;
	int epoll_fd = *epoll_fd_ptr;

	while (1)
	{
		task_t task = pop_task(&task_queue);
		client_t *client = task.client;

		http_request_t request = {0};
		if (parse_http_request(client->read_buffer, &request) == -1)
		{
			reset_client(client);
			printf("Failed to parse HTTP request for client fd %d, disconnecting\n", client->fd);
			client->state = CLIENT_CLOSING; // Update the client state to closing
			if (enable_epollout(epoll_fd, client) == -1)
			{
				reset_client(client);
				printf("Failed to enable EPOLLOUT for client fd %d, disconnecting\n", client->fd);
				client->state = CLIENT_CLOSING; // Update the client state to closing
			}
			continue;
		}

		int state = build_response(client, &request);
		if (state == -1)
		{
			reset_client(client);
			printf("Failed to build response for client fd %d, disconnecting\n", client->fd);
			client->state = CLIENT_CLOSING; // Update the client state to closing
			if (enable_epollout(epoll_fd, client) == -1)
			{
				reset_client(client);
				printf("Failed to enable EPOLLOUT for client fd %d, disconnecting\n", client->fd);
				client->state = CLIENT_CLOSING; // Update the client state to closing
			}
			continue;
		}

		client->state = CLIENT_WRITING; // Update the client state to writing

		if (enable_epollout(epoll_fd, client) == -1)
		{
			reset_client(client);
			printf("Failed to enable EPOLLOUT for client fd %d, disconnecting\n", client->fd);
			client->state = CLIENT_CLOSING; // Update the client state to closing
		}
	}
	return NULL;
}

int main()
{
	struct sockaddr_in address; // -> struct sockaddr_in is a structure that contains an internet address. It is used with IPv4 addresses.
	memset(&address, 0, sizeof(address));

	// linux treat everything as file, and assign a file descriptor integer to it.
	int server_fd = socket(AF_INET, SOCK_STREAM, 0); // -> socket() creates an endpoint for communication and returns a file descriptor that refers to that endpoint. AF_INET is the address family for IPv4, SOCK_STREAM means it is a TCP socket, and 0 means we are using the default protocol (TCP in this case).
	if (server_fd < 0)
	{
		perror("socket failed");
		exit(EXIT_FAILURE);
	}

	// when we close a server, tcp connection will be in TIME_WAIT state for 2 minutes, so if we try to run the server again, it will give "Address already in use" error. To avoid this, we can set SO_REUSEADDR option.
	int opt = 1;
	if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0)
	{
		perror("setsockopt failed");
		exit(EXIT_FAILURE);
	}

	address.sin_family = AF_INET;		  // -> AF_INET is the address family for IPv4 addresses
	address.sin_addr.s_addr = INADDR_ANY; // --> connect to any IP address of the machine
	address.sin_port = htons(PORT);		  // --> computer may stores byte differently while network uses big-endian, so we need to convert it to network byte order (host to network short)

	if (bind(server_fd, (struct sockaddr *)&address, sizeof(address)) < 0)
	{
		perror("bind failed");
		exit(EXIT_FAILURE);
	}

	if (listen(server_fd, SOMAXCONN) < 0) // SOMAXCONN is the maximum number of connections that can be queued for acceptance. It is defined in <sys/socket.h> and its value may vary depending on the system. It is usually set to a high value (like 128 or 256) to allow many simultaneous connections.
	{
		perror("listen failed");
		exit(EXIT_FAILURE);
	}

	if (make_socket_non_blocking(server_fd) == -1) // make the server socket non-blocking, so that it doesn't block the accept() call
	{
		exit(EXIT_FAILURE);
	}

	printf("Server is running on http://localhost:%d\n", PORT);

	int epoll_fd = epoll_create1(0); // create an epoll instance
	if (epoll_fd == -1)
	{
		perror("epoll_create1 failed");
		exit(EXIT_FAILURE);
	}

	struct epoll_event event;
	event.events = EPOLLIN | EPOLLET; // for edge-triggered mode, we need to use EPOLLET flag, and we are interested in read events (EPOLLIN)
	event.data.fd = server_fd;
	if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, server_fd, &event) == -1) // add the server socket to the epoll instance
	{
		perror("epoll_ctl failed");
		exit(EXIT_FAILURE);
	}

	// intialize the task queue
	task_queue.head = 0;
	task_queue.tail = 0;
	task_queue.count = 0;
	pthread_mutex_init(&task_queue.mutex, NULL);
	pthread_cond_init(&task_queue.cond, NULL);

	int *epoll_fd_ptr = malloc(sizeof(int));
	if (epoll_fd_ptr == NULL)
	{
		perror("malloc failed");
		exit(EXIT_FAILURE);
	}
	*epoll_fd_ptr = epoll_fd;

	// initialize worker threads
	pthread_t workers[MAX_WORKERS];
	for (int i = 0; i < MAX_WORKERS; i++)
	{
		if (pthread_create(&workers[i], NULL, worker_thread, epoll_fd_ptr) != 0)
		{
			perror("pthread_create failed");
			exit(EXIT_FAILURE);
		}
		pthread_detach(workers[i]); // Detach the thread so that it cleans up after itself when it finishes
	}

	while (1)
	{
		struct epoll_event events[MAX_EVENTS];
		int no_events = epoll_wait(epoll_fd, events, MAX_EVENTS, -1); // wait for events and give no of ready file descriptors, -1 means wait indefinitely
		if (no_events == -1)
		{
			if (errno == EINTR) // if epoll_wait was interrupted by a signal, we can just continue
			{
				continue;
			}
			perror("epoll_wait failed");
			exit(EXIT_FAILURE);
		}

		for (int i = 0; i < no_events; i++)
		{
			if (events[i].data.fd == server_fd) // if the event is on the server socket, it means a new client is trying to connect
			{
				while (1) // accept all incoming connections
				{
					struct sockaddr_in client_address;
					socklen_t client_address_len = sizeof(client_address);
					int client_fd = accept(server_fd, (struct sockaddr *)&client_address, &client_address_len); // accept the new connection
					if (client_fd == -1)
					{
						if (errno == EAGAIN || errno == EWOULDBLOCK)
						{
							// We have processed all incoming connections.
							break;
						}
						else
						{
							perror("accept failed");
							break;
						}
					}

					client_t *new_client = malloc(sizeof(client_t)); // allocate memory for the new client
					if (new_client == NULL)
					{
						perror("malloc failed");
						close(client_fd);
						continue;
					}
					memset(new_client, 0, sizeof(client_t)); // initialize the new client struct to zero
					new_client->fd = client_fd;
					new_client->state = CLIENT_READING; // set the initial state of the new client

					if (make_socket_non_blocking(client_fd) == -1) // make the client socket non-blocking
					{
						close(client_fd);
						free(new_client);
						continue;
					}

					struct epoll_event event;
					event.events = EPOLLIN | EPOLLET;								 // use edge-triggered mode for the client socket
					event.data.ptr = new_client;									 // store the client struct pointer in the event data
					if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, client_fd, &event) == -1) // add the client socket to the epoll instance
					{
						perror("epoll_ctl failed");
						disconnect_client(new_client, epoll_fd);
						continue;
					}
				}
			}
			else // if the event is on a client socket, it means the client has sent data or is ready to receive data
			{
				client_t *client = (client_t *)events[i].data.ptr; // get the client struct pointer from the event data
				if (client->state == CLIENT_CLOSING)			   // if the client state is closing, it means the client has been disconnected, so we can skip processing this event
				{
					printf("Client fd %d is in closing state, disconnecting\n", client->fd);
					disconnect_client(client, epoll_fd);
					continue;
				}
				if (events[i].events & (EPOLLERR | EPOLLHUP)) // if the event is an error or hang up event
				{
					reset_client(client);
					printf("EPOLLERR or EPOLLHUP event for client fd %d, disconnecting\n", client->fd);
					disconnect_client(client, epoll_fd);
					continue;
				}

				if (events[i].events & EPOLLIN) // if the event is a read event
				{
					int state = handle_read_client(client); // read data from the client

					if (client->state != CLIENT_READING) // if the client state is not reading, it means the client has been disconnected, so we can skip processing this event
					{
						continue;
					}

					switch (state)
					{
					case 1:
						// No action needed, just wait for more data
						break;
					case 0:
					{
						// Push the task to the task queue for worker threads to process
						task_t task;
						task.client = client;
						client->state = CLIENT_BUILDING_RESPONSE;	 // Update the client state to building response
						if (disable_epollin(epoll_fd, client) == -1) // disable EPOLLIN to avoid reading more data while processing the request, also to avoid pushing multiple tasks for the same client to the task queue
						{
							printf("Failed to disable EPOLLIN for client fd %d, disconnecting\n", client->fd);
							reset_client(client);
							disconnect_client(client, epoll_fd);
							break;
						}
						push_task(&task_queue, task, epoll_fd);
						break;
					}
					case -1:
						printf("Failed to handle read for client fd %d, disconnecting\n", client->fd);
						reset_client(client);
						disconnect_client(client, epoll_fd);
						break;
					}
				}

				if (events[i].events & EPOLLOUT) // if the event is a write event
				{
					int state = handle_write_client(client); // write data to the client

					if (client->state != CLIENT_WRITING) // if the client state is not writing, it means the client has been disconnected, so we can skip processing this event
					{
						continue;
					}

					switch (state)
					{
					case 1:
						// No action needed, just wait for the next EPOLLOUT event to continue
						break;
					case 0:
						// all data has been sent, reset the client
						if (!client->keep_alive) // if the connection is not keep-alive, disconnect the client
						{
							disconnect_client(client, epoll_fd);
							break;
						}

						reset_client(client);
						client->state = CLIENT_READING;				  // Update the client state to reading
						if (disable_epollout(epoll_fd, client) == -1) // disable EPOLLOUT to avoid writing more data while waiting for the next request, also to avoid pushing multiple tasks for the same client to the task queue
						{
							printf("Failed to disable EPOLLOUT for client fd %d, disconnecting\n", client->fd);
							disconnect_client(client, epoll_fd);
							break;
						}
						if (enable_epollin(epoll_fd, client) == -1) // enable EPOLLIN to read the next request from the client
						{
							printf("Failed to enable EPOLLIN for client fd %d, disconnecting\n", client->fd);
							disconnect_client(client, epoll_fd);
						}
						break;
					case -1:
						// an error occurred while writing, reset the client and disconnect
						disconnect_client(client, epoll_fd);
						break;
					case -2:
						// client closed the connection, reset the client and disconnect
						disconnect_client(client, epoll_fd);
						break;
					}
				}
			}
		}
	}

	return 0;
}
