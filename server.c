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
#define BUFFER_SIZE 4096
#define MAX_EVENTS 64
#define MAX_TASKS 1024
#define MAX_WORKERS 4
#define MAX_HEADERS 32

typedef struct
{
	char key[64];
	char value[256];
} http_header_t;

typedef struct
{
	char method[16];
	char path[256];
	char version[16];
	http_header_t headers[MAX_HEADERS];
	int header_count;
} http_request_t;

typedef enum
{
	CLIENT_READING,
	CLIENT_BUILDING_RESPONSE,
	CLIENT_WRITING,
	CLIENT_CLOSING
} client_state_t;

typedef struct client
{
	int fd;
	_Atomic client_state_t state;
	bool keep_alive; // Flag to indicate if the connection should be kept alive

	char read_buffer[BUFFER_SIZE * 4]; // Buffer to store incoming data from the client
	size_t read_len;				   // Length of data currently in the read_buffer

	char write_buffer[BUFFER_SIZE * 16]; // Buffer to store data to be sent to the client
	size_t write_len;					 // Length of data currently in the write_buffer
	size_t write_offset;				 // Offset to track how much data has been sent from the write_buffer

} client_t;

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

task_queue_t task_queue;

int parse_request_line(const char *line, http_request_t *request)
{
	if (sscanf(line, "%15s %255s %15s", request->method, request->path, request->version) != 3)
	{
		return -1; // Failed to parse the request line
	}
	return 0; // Successfully parsed the request line
}

int parse_header_line(const char *line, http_header_t *header)
{
	char *colon = strchr(line, ':');
	if (!colon)
	{
		return -1; // Invalid header line
	}

	size_t key_len = colon - line;

	const char *value = colon + 1;
	while (*value == ' ') // Skip any spaces after the colon
	{
		value++;
	}

	size_t value_len = strlen(value);

	if (key_len >= sizeof(header->key) || value_len >= sizeof(header->value))
	{
		return -1; // Key or value too long
	}

	memcpy(header->key, line, key_len);
	header->key[key_len] = '\0'; // Null-terminate the key

	memcpy(header->value, value, value_len);
	header->value[value_len] = '\0'; // Null-terminate the value

	return 0; // Successfully parsed the header line
}

int parse_http_request(const char *request_str, http_request_t *request)
{
	char *request_copy = strdup(request_str); // Create a modifiable copy of the request string by dynamically allocating memory for it. This is necessary because strtok modifies the string it processes.
	if (!request_copy)
	{
		perror("strdup failed");
		return -1; // Memory allocation failed
	}

	char *line = strtok(request_copy, "\r\n");
	if (!line || parse_request_line(line, request) != 0)
	{
		free(request_copy);
		return -1; // Failed to parse the request line
	}

	request->header_count = 0;
	while ((line = strtok(NULL, "\r\n")) && request->header_count < MAX_HEADERS)
	{
		if (parse_header_line(line, &request->headers[request->header_count]) == 0)
		{
			request->header_count++;
		}
		else
		{
			free(request_copy);
			return -1; // Stop parsing headers on error
		}
	}

	free(request_copy);
	return 0; // Successfully parsed the HTTP request
}

const http_header_t *get_header(const http_request_t *request, const char *key)
{
	for (int i = 0; i < request->header_count; i++)
	{
		if (strcasecmp(request->headers[i].key, key) == 0) // Use strcasecmp for case-insensitive comparison of header keys, as http request headers are not case sensitive
		{
			return &request->headers[i]; // Return the header struct if found
		}
	}
	return NULL; // Return NULL if the header is not found
}

const char *get_header_value(const http_request_t *request, const char *key)
{
	const http_header_t *header = get_header(request, key);
	return header ? header->value : NULL; // Return the header value if found, otherwise return NULL
}

void reset_client(client_t *client)
{
	client->read_len = 0;
	client->write_len = 0;
	client->write_offset = 0;
}

void disconnect_client(client_t *client, int epoll_fd)
{
	int client_fd = client->fd;
	printf("Disconnecting client fd %d at memory location %p", client_fd, (void *)client);
	epoll_ctl(epoll_fd, EPOLL_CTL_DEL, client_fd, NULL); // Remove the client fd from epoll
	free(client);
	close(client_fd);
}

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

int enable_epollout(int epoll_fd, client_t *client)
{
	struct epoll_event event;
	event.events = EPOLLIN | EPOLLOUT | EPOLLET; // use edge-triggered mode for the client socket
	event.data.ptr = client;					 // store the client struct pointer in the event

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
	event.data.ptr = client;		  // store the client struct pointer in the event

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
	event.data.ptr = client;		  // store the client struct pointer in the event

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
	event.data.ptr = client;		   // store the client struct pointer in the event

	if (epoll_ctl(epoll_fd, EPOLL_CTL_MOD, client->fd, &event) == -1) // modify the client socket in the epoll instance
	{
		perror("epoll_ctl failed");
		return -1;
	}

	return 0;
}

int make_socket_non_blocking(int fd)
{
	int flags = fcntl(fd, F_GETFL, 0);
	if (flags == -1)
	{
		perror("fcntl F_GETFL failed");
		return -1;
	}

	flags |= O_NONBLOCK;
	if (fcntl(fd, F_SETFL, flags) == -1)
	{
		perror("fcntl F_SETFL failed");
		return -1;
	}

	return 0;
}

int handle_read_client(client_t *client)
{
	int client_fd = client->fd;
	char buffer[BUFFER_SIZE] = {0};

	while (1)
	{
		ssize_t bytes_read = read(client_fd, buffer, BUFFER_SIZE - 1); // -1 to leave space for null terminator
		if (bytes_read > 0)
		{
			if (client->read_len + bytes_read >= sizeof(client->read_buffer))
			{
				fprintf(stderr, "Request too large\n");
				return -1; // Indicate that the client should be disconnected due to request size
			}

			memcpy(client->read_buffer + client->read_len, buffer, bytes_read); // copy the read bytes into the client buffer
			client->read_len += bytes_read;
			client->read_buffer[client->read_len] = '\0'; // Null-terminate the buffer for safety

			if (strstr(client->read_buffer, "\r\n\r\n") != NULL) // Check for end of HTTP headers
			{
				return 0; // End of request headers reached
			}
		}
		else if (bytes_read < 0)
		{
			if (errno == EAGAIN)
			{
				return 1; // no more data to read, try again later
			}
			perror("read failed");
			return -1;
		}

		else if (bytes_read == 0) // Client closed the connection
		{
			return -2; // Indicate that the client has closed the connection
		}
	}
}

int build_response(client_t *client, const http_request_t *request)
{
	bool keep_alive = false;
	const char *connection_header = get_header_value(request, "Connection");
	const char *version = request->version;
	if (strcasecmp(version, "HTTP/1.0") == 0)
	{
		if (connection_header != NULL && strcasecmp(connection_header, "keep-alive") == 0)
		{
			keep_alive = true;
		}
	}
	else if (strcasecmp(version, "HTTP/1.1") == 0)
	{
		keep_alive = true; // HTTP/1.1 defaults to keep-alive unless specified otherwise
		if (connection_header != NULL && strcasecmp(connection_header, "close") == 0)
		{
			keep_alive = false;
		}
	}
	client->keep_alive = keep_alive; // Store the keep-alive status in the client struct

	printf("Received request:\n%s\n", client->read_buffer);

	printf("Method: %s, Path: %s\n", request->method, request->path);

	if (strcmp(request->method, "GET") != 0)
	{
		int header_len = snprintf(client->write_buffer, sizeof(client->write_buffer),
								  "HTTP/1.1 405 Method Not Allowed\r\n"
								  "Server: namantulsyanserver/1.0\r\n"
								  "Connection: %s\r\n"
								  "Content-Type: text/plain\r\n"
								  "Content-Length: %ld\r\n"
								  "\r\n",
								  keep_alive ? "keep-alive" : "close",
								  strlen("405 Method Not Allowed"));

		snprintf(client->write_buffer + header_len, sizeof(client->write_buffer) - header_len, "405 Method Not Allowed");
		client->write_len = header_len + strlen("405 Method Not Allowed");
		client->write_offset = 0;

		return 0;
	}

	if (strstr(request->path, "..") != NULL)
	{
		int header_len = snprintf(client->write_buffer, sizeof(client->write_buffer),
								  "HTTP/1.1 400 Bad Request\r\n"
								  "Server: namantulsyanserver/1.0\r\n"
								  "Connection: %s\r\n"
								  "Content-Type: text/plain\r\n"
								  "Content-Length: %ld\r\n"
								  "\r\n",
								  keep_alive ? "keep-alive" : "close",
								  strlen("400 Bad Request"));

		snprintf(client->write_buffer + header_len, sizeof(client->write_buffer) - header_len, "400 Bad Request");
		client->write_len = header_len + strlen("400 Bad Request");
		client->write_offset = 0;

		return 0;
	}

	char file_path[512] = {0};
	if (strcmp(request->path, "/") == 0)
	{
		snprintf(file_path, sizeof(file_path), "www/index.html");
	}
	else if (strchr(request->path, '.') == NULL)
	{
		snprintf(file_path, sizeof(file_path), "www%s.html", request->path);
	}
	else
	{
		snprintf(file_path, sizeof(file_path), "www%s", request->path);
	}

	const char *content_type = "text/plain"; // default content type
	if (strstr(file_path, ".html") != NULL)
	{
		content_type = "text/html";
	}
	else if (strstr(file_path, ".css") != NULL)
	{
		content_type = "text/css";
	}
	else if (strstr(file_path, ".js") != NULL)
	{
		content_type = "application/javascript";
	}
	else if (strstr(file_path, ".json") != NULL)
	{
		content_type = "application/json";
	}
	else if (strstr(file_path, ".txt") != NULL)
	{
		content_type = "text/plain";
	}
	else if (strstr(file_path, ".ico") != NULL)
	{
		content_type = "image/x-icon";
	}
	else if (strstr(file_path, ".jpg") != NULL || strstr(file_path, ".jpeg") != NULL)
	{
		content_type = "image/jpeg";
	}
	else if (strstr(file_path, ".png") != NULL)
	{
		content_type = "image/png";
	}
	else if (strstr(file_path, ".gif") != NULL)
	{
		content_type = "image/gif";
	}

	FILE *file = fopen(file_path, "rb"); // -> reading the file in binary mode bcoz later we also need to server image file, not only text file
	if (file == NULL)
	{
		perror("fopen failed");
		int header_len = snprintf(client->write_buffer, sizeof(client->write_buffer),
								  "HTTP/1.1 404 Not Found\r\n"
								  "Server: namantulsyanserver/1.0\r\n"
								  "Connection: %s\r\n"
								  "Content-Type: text/plain\r\n"
								  "Content-Length: %ld\r\n"
								  "\r\n",
								  keep_alive ? "keep-alive" : "close",
								  strlen("404 Not Found"));
		snprintf(client->write_buffer + header_len, sizeof(client->write_buffer) - header_len, "404 Not Found");
		client->write_len = header_len + strlen("404 Not Found");
		client->write_offset = 0;
	}
	else
	{
		fseek(file, 0, SEEK_END);
		long file_size = ftell(file);
		if (file_size < 0)
		{
			perror("ftell failed");
			fclose(file);
			return -1;
		}
		fseek(file, 0, SEEK_SET);

		char *file_content = malloc(file_size + 1); // +1 for null terminator
		if (file_content == NULL)
		{
			perror("malloc failed");
			fclose(file);
			return -1;
		}

		long bytes_read = fread(file_content, 1, file_size, file);
		if (bytes_read != file_size)
		{
			perror("fread failed");
			free(file_content);
			fclose(file);
			return -1;
		}
		file_content[file_size] = '\0'; // Null-terminate the content for safety
		fclose(file);

		int header_len = snprintf(client->write_buffer, sizeof(client->write_buffer),
								  "HTTP/1.1 200 OK\r\n"
								  "Server: namantulsyanserver/1.0\r\n"
								  "Connection: %s\r\n"
								  "Content-Type: %s\r\n"
								  "Content-Length: %ld\r\n"
								  "\r\n",
								  keep_alive ? "keep-alive" : "close",
								  content_type, file_size);
		if (header_len < 0 || header_len >= (int)sizeof(client->write_buffer))
		{
			fprintf(stderr, "Header too large\n");
			free(file_content);
			return -1;
		}
		memcpy(client->write_buffer + header_len, file_content, file_size);
		client->write_len = header_len + file_size;
		client->write_offset = 0;
		free(file_content);
	}

	return 0;
}

int handle_write_client(client_t *client)
{
	int client_fd = client->fd;

	while (client->write_offset < client->write_len)
	{
		ssize_t bytes_written = write(client_fd, client->write_buffer + client->write_offset, client->write_len - client->write_offset);
		if (bytes_written < 0)
		{
			if (errno == EAGAIN)
			{
				return 1; // no more space in the socket buffer, try again later
			}
			perror("write failed");
			return -1;
		}
		client->write_offset += bytes_written;
	}

	return 0; // All data has been sent
}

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
