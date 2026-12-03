#include "logger.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

static FILE *log_file = NULL;

static bool logging_enabled = false;

static void get_timestamp(char *buffer, size_t size) {
    struct timeval tv;
    time_t curtime;
    
    gettimeofday(&tv, NULL);
    curtime = tv.tv_sec;
    
    char time_buffer[30];
    strftime(time_buffer, sizeof(time_buffer), "%Y-%m-%d %H:%M:%S", localtime(&curtime));
    snprintf(buffer, size, "%s.%06ld", time_buffer, tv.tv_usec);
}

static void write_log(const char *format, ...) {
    if (!logging_enabled || log_file == NULL) {
        return;
    }
    
    char timestamp[64];
    get_timestamp(timestamp, sizeof(timestamp));
    
    fprintf(log_file, "[%s] [LOG] ", timestamp);
    
    va_list args;
    va_start(args, format);
    vfprintf(log_file, format, args);
    va_end(args);
    
    fprintf(log_file, "\n");
    fflush(log_file);
}

int logger_init(void) {
    if (log_file != NULL) {
        return 0;
    }
    
    log_file = fopen("log.txt", "a");
    if (log_file == NULL) {
        perror("logger_init: fopen");
        return -1;
    }
    
    return 0;
}

void logger_close(void) {
    if (log_file != NULL) {
        fclose(log_file);
        log_file = NULL;
    }
}

void logger_set_enabled(bool enabled) {
    logging_enabled = enabled;
}

bool logger_is_enabled(void) {
    return logging_enabled;
}

const char *msg_type_to_string(mssg_type_t type) {
    switch (type) {
        case MSG_DISCOVERY:      return "DISCOVERY";
        case MSG_CHALLENGE:      return "CHALLENGE";
        case MSG_ACCEPT:         return "ACCEPT";
        case MSG_REJECT:         return "REJECT";
        case MSG_GUESS:          return "GUESS";
        case MSG_FEEDBACK:       return "FEEDBACK";
        case MSG_GAME_OVER:      return "GAME_OVER";
        case MSG_DISCONNECT:     return "DISCONNECT";
        case MSG_CHUNK:          return "CHUNK";
        case MSG_ACK:            return "ACK";
        case MSG_RUDP_CHALLENGE: return "RUDP_CHALLENGE";
        case MSG_RUDP_ACCEPT:    return "RUDP_ACCEPT";
        case MSG_RUDP_REJECT:    return "RUDP_REJECT";
        default:                 return "UNKNOWN";
    }
}

void logger_log_send(const char *dest_ip, uint16_t dest_port, mssg_type_t type, const char *payload) {
    if (payload != NULL && strlen(payload) > 0) {
        write_log("SEND MSG_%s to %s:%u payload=\"%s\"", msg_type_to_string(type), dest_ip, dest_port, payload);
    } else {
        write_log("SEND MSG_%s to %s:%u", msg_type_to_string(type), dest_ip, dest_port);
    }
}

void logger_log_recv(const char *src_ip, uint16_t src_port, mssg_type_t type, const char *payload) {
    if (payload != NULL && strlen(payload) > 0) {
        write_log("RECV MSG_%s from %s:%u payload=\"%s\"", msg_type_to_string(type), src_ip, src_port, payload);
    } else {
        write_log("RECV MSG_%s from %s:%u", msg_type_to_string(type), src_ip, src_port);
    }
}

void logger_log_discovery_sent(void) {
    write_log("DISCOVERY SENT broadcast");
}

void logger_log_discovery_recv(const char *name, const char *ip, uint16_t port) {
    write_log("DISCOVERY RECV name=%s ip=%s port=%u", name, ip, port);
}

void logger_log_connect(const char *ip, uint16_t port) {
    write_log("TCP CONNECT to %s:%u", ip, port);
}

void logger_log_accept(const char *ip, uint16_t port) {
    write_log("TCP ACCEPT from %s:%u", ip, port);
}

void logger_log_disconnect(const char *name) {
    write_log("DISCONNECT %s", name);
}

void logger_log_game_start(bool is_mastermind, const char *opponent) {
    write_log("GAME START as %s vs %s", is_mastermind ? "mastermind" : "codebreaker", opponent);
}

void logger_log_game_end(bool won, const char *master_sequence) {
    write_log("GAME END won=%s master=%s", won ? "true" : "false", master_sequence);
}

void logger_log_chunk_sent(uint32_t seq_num, uint32_t total) {
    write_log("RUDP CHUNK SENT seq=%u total=%u", seq_num, total);
}

void logger_log_chunk_recv(uint32_t seq_num, uint32_t total) {
    write_log("RUDP CHUNK RECV seq=%u total=%u", seq_num, total);
}

void logger_log_ack_sent(uint32_t seq_num) {
    write_log("RUDP ACK SENT seq=%u", seq_num);
}

void logger_log_ack_recv(uint32_t seq_num) {
    write_log("RUDP ACK RECV seq=%u", seq_num);
}

void logger_log_retransmit(uint32_t seq_num) {
    write_log("RUDP RETRANSMIT seq=%u", seq_num);
}

void logger_log(const char *format, ...) {
    if (!logging_enabled || log_file == NULL) {
        return;
    }
    
    char timestamp[64];
    get_timestamp(timestamp, sizeof(timestamp));
    
    fprintf(log_file, "[%s] [LOG] ", timestamp);
    
    va_list args;
    va_start(args, format);
    vfprintf(log_file, format, args);
    va_end(args);
    
    fprintf(log_file, "\n");
    fflush(log_file);
}
