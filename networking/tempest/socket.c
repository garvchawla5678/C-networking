#include <errno.h>
#include <netdb.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>
#include "socket.h"

#define TIMEOUT_SEC 10
#define RECV_CHUNK_SIZE 4096

int socket_connect(const char *host, const char *port) {
    struct addrinfo hints;
    struct addrinfo *result, *rp;
    int sockfd = -1;

    memset(&hints, 0 , sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    int err = getaddrinfo(host, port, &hints, &result);
    if (err != 0) return -1;

    for (rp = result; rp != NULL; rp = rp->ai_next) {
        sockfd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (sockfd == -1) continue;

        struct timeval tv;
        tv.tv_sec = TIMEOUT_SEC;
        tv.tv_usec = 0;

        if (setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) < 0) {
            close(sockfd);
            sockfd = -1;
            continue;
        }

        if (setsockopt(sockfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) < 0) {
            close(sockfd);
            sockfd = -1;
            continue;
        }

        if (connect(sockfd, rp->ai_addr, rp->ai_addrlen) == 0) {
            break; // Success
        }

        close(sockfd);
        sockfd = -1;
    }
    freeaddrinfo(result);
    return sockfd;
}

int socket_send_all(int sockfd, const char *buf, size_t len) {
    size_t total_sent = 0;
    while (total_sent < len) {
        ssize_t sent = send(sockfd, buf + total_sent, len - total_sent, 0);
        if (sent < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (sent == 0) return -1;    // connection close unexpectedly
        total_sent += sent; 
    }
    return 0;
}

int socket_recv_all(int sockfd, char **out_buf, size_t *out_len) {
    size_t capacity = RECV_CHUNK_SIZE;
    size_t total_recv = 0;
    char *buf = malloc(capacity);
    if (!buf) return -1;

    while (1) {
        if (total_recv + RECV_CHUNK_SIZE > capacity) {
            capacity *= 2;
            char *new_buf = realloc(buf, capacity);
            if (!new_buf) {
                free(buf);
                return -1;
            }
            buf = new_buf;
        }
        ssize_t n = recv(sockfd, buf + total_recv, RECV_CHUNK_SIZE, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                if (total_recv > 0) break;
            }
            free(buf);
            return -1;
        }
        if (n == 0) break; // connection closed
        total_recv += n;
    }

    char *final_buf = realloc(buf, total_recv + 1);
    if (!final_buf) {
        free(buf);
        return -1;
    }
    final_buf[total_recv] = '\0';

    *out_buf = final_buf;
    *out_len = total_recv;
    return 0;
}

void socket_close(int sockfd) {
    if (sockfd >= 0) {
        close(sockfd);
    }
}