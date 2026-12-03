#ifndef DISCOVERY_H
#define DISCOVERY_H

#include <stdint.h>
#include <netinet/in.h>
#include "protocol.h"

int discovery_init(uint16_t listen);
int discovery_broadcast(int sockfd, const char* name, uint16_t port);
int discovery_receive(int sockfd, player_info *pp, struct sockaddr_in *addr);
void discovery_close(int sockfd);

#endif