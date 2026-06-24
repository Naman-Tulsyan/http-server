#include <stdio.h>
#include <unistd.h>		// -> Linux System Call. eg- read(), write(), close()
#include <sys/socket.h> // -> socket(), bind(), listen(), accept()
#include <netinet/in.h> // -> sockaddr_in, IPv4 address family
#include <arpa/inet.h>	// -> provides definitions for internet operations, like converting IP addresses
#include <string.h>
#include <stdlib.h> // -> for memory allocation, process control, conversions and others
#include <pthread.h> // -> for creating and managing threads

#define PORT 8080
#define BUFFER_SIZE 4096

void *handle_client(void *arg)
{	
	int client_fd = *(int *)arg;
	free(arg); // Free the allocated memory for client_fd

	printf("Handling client in thread %lu\n", (unsigned long)pthread_self());

	char buffer[BUFFER_SIZE] = {0};
	ssize_t bytes_read = read(client_fd, buffer, BUFFER_SIZE - 1); // -1 to leave space for null terminator
	if (bytes_read < 0)
	{
		perror("read failed");
		close(client_fd);
		return NULL;
	}

	printf("Received request:\n%s\n", buffer);

	char method[16] = {0};
	char path[256] = {0};
	if (sscanf(buffer, "%15s %255s", method, path) != 2)
	{
		perror("sscanf failed");
		close(client_fd);
		return NULL;
	}

	printf("Method: %s, Path: %s\n", method, path);

	sleep(15); // Simulate a delay of 15 seconds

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
		close(client_fd);
		return NULL;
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
	}
	else
	{
		fseek(file, 0, SEEK_END);
		long file_size = ftell(file);
		if (file_size < 0)
		{
			perror("ftell failed");
			fclose(file);
			close(client_fd);
			return NULL;
		}
		fseek(file, 0, SEEK_SET);

		char *file_content = malloc(file_size + 1); // +1 for null terminator
		if (file_content == NULL)
		{
			perror("malloc failed");
			fclose(file);
			close(client_fd);
			return NULL;
		}

		long bytes_read = fread(file_content, 1, file_size, file);
		if (bytes_read != file_size)
		{
			perror("fread failed");
			free(file_content);
			fclose(file);
			close(client_fd);
			return NULL;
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
	}

	close(client_fd);
	return NULL;
}

int main()
{
	struct sockaddr_in address; // -> struct sockaddr_in is a structure that contains an internet address. It is used with IPv4 addresses.
	memset(&address, 0, sizeof(address));

	// linux treat everything as file, and assign a file descriptor integer to it.
	int server_fd = socket(AF_INET, SOCK_STREAM, 0);
	if (server_fd < 0)
	{
		perror("socket failed");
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

	if (listen(server_fd, 5) < 0) // this means that server will serve up to 5 clients (5 clients will be queued) and then it will drop other clients
	{
		perror("listen failed");
		exit(EXIT_FAILURE);
	}

	printf("Server is running on http://localhost:%d\n", PORT);

	while (1)
	{
		struct sockaddr_in client_address;
		socklen_t client_address_len = sizeof(client_address);

		int client_fd = accept(server_fd, (struct sockaddr *)&client_address, &client_address_len);
		if (client_fd < 0)
		{
			perror("accept failed");
			continue;
		}

		int *client_fd_ptr = malloc(sizeof(int));
		if(client_fd_ptr == NULL)
		{
			perror("malloc failed");
			close(client_fd);
			continue;
		}
		*client_fd_ptr = client_fd;

		pthread_t thread_id;
		if (pthread_create(&thread_id, NULL, handle_client, client_fd_ptr) != 0)
		{
			perror("pthread_create failed");
			free(client_fd_ptr);
			close(client_fd);
			continue;
		}

		pthread_detach(thread_id); // Detach the thread to allow it to clean up after itself
	}
}
