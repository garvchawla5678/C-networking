#ifndef HTTP_H
#define HTTP_H

#include <stddef.h>

typedef struct{
    int status_code;
    char *headers;
    char *body;
    size_t body_len;
} http_repsonse;

int http_build_request(const char *encoded_city, char **out_request);
int http_parse_response(const char *raw_response, size_t raw_len, http_repsonse *response);
void http_response_free(http_repsonse *response);

#endif