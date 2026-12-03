#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdint.h>
#include <time.h>

// identifier for program udp packets, a 4 byte magic/identifier, it corresponds to MAST in ASCII
#define PROTOCOL_MAGIC 0x4D415354
#define DISCOVERY_PORT 9999
#define MAX_NAME_LEN 32
#define MAX_PLAYERS 16
#define BROADCAST_INTERVAL 2
#define STALE_TIMEOUT 5

typedef enum {
    MSG_DISCOVERY,
    MSG_CHALLENGE,
    MSG_ACCEPT,
    MSG_REJECT,
    MSG_GUESS,
    MSG_FEEDBACK,
    MSG_GAME_OVER,
    MSG_DISCONNECT,

    MSG_CHUNK,
    MSG_ACK,
    MSG_RUDP_CHALLENGE,
    MSG_RUDP_ACCEPT,
    MSG_RUDP_REJECT,
    MSG_HEARTBEAT
} mssg_type_t;

// here packed is used so that compiler can't add padding between fields, so both the machines recieve this same 38 byte structure
typedef struct __attribute__((packed)) {
    uint32_t magic;            // 4 bytes: Protocol magic number 
    char name[MAX_NAME_LEN];   // 32 bytes: Player name (null-padded)
    uint16_t port;             // 2 bytes: TCP game port
} discovery_packet_t;

typedef struct {
    int id;
    char name[MAX_NAME_LEN];
    char ip_addr[16];
    uint16_t port;
    time_t last_seen;
} player_info;

#endif