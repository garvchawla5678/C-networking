#ifndef LOGGER_H
#define LOGGER_H

#include <stdbool.h>
#include <stdint.h>
#include "protocol.h"

int logger_init(void);
void logger_close(void);
void logger_set_enabled(bool enabled);
bool logger_is_enabled(void);

void logger_log_send(const char *dest_ip, uint16_t dest_port, mssg_type_t type, const char *payload);
void logger_log_recv(const char *src_ip, uint16_t src_port, mssg_type_t type, const char *payload);

void logger_log_discovery_sent(void);
void logger_log_discovery_recv(const char *name, const char *ip, uint16_t port);

void logger_log_connect(const char *ip, uint16_t port);
void logger_log_accept(const char *ip, uint16_t port);
void logger_log_disconnect(const char *name);

void logger_log_game_start(bool is_mastermind, const char *opponent);
void logger_log_game_end(bool won, const char *master_sequence);

void logger_log_chunk_sent(uint32_t seq_num, uint32_t total);
void logger_log_chunk_recv(uint32_t seq_num, uint32_t total);
void logger_log_ack_sent(uint32_t seq_num);
void logger_log_ack_recv(uint32_t seq_num);
void logger_log_retransmit(uint32_t seq_num);

void logger_log(const char *format, ...);

const char *msg_type_to_string(mssg_type_t type);

#endif 
