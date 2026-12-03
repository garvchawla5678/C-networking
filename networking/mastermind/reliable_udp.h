#ifndef RELIABLE_UDP_H
#define RELIABLE_UDP_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <netinet/in.h>
#include "protocol.h"

#define DATA_CHUNK_SIZE 64
#define ACK_TIMEOUT_MS 100
#define MAX_RETRIES 5
#define MAX_CHUNKS 256
#define RUDP_DISCONNECT_MS 30000
#define RUDP_HEARTBEAT_INTERVAL_MS 5000

/*
Size  Field
4     magic
1     msg_type       
4     seq_num        
4     total_chunks    
1     payload_type   
2     data_len       
64    data
*/
#define CHUNK_PACKET_SIZE (4 + 1 + 4 + 4 + 1 + 2 + DATA_CHUNK_SIZE)
/*
Size  Field
4     magic
1     msg_type       
4     seq_num        
*/
#define ACK_PACKET_SIZE   (4 + 1 + 4)            

#define CHUNK_OFF_MAGIC        0   
#define CHUNK_OFF_MSG_TYPE     4   
#define CHUNK_OFF_SEQ_NUM      5   
#define CHUNK_OFF_TOTAL_CHUNKS 9   
#define CHUNK_OFF_PAYLOAD_TYPE 13     
#define CHUNK_OFF_DATA_LEN     14    
#define CHUNK_OFF_DATA         16  

#define ACK_OFF_MAGIC      0   
#define ACK_OFF_MSG_TYPE   4    
#define ACK_OFF_SEQ_NUM    5   

typedef struct {
    bool acked[MAX_CHUNKS];
    uint64_t send_time[MAX_CHUNKS];
    int total_chunks;
    int acked_counts;
} rdp_send_state_t;

typedef struct {
    bool received[MAX_CHUNKS];
    char data[MAX_CHUNKS * DATA_CHUNK_SIZE];
    uint16_t chunk_lens[MAX_CHUNKS];
    int total_chunks;
    int recv_counts;
    mssg_type_t payload_type;
} rdp_recv_state_t;

int rudp_init(uint16_t port);
int rudp_send(int sock, const struct sockaddr_in *dest, mssg_type_t type, const char *data, size_t len);
int rudp_recv(int sock, struct sockaddr_in *src, mssg_type_t *type, char *data, size_t max_len);
int rudp_poll(int sock, int timeout_ms);
void rudp_close(int sock);
int rudp_send_challenge(int sock, const struct sockaddr_in *dest, const char *name);
int rudp_send_challenge_response(int sock, const struct sockaddr_in *dest, bool accept);
int64_t rudp_get_time_ms(void);
int rudp_send_heartbeat(int sock, const struct sockaddr_in *dest);
void rudp_reset_recv_state(void);

#endif