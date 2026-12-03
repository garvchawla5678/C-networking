#include "discovery.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include "logger.h"

int discovery_init(uint16_t listen) {
    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        perror("socket");
        return -1;
    }

    int broadcast = 1;
    if (setsockopt(sockfd, SOL_SOCKET, SO_BROADCAST, &broadcast, sizeof(broadcast)) < 0) {
        perror("setsockopt SO_BROADCAST");
        close(sockfd);
        return -1;
    }

    /* SO_REUSEADDR is a socket option used to allow a socket to forcibly bind to 
    an IP address and port that is currently tied up in the TCP TIME_WAIT*/
    int reuse = 1;
    if (setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        perror("setsockopt SO_REUSEADDR");
        close(sockfd);
        return -1;
    }
#ifdef SO_REUSEPORT
    if (setsockopt(sockfd, SOL_SOCKET, SO_REUSEPORT, &reuse, sizeof(reuse)) < 0 && errno != ENOPROTOOPT) {
        perror("setsockopt SO_REUSEPORT");
        close(sockfd);
        return -1;
    }
#endif

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(listen),
        .sin_addr.s_addr = INADDR_ANY
    };

    if (bind(sockfd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(sockfd);
        return -1;
    }

    return sockfd;
}

int discovery_broadcast(int sockfd, const char* name, uint16_t port) {
    discovery_packet_t pkt = {0};

    pkt.magic = htonl(PROTOCOL_MAGIC);
    strncpy(pkt.name, name, MAX_NAME_LEN - 1);
    pkt.name[MAX_NAME_LEN - 1] = '\0';
    pkt.port = htons(port);

    struct sockaddr_in dest = {
        .sin_family = AF_INET,
        .sin_port = htons(DISCOVERY_PORT),
        .sin_addr.s_addr = INADDR_BROADCAST
    };

    ssize_t sent = sendto(sockfd, &pkt, sizeof(pkt), 0, (struct sockaddr *)&dest, sizeof(dest));
    if (sent < 0) {
        perror("sendto");
        return -1;
    }

    if ((size_t)sent != sizeof(pkt)) {
        fprintf(stderr, "sendto: incomplete packet sent");
        return -1;
    }
    logger_log_discovery_sent();
    return 0;
}

int discovery_receive(int sockfd, player_info *pp, struct sockaddr_in *addr) {
    discovery_packet_t packet;
    socklen_t addrLen = sizeof(*addr);

    ssize_t received = recvfrom(sockfd, &packet, sizeof(packet), 0, (struct sockaddr *)addr, &addrLen);

    if (received < 0) {
        perror("recvfrom");
        return -1;
    }

    if ((size_t)received != sizeof(packet)) {
        return 0;
    }

    if (ntohl(packet.magic) != PROTOCOL_MAGIC) {
        return 0; 
    }
    memset(pp, 0, sizeof(*pp));
    strncpy(pp->name, packet.name, MAX_NAME_LEN - 1);
    pp->name[MAX_NAME_LEN - 1] = '\0';
    pp->port = ntohs(packet.port);

    inet_ntop(AF_INET, &addr->sin_addr, pp->ip_addr, sizeof(pp->ip_addr));
    logger_log_discovery_recv(pp->name, pp->ip_addr, pp->port);
    return 1;
}

void discovery_close(int sockfd) {
    if (sockfd >= 0) close(sockfd);
    return;
}