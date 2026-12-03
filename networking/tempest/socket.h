#ifndef SOCKET_H
#define SOCKET_H

#include <stddef.h>

int socket_connect(const char *host, const char *port);
int socket_send_all(int sockfd, const char *buf, size_t len);
int socket_recv_all(int sockfd, char **out_buf, size_t *out_len);
void socket_close(int sockfd);

#endif