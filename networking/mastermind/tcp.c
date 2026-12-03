#include "tcp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "logger.h"

static char g_peer_ip[16] = "";
static uint16_t g_peer_port = 0;

int tcp_listen_init(uint16_t port) {
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        perror("tcp_listen_init: socket");
        return -1;
    }

    int opt = 1;
    if (setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("tcp_listen_init: setsockopt SO_RESUSEADDR");
        close(sock);
        return -1;
    }

    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);

    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("tcp_listen_init: bind");
        close(sock);
        return -1;
    }

    if (listen(sock, 5) < 0) {          // here 5 represents hwo many non yet accepted requests can be in queue
        perror("tcp_listen_init: listen");
        close(sock);
        return -1;
    }

    return sock;
}

int tcp_accept(int listen_fd, char *ip) {
    struct sockaddr_in addr;
    socklen_t addr_len = sizeof(addr);
    int conn_fd = accept(listen_fd, (struct sockaddr *)&addr, &addr_len);
    if (conn_fd < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
            perror("tcp_accept: accept");
        }
        return -1;
    }

    if (ip != NULL) {
        inet_ntop(AF_INET, &addr.sin_addr, ip, 16);
    }

     if (ip != NULL) {
        strncpy(g_peer_ip, ip, sizeof(g_peer_ip) - 1);
        g_peer_ip[sizeof(g_peer_ip) - 1] = '\0';
    }
    g_peer_port = ntohs(addr.sin_port);
    logger_log_accept(g_peer_ip, g_peer_port);

    return conn_fd;
}

int tcp_connect(const char *ip, uint16_t port) {
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        perror("tcp_connect: socket");
        return -1;
    }
    
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    
    if (inet_pton(AF_INET, ip, &addr.sin_addr) <= 0) {
        perror("tcp_connect: inet_pton");
        close(sock);
        return -1;
    }
    
    if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("tcp_connect: connect");
        close(sock);
        return -1;
    }

    strncpy(g_peer_ip, ip, sizeof(g_peer_ip) - 1);
    g_peer_ip[sizeof(g_peer_ip) - 1] = '\0';
    g_peer_port = port;
    logger_log_connect(ip, port);

    return sock;
}

static ssize_t send_all(int fd, const void *payload, size_t len) {
    size_t sent = 0;
    char *ptr = (char *)payload;
    while (sent < len) {
        ssize_t t = send(fd, ptr + sent, len - sent, 0);
        if (t <= 0) {
            if (t == 0) {
                return 0;       
            }
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
            return -1;
        }
        sent += t;

    }
    return (ssize_t)sent;
}

int tcp_send_mssg(int fd, mssg_type_t type, const char *payload) {
    uint8_t headers[3];
    uint16_t payload_len = 0;

    if (payload != NULL) {
        payload_len = strlen(payload);
        if (payload_len > MAX_PAYLOAD_LEN) {
            payload_len = MAX_PAYLOAD_LEN;
        }
    }

    headers[0] = (uint8_t)type;
    headers[1] = (payload_len >> 8);
    headers[2] = payload_len & 0xFF;

    ssize_t sent = send_all(fd, headers, 3);
    if (sent != 3) {
        perror("tcp_send_message: send header");
        return -1;
    }

    if (payload_len > 0) {
        sent = send_all(fd, payload, payload_len);
        if (sent != payload_len) {
            perror("tcp_send_message: send payload");
            return -1;
        }
    }
    logger_log_send(g_peer_ip, g_peer_port, type, payload);
    return 0;
}

static ssize_t recv_all(int fd, void *buf, size_t n) {
    size_t total = 0;
    char *ptr = (char *)buf;
    while (total < n) {
        ssize_t received = recv(fd, ptr + total, n - total, 0);
        if (received <= 0) {
            if (received == 0) {
                return 0;        // connection closed
            }
            if (errno == EINTR || errno == EWOULDBLOCK) continue;
            return -1;
        }
        total += received;
    }
    return (ssize_t)total;
}

int tcp_recv_mssg(int fd, mssg_type_t *type, char *payload, size_t max_len) {
    uint8_t headers[3];

    ssize_t received = recv_all(fd, headers, 3);
    if (received <= 0) return (int)received;

    *type = (mssg_type_t)headers[0];   
    uint16_t payload_len = ((uint16_t)headers[1] << 8) | headers[2];
    if (payload_len > MAX_PAYLOAD_LEN) return -1;

    if (payload_len > 0) {
        size_t to_read = (payload_len < max_len - 1) ? payload_len : max_len - 1;
        int received = recv_all(fd, payload, to_read);
        if (received <= 0) return (int)received;
        payload[to_read] = '\0';

        if (payload_len > to_read) {
            char discard[256];
            size_t remaining = payload_len - to_read;
            while (remaining > 0) {
                size_t chunk = (remaining < sizeof(discard) ? remaining : sizeof(discard));
                recv_all(fd, discard, chunk);
                remaining -= chunk;
            }
        }
    } else {
        payload[0] = '\0';
    }

    logger_log_recv(g_peer_ip, g_peer_port, *type, payload);
    return (int)payload_len;
}

// it is done bcz accept is blocking func and we will call this fun inside poll, so poll doesn't wait undefinitely we have set this as non-blocking
int tcp_set_non_blocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) {
        perror("tcp_set_nonblocking: fcntl F_GETFL");
        return -1;
    }
    
    if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        perror("tcp_set_nonblocking: fcntl F_SETFL");
        return -1;
    }
    return 0;
}

void tcp_close(int fd) {
    if (fd >= 0) close(fd);
}