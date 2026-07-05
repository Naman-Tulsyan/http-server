#ifndef HTTP_H
#define HTTP_H

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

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

int parse_request_line(const char *line, http_request_t *request);
int parse_header_line(const char *line, http_header_t *header);
int parse_http_request(const char *request_str, http_request_t *request);
const http_header_t *get_header(const http_request_t *request, const char *key);
const char *get_header_value(const http_request_t *request, const char *key);

#endif