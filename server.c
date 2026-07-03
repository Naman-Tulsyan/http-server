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

#define PORT 8080
#define BUFFER_SIZE 4096
#define MAX_EVENTS 64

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

void handle_client(int client_fd, int epoll_fd)
{
	char buffer[BUFFER_SIZE] = {0};
	ssize_t bytes_read = read(client_fd, buffer, BUFFER_SIZE - 1); // -1 to leave space for null terminator
	if (bytes_read < 0)
	{	
		if(errno == EAGAIN)
		{
			return; // No data available right now, try again later
		}
		perror("read failed");
		epoll_ctl(epoll_fd, EPOLL_CTL_DEL, client_fd, NULL); // Remove the client fd from epoll
		close(client_fd);
		return;
	}

	if(bytes_read == 0) // Client closed the connection
	{
		epoll_ctl(epoll_fd, EPOLL_CTL_DEL, client_fd, NULL); // Remove the client fd from epoll
		close(client_fd);
		return;
	}

	printf("Received request:\n%s\n", buffer);

	char method[16] = {0};
	char path[256] = {0};
	if (sscanf(buffer, "%15s %255s", method, path) != 2)
	{
		perror("sscanf failed");
		epoll_ctl(epoll_fd, EPOLL_CTL_DEL, client_fd, NULL); // Remove the client fd from epoll
		close(client_fd);
		return;
	}

	printf("Method: %s, Path: %s\n", method, path);

	if (strstr(path, "..") != NULL)
	{
		char header[BUFFER_SIZE] = {0};
		int header_len = snprintf(header, sizeof(header),
								  "HTTP/1.1 400 Bad Request\r\n"
								  "Content-Type: text/plain\r\n"
								  "Content-Length: %ld\r\n"
								  "\r\n",
								  strlen("400 Bad Request"));
		write(client_fd, header, header_len);
		write(client_fd, "400 Bad Request", strlen("400 Bad Request"));
		epoll_ctl(epoll_fd, EPOLL_CTL_DEL, client_fd, NULL); // Remove the client fd from epoll
		close(client_fd);
		return;
	}

	char file_path[512] = {0};
	if (strcmp(path, "/") == 0)
	{
		snprintf(file_path, sizeof(file_path), "www/index.html");
	}
	else if (strchr(path, '.') == NULL)
	{
		snprintf(file_path, sizeof(file_path), "www%s.html", path);
	}
	else
	{
		snprintf(file_path, sizeof(file_path), "www%s", path);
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
		char header[BUFFER_SIZE] = {0};
		int header_len = snprintf(header, sizeof(header),
								  "HTTP/1.1 404 Not Found\r\n"
								  "Content-Type: text/plain\r\n"
								  "Content-Length: %ld\r\n"
								  "\r\n",
								  strlen("404 Not Found"));
		write(client_fd, header, header_len);
		write(client_fd, "404 Not Found", strlen("404 Not Found"));
		epoll_ctl(epoll_fd, EPOLL_CTL_DEL, client_fd, NULL); // Remove the client fd from epoll
		close(client_fd);
	}
	else
	{
		fseek(file, 0, SEEK_END);
		long file_size = ftell(file);
		if (file_size < 0)
		{
			perror("ftell failed");
			fclose(file);
			epoll_ctl(epoll_fd, EPOLL_CTL_DEL, client_fd, NULL); // Remove the client fd from epoll
			close(client_fd);
			return;
		}
		fseek(file, 0, SEEK_SET);

		char *file_content = malloc(file_size + 1); // +1 for null terminator
		if (file_content == NULL)
		{
			perror("malloc failed");
			fclose(file);
			epoll_ctl(epoll_fd, EPOLL_CTL_DEL, client_fd, NULL); // Remove the client fd from epoll
			close(client_fd);
			return;
		}

		long bytes_read = fread(file_content, 1, file_size, file);
		if (bytes_read != file_size)
		{
			perror("fread failed");
			free(file_content);
			fclose(file);
			epoll_ctl(epoll_fd, EPOLL_CTL_DEL, client_fd, NULL); // Remove the client fd from epoll
			close(client_fd);
			return;
		}
		file_content[file_size] = '\0'; // Null-terminate the content for safety
		fclose(file);

		char header[BUFFER_SIZE] = {0};
		int header_len = snprintf(header, sizeof(header),
								  "HTTP/1.1 200 OK\r\n"
								  "Content-Type: %s\r\n"
								  "Content-Length: %ld\r\n"
								  "\r\n",
								  content_type, file_size);

		write(client_fd, header, header_len);
		write(client_fd, file_content, file_size);
		free(file_content);
		epoll_ctl(epoll_fd, EPOLL_CTL_DEL, client_fd, NULL); // Remove the client fd from epoll
		close(client_fd);
	}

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
	event.events = EPOLLIN; // we are interested in read events
	event.data.fd = server_fd;
	if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, server_fd, &event) == -1) // add the server socket to the epoll instance
	{
		perror("epoll_ctl failed");
		exit(EXIT_FAILURE);
	}

	while (1)
	{
		struct epoll_event events[MAX_EVENTS];
		int no_events = epoll_wait(epoll_fd, events, MAX_EVENTS, -1); // wait for events and give no of ready file descriptors, -1 means wait indefinitely
		if (no_events == -1)
		{
			perror("epoll_wait failed");
			exit(EXIT_FAILURE);
		}

		for (int i = 0; i < no_events; i++)
		{
			if (events[i].data.fd == server_fd) // if the event is on the server socket, it means a new client is trying to connect
			{
				struct sockaddr_in client_address;
				socklen_t client_address_len = sizeof(client_address);
				int client_fd = accept(server_fd, (struct sockaddr *)&client_address, &client_address_len); // accept the new connection
				if (client_fd == -1)
				{
					perror("accept failed");
					continue;
				}

				if (make_socket_non_blocking(client_fd) == -1) // make the client socket non-blocking
				{
					close(client_fd);
					continue;
				}
				
				event.events = EPOLLIN; // we are interested in read events on the client socket
				event.data.fd = client_fd;
				if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, client_fd, &event) == -1) // add the client socket to the epoll instance
				{
					perror("epoll_ctl failed");
					close(client_fd);
					continue;
				}
			}
			else // if the event is on a client socket, it means there is data to read from the client
			{
				handle_client(events[i].data.fd, epoll_fd); // handle the client request
			}
		}
	}

	return 0;
}
