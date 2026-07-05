#include "client.h"

void disconnect_client(client_t *client, int epoll_fd)
{
	int client_fd = client->fd;
	printf("Disconnecting client fd %d at memory location %p", client_fd, (void *)client);
	epoll_ctl(epoll_fd, EPOLL_CTL_DEL, client_fd, NULL); // Remove the client fd from epoll
	free(client);
	close(client_fd);
}

void reset_client(client_t *client)
{
	client->read_len = 0;
	client->write_len = 0;
	client->write_offset = 0;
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