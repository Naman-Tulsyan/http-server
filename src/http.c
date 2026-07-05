#include "http.h"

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
