#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <poll.h>
#include <time.h>
#include "reliable_udp.h"
#include "logger.h"

int64_t rudp_get_time_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

int rudp_init(uint16_t port) {
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        perror("rudp_init: socket");
        return -1;
    }

    int reuse = 1;
    if (setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        perror("rudp_init: setsockopt SO_REUSEADDR");
        close(sock);
        return -1;
    }

    if (port > 0) {
        struct sockaddr_in addr = {
            .sin_family = AF_INET,
            .sin_port = htons(port),
            .sin_addr.s_addr = INADDR_ANY
        };
        if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
            perror("rudp_init: bind");
            close(sock);
            return -1;
        }
    }
    return sock;
}

static int send_chunk(int sock, const struct sockaddr_in *dest, uint32_t seq_num, uint32_t total_chunks, mssg_type_t type, const char *data, uint16_t data_len) {
    char buf[CHUNK_PACKET_SIZE];
    memset(buf, 0, sizeof(buf));

    uint32_t net = htonl(PROTOCOL_MAGIC);
    memcpy(buf + CHUNK_OFF_MAGIC, &net, 4);
    buf[CHUNK_OFF_MSG_TYPE] = (char)MSG_CHUNK;

    net = htonl(seq_num);
    memcpy(buf + CHUNK_OFF_SEQ_NUM, &net, 4);
    net = htonl(total_chunks);
    memcpy(buf + CHUNK_OFF_TOTAL_CHUNKS, &net, 4);
    buf[CHUNK_OFF_PAYLOAD_TYPE] = (char)type;
    uint16_t t = htons(data_len);
    memcpy(buf + CHUNK_OFF_DATA_LEN, &t, 2);

    if (data != NULL && data_len > 0) {
        memcpy(buf + CHUNK_OFF_DATA, data, data_len);
    }

    ssize_t sent = sendto(sock, buf, sizeof(buf), 0, (struct sockaddr *)dest, sizeof(*dest));
    if (sent < 0) {
        perror("send_chunk: sendto");
        return -1;
    }
    logger_log_chunk_sent(seq_num, total_chunks);
    return 0;
}

static int send_ack(int sock, const struct sockaddr_in *dest, uint32_t seq_num) {
    char buf[ACK_PACKET_SIZE];
    memset(buf, 0, sizeof(buf));

    uint32_t net = htonl(PROTOCOL_MAGIC);
    memcpy(buf + ACK_OFF_MAGIC, &net, 4);
    buf[ACK_OFF_MSG_TYPE] = MSG_ACK;
    net = htonl(seq_num);
    memcpy(buf + ACK_OFF_SEQ_NUM, &net, 4);

    ssize_t sent = sendto(sock, buf, sizeof(buf), 0, (struct sockaddr *)dest, sizeof(*dest));
    if (sent < 0) {
        perror("send_ack: sendto");
        return -1;
    }
    logger_log_ack_sent(seq_num);
    return 0;
}

int rudp_send(int sock, const struct sockaddr_in *dest, mssg_type_t type, const char *data, size_t len) {
    int total_chunks = (len == 0) ? 1 : (int)((len + DATA_CHUNK_SIZE - 1) / DATA_CHUNK_SIZE);

    if (total_chunks > MAX_CHUNKS) {
        fprintf(stderr, "rudp_send: message too large (%zu bytes)\n", len);
        return -1;
    }

    rdp_send_state_t state = {0};
    state.total_chunks = total_chunks;
    state.acked_counts  = 0;
    int retries[MAX_CHUNKS] = {0};
    while (state.acked_counts < total_chunks) {
        uint64_t now = rudp_get_time_ms();
        for (int i = 0; i < total_chunks; i++) {
            if (state.acked[i]) continue;

            if (state.send_time[i] == 0 || (now - state.send_time[i]) >= ACK_TIMEOUT_MS) {
                size_t offset = (size_t)i * DATA_CHUNK_SIZE;
                size_t chunk_len = 0;
                if (len > 0) {
                    chunk_len = (offset + DATA_CHUNK_SIZE > len) ? (len - offset) : DATA_CHUNK_SIZE;
                }
                const char *chunk_data = (data != NULL && chunk_len > 0) ? data + offset : NULL;
                if (send_chunk(sock, dest, (uint32_t)i, (uint32_t)total_chunks, type, chunk_data, (uint16_t)chunk_len) < 0) {
                    return -1;
                }
                if (state.send_time[i] != 0) {
                    retries[i]++;
                    if (retries[i] > MAX_RETRIES) {
                        fprintf(stderr, "rudp_send: chunk %d failed after %d retries\n", i, MAX_RETRIES);
                        return -1;
                    }
                }
                state.send_time[i] = now;
            }
        }
        struct pollfd pfd = {.fd = sock, .events = POLLIN};
        int poll_result = poll(&pfd, 1, ACK_TIMEOUT_MS);
        if (poll_result < 0) {
            if (errno == EINTR) continue;  
            perror("rudp_send: poll");
            return -1;
        }

        while (poll_result > 0 && (pfd.revents & POLLIN)) {
            char recv_buf[CHUNK_PACKET_SIZE];
            struct sockaddr_in src;
            socklen_t src_len = sizeof(src);
            ssize_t received = recvfrom(sock, recv_buf, sizeof(recv_buf), 0, (struct sockaddr *)&src, &src_len);

            if (received >= (ssize_t)ACK_PACKET_SIZE) {
                uint32_t magic;
                memcpy(&magic, recv_buf + ACK_OFF_MAGIC, 4);
                magic = ntohl(magic);
                uint8_t msg_type = recv_buf[ACK_OFF_MSG_TYPE];

                if (magic == PROTOCOL_MAGIC && msg_type == MSG_ACK) {
                    uint32_t seq;
                    memcpy(&seq, recv_buf + ACK_OFF_SEQ_NUM, 4);
                    seq = ntohl(seq);

                    if (seq < (uint32_t)total_chunks && !state.acked[seq]) {
                        state.acked[seq] = true;
                        state.acked_counts++;
                        logger_log_ack_recv(seq);
                    }
                }
            }

            // peek for more pending ACKs without blocking
            pfd.revents = 0;
            poll_result = poll(&pfd, 1, 0);
            if (poll_result < 0) {
                if (errno == EINTR) break;
                perror("rudp_send: poll");
                return -1;
            }
        }
    }

    return 0;
}

static rdp_recv_state_t recv_st = {0};

void rudp_reset_recv_state(void) {
    memset(&recv_st, 0, sizeof(recv_st));
}

int rudp_recv(int sock, struct sockaddr_in *src, mssg_type_t *type, char *data, size_t max_len) {
    if (recv_st.total_chunks > 0 && recv_st.recv_counts == recv_st.total_chunks) {
        goto assemble;
    }

    while (1) {
        struct pollfd pfd = {.fd = sock, .events = POLLIN};
        int poll_result = poll(&pfd, 1, ACK_TIMEOUT_MS);
        
        if (poll_result < 0) {
            if (errno == EINTR) continue;
            perror("rudp_recv: poll");
            return -1;
        }
        if (poll_result == 0) {
            *type = 0;
            return 0;
        }

        char buf[CHUNK_PACKET_SIZE];
        socklen_t src_len = sizeof(*src);
        
        ssize_t received = recvfrom(sock, buf, sizeof(buf), 0, (struct sockaddr *)src, &src_len);
        if (received < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            perror("rudp_recv: recvfrom");
            return -1;
        }

        if (received < 5) continue;

        uint32_t magic;
        memcpy(&magic, buf + 0, 4);
        magic = ntohl(magic);

        uint8_t mssg_type = (uint8_t)buf[4];
        if (magic != PROTOCOL_MAGIC) continue;

        if (mssg_type == MSG_CHUNK && received >= (ssize_t)CHUNK_PACKET_SIZE) {
            uint32_t seq_num;
            memcpy(&seq_num, buf + CHUNK_OFF_SEQ_NUM, 4);
            seq_num = ntohl(seq_num);
            uint32_t total_chunks;
            memcpy(&total_chunks, buf + CHUNK_OFF_TOTAL_CHUNKS, 4);
            total_chunks = ntohl(total_chunks);
            uint16_t data_len;
            memcpy(&data_len, buf + CHUNK_OFF_DATA_LEN, 2);
            data_len = ntohs(data_len);
            uint8_t payload_type = (uint8_t)buf[CHUNK_OFF_PAYLOAD_TYPE];

            if (seq_num >= MAX_CHUNKS || total_chunks > MAX_CHUNKS || data_len > DATA_CHUNK_SIZE) continue;

            send_ack(sock, src, seq_num);
            if (!recv_st.received[seq_num]) {
                recv_st.received[seq_num] = true;
                recv_st.chunk_lens[seq_num] = data_len;

                if (data_len > 0) {
                    memcpy(recv_st.data + (seq_num * DATA_CHUNK_SIZE), buf + CHUNK_OFF_DATA, data_len);
                }

                recv_st.recv_counts++;
                recv_st.total_chunks = (int)total_chunks;
                recv_st.payload_type = (mssg_type_t)payload_type;

                logger_log_chunk_recv(seq_num, total_chunks);
            }

            if (recv_st.total_chunks > 0 && recv_st.recv_counts == recv_st.total_chunks) {
                goto assemble;
            }
        } else if (mssg_type == MSG_RUDP_CHALLENGE) {
            *type = MSG_RUDP_CHALLENGE;
            if (received > 5) {
                size_t payload_len = (size_t)(received - 5);
                if (payload_len > max_len - 1) {
                    payload_len = max_len - 1;
                }
                memcpy(data, buf + 5, payload_len);
                data[payload_len] = '\0';
                return (int)payload_len;
            }
            data[0] = '\0';
            return 0;
        } else if (mssg_type == MSG_RUDP_ACCEPT) {
            *type = MSG_RUDP_ACCEPT;
            data[0] = '\0';
            return 1;  
        } else if (mssg_type == MSG_RUDP_REJECT) {
            *type = MSG_RUDP_REJECT;
            data[0] = '\0';
            return 1;  
        } else if (mssg_type == MSG_HEARTBEAT) {
            *type = MSG_HEARTBEAT;
            data[0] = '\0';
            return 1;  
        } else if (mssg_type == MSG_ACK) {
            continue;
        } else {
            continue;
        }
    }

assemble: 
    {
        size_t total_len = 0;
        for (int i = 0; i < recv_st.total_chunks; i++) {
            size_t chunk_len = recv_st.chunk_lens[i];
            if (total_len + chunk_len > max_len) {
                chunk_len = max_len - total_len;
            }
            if (chunk_len > 0) {
                memcpy(data + total_len, recv_st.data + (i * DATA_CHUNK_SIZE), chunk_len);
                total_len += chunk_len;
            }
        }
            
        *type = recv_st.payload_type;
        memset(&recv_st, 0, sizeof(recv_st));
        if (total_len < max_len) {
            data[total_len] = '\0';
        }
            
        return (int)total_len;
    }
}

int rudp_poll(int sock, int timeout_ms) {
    struct pollfd pfd = {.fd = sock, .events = POLLIN};
    int result = poll(&pfd, 1, timeout_ms);

    if (result < 0) {
        if (errno == EINTR) return 0; 
        perror("rudp_poll: poll");
        return -1;
    }

    return (result > 0 && (pfd.revents & POLLIN)) ? 1 : 0;
}

void rudp_close(int sock) {
    if (sock >= 0) {
        close(sock);
    }
}

int rudp_send_challenge(int sock, const struct sockaddr_in *dest, const char *name) {
    char buf[5 + MAX_NAME_LEN];
    memset(buf, 0, sizeof(buf));

    uint32_t m = htonl(PROTOCOL_MAGIC);
    memcpy(buf, &m, 4);
    buf[4] = (char)MSG_RUDP_CHALLENGE;

    size_t name_len = strlen(name);
    if (name_len > MAX_NAME_LEN - 1) {
        name_len = MAX_NAME_LEN - 1;
    }
    memcpy(buf + 5, name, name_len);
    buf[5 + name_len] = '\0';
    ssize_t sent = sendto(sock, buf, 5 + name_len + 1, 0, (struct sockaddr *)dest, sizeof(*dest));
    if (sent < 0) {
        perror("rudp_send_challenge: sendto");
        return -1;
    }
    return 0;
}

int rudp_send_challenge_response(int sock, const struct sockaddr_in *dest, bool accept) {
    char buf[5];
    memset(buf, 0, sizeof(buf));

    uint32_t m = htonl(PROTOCOL_MAGIC);
    memcpy(buf, &m, 4);
    buf[4] = accept ? MSG_RUDP_ACCEPT : MSG_RUDP_REJECT;

    ssize_t sent = sendto(sock, buf, sizeof(buf), 0, (struct sockaddr *)dest, sizeof(*dest));
    if (sent < 0) {
        perror("rudp_send_challenge_response: sendto");
        return -1;
    }

    return 0;
}

int rudp_send_heartbeat(int sock, const struct sockaddr_in *dest) {
    char buf[5];
    memset(buf, 0, sizeof(buf));

    uint32_t m = htonl(PROTOCOL_MAGIC);
    memcpy(buf, &m, 4);
    buf[4] = MSG_HEARTBEAT;

    ssize_t sent = sendto(sock, buf, sizeof(buf), 0, (struct sockaddr *)dest, sizeof(*dest));
    if (sent < 0) {
        perror("rudp_send_heartbeat: sendto");
        return -1;
    }

    return 0;
}