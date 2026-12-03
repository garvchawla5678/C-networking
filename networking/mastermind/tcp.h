#ifndef TCP_H
#define TCP_H

#include <stddef.h>
#include <stdint.h>
#include "protocol.h"

#define MAX_PAYLOAD_LEN 256

int tcp_listen_init(uint16_t port);
int tcp_accept(int listen_fd, char *ip);
int tcp_connect(const char *ip, uint16_t port);
int tcp_send_mssg(int fd, mssg_type_t type, const char *poyload);
int tcp_recv_mssg(int fd, mssg_type_t *type, char *payload, size_t maxLen);
int tcp_set_non_blocking(int fd);
void tcp_close(int fd);

#endif