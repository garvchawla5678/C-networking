#include "http.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOST "wttr.is"
#define USER_AGENT "curl/8.0 (tempest/1.0)"

int http_build_request(const char *encoded_city, char **out_request) {
    if (!encoded_city) return -1;

    /* Build request:
     * GET /<encoded_city>?0T HTTP/1.1\r\n
     * Host: wttr.in\r\n
     * User-Agent: tempest/1.0\r\n
     * Connection: close\r\n
     * \r\n
     */

     const char *fmt = 
        "GET /%s?0T HTTP/1.1\r\n"
        "Host: %s\r\n"
        "User-Agent: %s\r\n"
        "Connection: close\r\n"
        "\r\n";
    int len = snprintf(NULL, 0, fmt, encoded_city, HOST, USER_AGENT); // it excludes the '\0' terminator
    if (len < 0) return -1;

    char *request = malloc(len + 1);
    if (!request) return -1;

    snprintf(request, len + 1, fmt, encoded_city, HOST, USER_AGENT);
    *out_request = request;
    return 0;
}

static const char *find_body_start(const char *response, size_t len) {
    const char *sep = "\r\n\r\n";
    size_t sep_len = 4;
    if (len < sep_len) return NULL;

    for (size_t i = 0; i <= len - sep_len; i++) {
        if (memcmp(response + i, sep, sep_len) == 0) return response + i + sep_len;
    }
    return NULL;
}

static int parse_status_code(const char *repsonse) {
    const char *p = repsonse;
    while (*p && *p != ' ') p++;
    if (*p != ' ') return -1;
    p++;

    int code = 0;
    while (*p && isdigit((unsigned char) *p)) {
        code = code * 10 + (*p - '0');
        p++;
    }

    return (code >= 100 && code < 600) ? code : -1;
}

static int is_chunked(const char *headers, size_t headers_len) {
    const char *p = headers;
    const char *end = headers + headers_len;

    while (p < end) {
        const char *line = p;
        while (line < end && *line != '\r' && *line != '\n') line++;
        size_t line_len = line - p;
        if (line_len > 18) {   // "Transfer-Encoding:" is 18 chars
            char lower[20];
            for (int i = 0; i < 18 && p + i < end; i++) {
                lower[i] = tolower((unsigned char) p[i]);
            }
            lower[18] = '\0';

            if (strncmp(lower, "transfer-encoding", 18) == 0) {
                const char *val = p + 18;
                while (val < line && (*val == ' ' || *val == '\t')) val++;

                size_t val_len = line - val;
                for (size_t i = 0; i + 7 <= val_len; i++) {
                    char chunk_lower[8];
                    for (int j = 0; j < 7; j++) {
                        chunk_lower[j] = tolower((unsigned char) val[i + j]); 
                    }
                    chunk_lower[7] = '\0';
                    if (strcmp(chunk_lower, "chunked") == 0) return 1;
                }
            }
        }
        p = line;
        while (p < end && (*p == '\r' || *p == '\n')) p++;
    }
    return 0;
}

static char *decode_chunked(const char *body, size_t body_len, size_t *out_len) {
    size_t capacity = body_len;
    char *decoded = malloc(capacity + 1);
    if (!decoded) return NULL;

    size_t decoded_len = 0;
    const char *p = body;
    const char *end = body + body_len;
    while (p < end) {
        size_t chunk_size = 0;
        while (p < end && *p != '\r' && *p != '\n') {
            char c = *p;
            if (c >= '0' && c <= '9') {
                chunk_size = chunk_size * 16 + (c - '0');
            } else if (c >= 'a' && c <= 'f') {
                chunk_size = chunk_size * 16 + (c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                chunk_size = chunk_size * 16 + (c - 'A' + 10);
            } else if (c == ';') {
                /* Chunk extension - skip to end of line */
                while (p < end && *p != '\r' && *p != '\n') p++;
                break;
            } else {
                break;
            }
            p++;
        }

        if (p < end && *p == '\r') p++;
        if (p < end && *p == '\n') p++;

        if (chunk_size == 0) break;

        if (p + chunk_size > end) chunk_size = end - p;   // truncating
        if (decoded_len + chunk_size > capacity) {
            capacity = decoded_len + chunk_size + 1;
            char *new_dec = realloc(decoded, capacity + 1);
            if (!new_dec) {
                free(decoded);
                return NULL;
            }
            decoded = new_dec;
        }
        memcpy(decoded + decoded_len, p, chunk_size);
        decoded_len += chunk_size;
        p += chunk_size;

        if (p < end && *p == '\r') p++;
        if (p < end && *p == '\n') p++;
    }
    decoded[decoded_len] = '\0';
    *out_len = decoded_len;
    return decoded;
}

int http_parse_response(const char *raw_response, size_t raw_len, http_repsonse *response) {
    if (!raw_response || !response) return -1;
    memset(response, 0, sizeof(*response));

    response->status_code = parse_status_code(raw_response);
    if (response->status_code < 0) return -1;

    const char *body_start = find_body_start(raw_response, raw_len);
    if (!body_start) return -1;

    size_t headers_len = body_start - raw_response - 4;
    size_t body_len = raw_len - (body_start - raw_response);
    response->headers = malloc(headers_len + 1);
    if (!response->headers) {
        return -1;
    }
    memcpy(response->headers, raw_response, headers_len);
    response->headers[headers_len] = '\0';

    if (is_chunked(raw_response, headers_len)) {
        response->body = decode_chunked(body_start, body_len, &response->body_len);
        if (!response->body) {
            free(response->headers);
            response->headers = NULL;
            return -1;
        }
    } else {
        response->body = malloc(body_len + 1);
        if (!response->body) {
            free(response->headers);
            response->headers = NULL;
            return -1;
        }
        memcpy(response->body, body_start, body_len);
        response->body[body_len] = '\0';
        response->body_len = body_len;
    }
    return 0;
}

void http_response_free(http_repsonse *response) {
    if (response) {
        free(response->headers);
        free(response->body);
        response->headers = NULL;
        response->body = NULL;
    }
}