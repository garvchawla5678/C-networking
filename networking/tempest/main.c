#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "http.h"
#include "socket.h"
#include "url.h"

#define WTTR_HOST "wttr.is"
#define WTTR_PORT "80"
#define MAX_ENCODED_LEN 1024

static void print_usage(void) {
    fprintf(stderr, "Usage: tempest <city> [--raw]\n");
}

static void print_raw_request(const char *request) {
    if (!request) return;

    int at_line_start = 1;
    for (const char *p = request; *p != '\0'; p++) {
        if (at_line_start) {
            fputs("> ", stdout);
            at_line_start = 0;
        }
        fputc(*p, stdout);
        if (*p == '\n') {
            at_line_start = 1;
        }
    }
}

int main(int argc, char *argv[]) {
    int raw_mode = 0;
    const char *city = NULL;
    if (argc < 2) {
        print_usage();
        return 1;
    }

    if (argc == 2) {
        city = argv[1];
    } else if (argc == 3) {
        city = argv[1];
        if (strcmp(argv[2], "--raw") == 0) raw_mode = 1;
        else {
            fprintf(stderr, "tempest: too many arguements\n");
            return 1;
        }
    } else {
        fprintf(stderr, "tempest: too many arguements\n");
        return 1;
    }

    char encoded_city[MAX_ENCODED_LEN];
    if (url_encode(encoded_city, city, sizeof(encoded_city)) < 0) {
        fprintf(stderr, "tempest: city name too long\n");
        return 1;
    }

    char *request = NULL;
    if (http_build_request(encoded_city, &request) < 0) {
        fprintf(stderr, "tempest: failed to build request\n");
        return 1;
    }

    int sockfd = socket_connect(WTTR_HOST, WTTR_PORT);
    if (sockfd < 0) {
        fprintf(stderr, "tempest: failed to connect to %s\n", WTTR_HOST);
        free(request);
        return 1;
    }

    // Send request 
    if (socket_send_all(sockfd, request, strlen(request)) < 0) {
        fprintf(stderr, "tempest: failed to send request\n");
        socket_close(sockfd);
        free(request);
        return 1;
    }
    if (raw_mode) print_raw_request(request);
    free(request);

    // recieve repsonse
    char *raw_response = NULL;
    size_t raw_len = 0;
    if (socket_recv_all(sockfd, &raw_response, &raw_len) < 0) {
        fprintf(stderr, "tempest: failed to receive response\n");
        socket_close(sockfd);
        return 1;
    }
    socket_close(sockfd);

    if (raw_mode) {
        const char *body_start = strstr(raw_response, "\r\n\r\n");

        if (body_start != NULL) {
            const char *p = raw_response;
            while (p < body_start) {
                fputs("< ", stdout);
                const char *line_end = strstr(p, "\r\n");
                if (line_end == NULL || line_end > body_start) {
                    fwrite(p, 1, (size_t)(body_start - p), stdout);
                    fputc('\n', stdout);
                    break;
                }
                fwrite(p, 1, (size_t)(line_end - p), stdout);
                fputc('\n', stdout);
                p = line_end + 2;
            }

            fputs("< \n", stdout);
            const char *body = body_start + 4;
            fwrite(body, 1, raw_len - (size_t)(body - raw_response), stdout);
        } else {
            fwrite(raw_response, 1, raw_len, stdout);
        }

        free(raw_response);
        return 0;
    }

    http_repsonse response;
    if (http_parse_response(raw_response, raw_len, &response) < 0) {
        fprintf(stderr, "tempest: failed to parse response\n");
        free(raw_response);
        return 1;
    }
    free(raw_response);

    if (response.status_code == 404 || response.status_code >= 400) {
        fprintf(stderr, "tempest: invalid location\n");
        http_response_free(&response);
        return 1;
    }

    if (response.body && response.body_len > 0) {
        fwrite(response.body, 1, response.body_len, stdout);
    }

    http_response_free(&response);
    return 0;
}