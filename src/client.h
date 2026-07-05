#ifndef CLIENT_H
#define CLIENT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <stdatomic.h>
#include <sys/epoll.h>
#include <stdio.h>
#include <errno.h>

#include "http.h"

#define BUFFER_SIZE 4096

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

void disconnect_client(client_t *client, int epoll_fd);
void reset_client(client_t *client);
int handle_read_client(client_t *client);
int build_response(client_t *client, const http_request_t *request);
int handle_write_client(client_t *client);

#endif