#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>
#include <ctype.h>
#include <signal.h>
#include <time.h>
#include <poll.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <errno.h>
#include "protocol.h"
#include "discovery.h"
#include "player_list.h"
#include "tcp.h"
#include "game.h"
#include "reliable_udp.h"
#include "logger.h"

static time_t last_stale_check = 0;

static bool flag_cost_cutting = false;
static bool flag_log = false;

static char game_status[160];
static bool waiting_for_feedback = false;

static char my_name[MAX_NAME_LEN];
static uint16_t my_port = 10000;
static volatile bool running = true;
static int tcp_listen_sock = -1;

static int game_udp_sock = -1;

// game state
static int game_sock = -1;
static game_state_t state;
static bool in_game = false;
static bool using_udp = false;
static char opp_name[MAX_NAME_LEN];
static struct sockaddr_in udp_peer_addr;
static int64_t last_recv_time = 0;

static void signal_handler(int sig) {
    (void)sig;
    running = false;
}

static void refresh_display(void) {
    printf("\033[2J\033[H");
    display();
    printf("\n > ");
    fflush(stdout);
}

static void get_name(void) {
    printf("Enter your name: ");
    fflush(stdout);

    if (fgets(my_name, sizeof(my_name), stdin) == NULL) {
        strcpy(my_name, "Player");
        return;
    }

    size_t len = strlen(my_name);
    if (len > 0 && my_name[len - 1] == '\n') {
        my_name[len - 1] = '\0';
    }

    if (strlen(my_name) == 0) {
        strcpy(my_name, "Player");
    }
}

static void game_cleanup(void) {
    if (in_game && strlen(opp_name) > 0) {
        logger_log_disconnect(opp_name);
    }
    if (game_sock >= 0) {
        if (!using_udp) {
            tcp_close(game_sock);
        }
        game_sock = -1;
    }
    rudp_reset_recv_state();
    in_game = false;
    using_udp = false;
    memset(opp_name, 0, sizeof(opp_name));
    memset(&udp_peer_addr, 0, sizeof(udp_peer_addr));
}

static bool initiate_challenge(const player_info *player) {
    printf("Connecting to %s (%s:%u)...\n", player->name, player->ip_addr, player->port);
    int sock = tcp_connect(player->ip_addr, player->port);
    if (sock < 0) {
        printf("Failed to connect to %s\n", player->name);
        return false;
    }

    if (tcp_send_mssg(sock, MSG_CHALLENGE, my_name) < 0) {
        printf("Failed to send challenge");
        tcp_close(sock);
        return false;
    }

    printf("Waiting for %s to accept...\n", player->name);
    fflush(stdout);

    struct pollfd pfd = {.fd = sock, .events = POLLIN};
    int poll_result = poll(&pfd, 1, 30000);
    if (poll_result <= 0) {
        printf("Challenge timed out");
        tcp_close(sock);
        return false;
    }

    mssg_type_t type;
    char payload[MAX_PAYLOAD_LEN];
    int recv_result = tcp_recv_mssg(sock, &type, payload, sizeof(payload));
    if (recv_result <= 0 && type != MSG_ACCEPT && type != MSG_REJECT) {
        printf("Connection lost");
        tcp_close(sock);
        return false;
    }

    if (type == MSG_REJECT) {
        printf("%s rejected your challenge", player->name);
        tcp_close(sock);
        return false;
    }
    if (type != MSG_ACCEPT) {
        printf("Unexpected response from %s", player->name);
        tcp_close(sock);
        return false;
    }

    printf("%s accepted your challenge\n", player->name);
    game_sock = sock;
    strncpy(opp_name, player->name, MAX_NAME_LEN - 1);
    opp_name[MAX_NAME_LEN - 1] = '\0';

    game_init(&state, true);
    char seq[16];
    while (1) {
        printf("Enter your 5 digit sequence: ");
        fflush(stdout);
        if (fgets(seq, 16, stdin) == NULL) {
            return false;
        }
        size_t len = strlen(seq);
        if (len > 0 && seq[len - 1] == '\n') {
            seq[len - 1] = '\0';
        }

        if (set_master_seq(&state, seq)) break;
        printf("Invalid sequence. Must be exactly 5 digits (0-9).");
    }
    in_game = true;
    logger_log_game_start(true, opp_name);
    return true;
}

static bool isAccept() {
    char buf[16];
    while (1) {
        printf("Accept challenge? (yes/no) : ");
        fflush(stdout);

        if (fgets(buf, sizeof(buf), stdin) == NULL) {
            return false;
        }

        size_t len = strlen(buf);
        if (len > 0 && buf[len - 1] == '\n') {
            buf[len - 1] = '\0';
        }

        for (size_t i = 0; buf[i]; i++) {
            buf[i] = (char)tolower((unsigned char)buf[i]);
        }
        
        if (strcmp(buf, "yes") == 0 || strcmp(buf, "y") == 0) {
            return true;
        }
        if (strcmp(buf, "no") == 0 || strcmp(buf, "n") == 0) {
            return false;
        }
        
        printf("Please enter 'yes' or 'no'.\n");
    }
}

static bool handle_incoming_udp_challenge(const struct sockaddr_in *challenger_addr, const char *challenger_name) {
    printf("\n>>> %s wants to challenge you! (UDP) <<<\n", challenger_name);
    
    if (isAccept()) {
        if (rudp_send_challenge_response(game_udp_sock, challenger_addr, true) < 0) {
            printf("Failed to send accept");
            return false;
        }
        
        printf("Challenge accepted! You are the codebreaker. (UDP mode)");
        rudp_reset_recv_state();
        
        game_sock = game_udp_sock;
        using_udp = true;
        memcpy(&udp_peer_addr, challenger_addr, sizeof(udp_peer_addr));
        last_recv_time = rudp_get_time_ms();
        
        strncpy(opp_name, challenger_name, MAX_NAME_LEN - 1);
        opp_name[MAX_NAME_LEN - 1] = '\0';

        game_init(&state, false);
        in_game = true;
        logger_log_game_start(false, opp_name);

        return true;
    } else {
        rudp_send_challenge_response(game_udp_sock, challenger_addr, false);
        printf("Challenge rejected.\n");
        return false;
    }
}

static bool handle_incom_challenge(int conn_fd, const char *challenger_name) {
    printf("\n>>>%s wants to challenge you!!!<<<\n", challenger_name);

    if (isAccept()) {
        if (tcp_send_mssg(conn_fd, MSG_ACCEPT, NULL) < 0) {
            printf("Failed to send accept");
            tcp_close(conn_fd);
            return false;
        }
        
        printf("Challenge accepted! You are the codebreaker.");
        
        game_sock = conn_fd;
        strncpy(opp_name, challenger_name, MAX_NAME_LEN - 1);
        opp_name[MAX_NAME_LEN - 1] = '\0';

        game_init(&state, false);
        in_game = true;
        logger_log_game_start(false, opp_name);

        return true;
    } else {
        tcp_send_mssg(conn_fd, MSG_REJECT, NULL);
        tcp_close(conn_fd);
        printf("Challenge rejected.\n");
        return false;
    }
}

static void show_game_board(const game_state_t *state) {
    printf("\033[2J\033[H");
    if (state->is_mastermind) {
        printf("Role:   MASTERMIND  vs %s\n", opp_name);
    } else {
        printf("Role:   CODEBREAKER  vs %s\n", opp_name);
    }

    printf("╔════════════════════════════════════════╗\n");
    printf("║  Attempt  │  Guess   │   Feedback      ║\n");
    printf("╠════════════════════════════════════════╣\n");
    for (int i = 0; i < MAX_ATTEMPTS; i++) {
        printf("║    %2d     │  ", i + 1);
        
        if (i < state->current_attempt) {
            printf("%s", state->attempts[i]);
            printf("   │   ");
            printf("%s", state->feedback[i]);
            printf("         ║\n");
        } else if (i == state->current_attempt && !state->game_over) {
            printf("*****");
            printf("   │   ");
            printf("-----");
            printf("         ║\n");
        } else {
            printf("-----");
            printf("   │   ");
            printf("-----");
            printf("         ║\n");
        }
    }
    printf("╠════════════════════════════════════════╣\n");
    printf("║  Master:  │  ");
    if (state->is_mastermind || state->game_over) {
        printf("%s", state->master_sequence);
    } else {
        printf("*****");
    }
    printf("   │                 ║\n");
    printf("╚════════════════════════════════════════╝\n");

    if (state->game_over) {
        if (state->won) {
            if (state->is_mastermind) {
                printf("\nThe codebreaker cracked your code!!!\n");
            } else {
                printf("\nCongratulations! You cracked the code!\n");
            }
        } else {
            if (state->is_mastermind) {
                printf("\nYour code was unbreakable!\n");
            } else {
                printf("\nOut of attempts! The code was: %s\n", state->master_sequence);
            }
        }
    } else {
        printf("\nAttempts remaining: %d\n", MAX_ATTEMPTS - state->current_attempt);
    }

    if (!state->game_over && game_status[0] != '\0') {
        printf("\n%s\n", game_status);
    }

    if (!state->game_over) {
        if (state->is_mastermind) {
            if (game_status[0] == '\0') {
                printf("\nWaiting for %s to guess...\n", opp_name);
            }
        } else if (waiting_for_feedback) {
            printf("\nWaiting for feedback...\n");
        } else if (state->current_attempt >= MAX_ATTEMPTS) {
            printf("\nWaiting for the final result...\n");
        } else {
            printf("\nEnter guess (exactly 5 digits, 0-9): ");
        }
    }

    fflush(stdout);
}

static int64_t last_heartbeat_time = 0;

static void rudp_game_loop(void) {
    game_status[0] = '\0';
    waiting_for_feedback = false;

    show_game_board(&state);
    rudp_reset_recv_state();

    last_heartbeat_time = rudp_get_time_ms();
    while (running && in_game && !state.game_over) {
        int64_t now = rudp_get_time_ms();

        // sending heartbeat every RUDP_HEARTBEAT_INTERVAL_MS to keep connection alive
        if (now - last_heartbeat_time >= RUDP_HEARTBEAT_INTERVAL_MS) {
            rudp_send_heartbeat(game_udp_sock, &udp_peer_addr);
            last_heartbeat_time = now;
        }

        if (now - last_recv_time > RUDP_DISCONNECT_MS) {
            printf("\n%s disconnected (timeout).\n", opp_name);
            printf("\nPress Enter to return to lobby...");
            fflush(stdout);
            int c;
            while ((c = getchar()) != '\n' && c != EOF) {}
            game_cleanup();
            return;
        }

        struct pollfd pfds[2] = {
            { .fd = game_udp_sock, .events = POLLIN },
            { .fd = STDIN_FILENO, .events = POLLIN }
        };
        int poll_result = poll(pfds, 2, 100);
        if (poll_result < 0) {
            if (errno == EINTR) continue;
            break;
        }

        if (pfds[0].revents & POLLIN) {
            mssg_type_t type;
            char payload[256];
            struct sockaddr_in src;
            
            int recv_result = rudp_recv(game_udp_sock, &src, &type, payload, sizeof(payload));

            if (recv_result < 0) {
                printf("\nConnection error.\n");
                printf("\nPress Enter to return to lobby...");
                fflush(stdout);
                int c;
                while ((c = getchar()) != '\n' && c != EOF) {}
                game_cleanup();
                return;
            }

            if (recv_result == 0 && type == 0) {}
            else if (src.sin_addr.s_addr == udp_peer_addr.sin_addr.s_addr) {
                last_recv_time = rudp_get_time_ms();
                
                switch (type) {
                    case MSG_HEARTBEAT:
                        break;

                    case MSG_GUESS:
                        if (state.is_mastermind) {
                            if (validate_seq(payload)) {
                                char feedback[SEQUENCE_LEN + 1];
                                cal_feedback(state.master_sequence, payload, feedback);
                                game_rec_attempt(&state, payload, feedback);

                                if (rudp_send(game_udp_sock, &udp_peer_addr, MSG_FEEDBACK, feedback, strlen(feedback)) < 0) {
                                    printf("\nFailed to send feedback.\n");
                                    printf("\nPress Enter to return to lobby...");
                                    fflush(stdout);
                                    int c;
                                    while ((c = getchar()) != '\n' && c != EOF) {}
                                    game_cleanup();
                                    return;
                                }
                                
                                if (!state.game_over) {
                                    show_game_board(&state);
                                }
                                if (state.game_over) {
                                    rudp_send(game_udp_sock, &udp_peer_addr, MSG_GAME_OVER, state.master_sequence, strlen(state.master_sequence));
                                }
                            }
                        }
                        break;
                        
                    case MSG_FEEDBACK:
                        if (!state.is_mastermind) {
                            if (state.current_attempt > 0 && validate_feedback(payload)) {
                                strncpy(state.feedback[state.current_attempt - 1], payload, SEQUENCE_LEN);
                                state.feedback[state.current_attempt - 1][SEQUENCE_LEN] = '\0';

                                if (strcmp(payload, "xxxxx") == 0) {
                                    state.won = true;
                                    // state.game_over = true;
                                }
                                // if (state.current_attempt >= MAX_ATTEMPTS && !state.won) {
                                //     state.game_over = true;
                                // }
                            }
                            waiting_for_feedback = false;
                            game_status[0] = '\0';
                            show_game_board(&state);
                        }
                        break;
                        
                    case MSG_GAME_OVER:
                        if (!state.is_mastermind && strlen(payload) == SEQUENCE_LEN) {
                            strncpy(state.master_sequence, payload, SEQUENCE_LEN);
                            state.master_sequence[SEQUENCE_LEN] = '\0';
                        }
                        state.game_over = true;
                        waiting_for_feedback = false;
                        game_status[0] = '\0';
                        break;
                        
                    case MSG_DISCONNECT:
                        printf("\n%s disconnected.\n", opp_name);
                        printf("\nPress Enter to return to lobby...");
                        fflush(stdout);
                        int c;
                        while ((c = getchar()) != '\n' && c != EOF) {}
                        game_cleanup();
                        return;
                        
                    default:
                        break;
                }
            }
        }
        if (pfds[1].revents & POLLIN) {
            char input[64];
            if (fgets(input, sizeof(input), stdin) != NULL) {
                size_t len = strlen(input);
                if (len > 0 && input[len - 1] == '\n') {
                    input[len - 1] = '\0';
                }

                if (!state.is_mastermind && !state.game_over) {
                    if (waiting_for_feedback || state.current_attempt >= MAX_ATTEMPTS) {
                        snprintf(game_status, sizeof(game_status), "Please wait for the current guess's result.");
                        show_game_board(&state);
                    } else if (validate_seq(input)) {
                        game_status[0] = '\0';
                        strncpy(state.attempts[state.current_attempt], input, SEQUENCE_LEN);
                        state.attempts[state.current_attempt][SEQUENCE_LEN] = '\0';
                        strcpy(state.feedback[state.current_attempt], ".....");
                        state.current_attempt++;
                        waiting_for_feedback = true;

                        if (rudp_send(game_udp_sock, &udp_peer_addr, MSG_GUESS, input, strlen(input)) < 0) {
                            printf("\nFailed to send guess.\n");
                            printf("\nPress Enter to return to lobby...");
                            fflush(stdout);
                            int c;
                            while ((c = getchar()) != '\n' && c != EOF) {}
                            game_cleanup();
                            return;
                        }
                        
                        show_game_board(&state);
                    } else {
                        snprintf(game_status, sizeof(game_status), "Invalid guess. Enter exactly 5 digits (0-9).");
                        show_game_board(&state);
                    }
                } else if (state.is_mastermind && !state.game_over) {
                    snprintf(game_status, sizeof(game_status), "You are the Mastermind; wait for %s to guess.", opp_name);
                    show_game_board(&state);
                }
            }
        }
    }
    if (state.game_over) {
        show_game_board(&state);
        logger_log_game_end(state.won, state.master_sequence);
        printf("\nPress Enter to return to lobby...");
        fflush(stdout);
        int c;
        while ((c = getchar()) != '\n' && c != EOF) {}
    }
    
    game_cleanup();
}

static bool initiate_rudp_challenge(const player_info *player) {
    printf("Sending UDP challenge to %s at %s:%u...", player->name, player->ip_addr, DISCOVERY_PORT);

    struct sockaddr_in dest = {
        .sin_family = AF_INET,
        .sin_port = htons(player->port)
    };
    inet_pton(AF_INET, player->ip_addr, &dest.sin_addr);

    if (rudp_send_challenge(game_udp_sock, &dest, my_name) < 0) {
        printf("Failed to send UDP challenge");
        return false;
    }
    
    printf("Waiting for %s to accept (UDP)...\n", player->name);
    fflush(stdout);

    int64_t start_time = rudp_get_time_ms();
    while (rudp_get_time_ms() - start_time < 30000) {
        int poll_result = rudp_poll(game_udp_sock, 1000);
        
        if (poll_result < 0) {
            printf("Poll error");
            return false;
        }
        
        if (poll_result > 0) {
            struct sockaddr_in src;
            mssg_type_t type;
            char payload[256];
            
            int recv_result = rudp_recv(game_udp_sock, &src, &type, payload, sizeof(payload));
            if (src.sin_addr.s_addr == dest.sin_addr.s_addr) {
                if (type == MSG_RUDP_REJECT) {
                    printf("%s rejected your challenge", player->name);
                    return false;
                }
                
                if (type == MSG_RUDP_ACCEPT) {
                    printf("%s accepted your challenge! (UDP mode)\n", player->name);
                    rudp_reset_recv_state();
                    
                    game_sock = game_udp_sock;
                    using_udp = true;
                    memcpy(&udp_peer_addr, &dest, sizeof(dest));
                    last_recv_time = rudp_get_time_ms();
                    
                    strncpy(opp_name, player->name, MAX_NAME_LEN - 1);
                    opp_name[MAX_NAME_LEN - 1] = '\0';
                    
                    game_init(&state, true);
                    char seq[16];
                    while (1) {
                        printf("Enter your 5 digit sequence: ");
                        fflush(stdout);
                        if (fgets(seq, 16, stdin) == NULL) {
                            return false;
                        }
                        size_t len = strlen(seq);
                        if (len > 0 && seq[len - 1] == '\n') {
                            seq[len - 1] = '\0';
                        }

                        if (set_master_seq(&state, seq)) {
                            break;
                        }
                        printf("Invalid sequence. Must be exactly 5 digits (0-9).\n");
                    }
                    in_game = true;
                    logger_log_game_start(true, opp_name);
                    return true;
                }
            }
            (void)recv_result;
        }
    }
    
    printf("Challenge timed out");
    return false;
}

static void game_loop() {
    game_status[0] = '\0';
    waiting_for_feedback = false;
    show_game_board(&state);
    while (running && in_game && !state.game_over) {
        struct pollfd pfds[2] = {
            {.fd = game_sock, .events = POLLIN},
            {.fd = STDIN_FILENO, .events = POLLIN}
        };

        int poll_result = poll(pfds, 2, 100);
        if (poll_result < 0) {
            if (errno == EINTR) continue;
            break;
        }

        if (pfds[0].revents & POLLIN) {
            mssg_type_t type;
            char payload[MAX_PAYLOAD_LEN];
            int recv_result = tcp_recv_mssg(game_sock, &type, payload, sizeof(payload));

            if (recv_result <= 0 && type != MSG_GAME_OVER) {
                // connection lost
                printf("\n%s disconnected.\n", opp_name);
                printf("\nPress Enter to return to lobby...");
                fflush(stdout);
                int c;
                while ((c = getchar()) != '\n' && c != EOF) {}
                game_cleanup();
                return;
            }
            switch(type) {
                case MSG_GUESS:
                    if (state.is_mastermind) {
                        if (validate_seq(payload)) {
                            char feedback[SEQUENCE_LEN + 1];
                            cal_feedback(state.master_sequence, payload, feedback);
                            game_rec_attempt(&state, payload, feedback);
            
                            tcp_send_mssg(game_sock, MSG_FEEDBACK, feedback);
                            
                            if (!state.game_over) {
                                show_game_board(&state);
                            }
                            if (state.game_over) {
                                tcp_send_mssg(game_sock, MSG_GAME_OVER, state.master_sequence);
                            }
                        }
                    }
                    break;
                case MSG_FEEDBACK:
                    if (!state.is_mastermind) {
                        if (state.current_attempt > 0 && validate_feedback(payload)) {
                            strncpy(state.feedback[state.current_attempt - 1], payload, SEQUENCE_LEN);
                            state.feedback[state.current_attempt - 1][SEQUENCE_LEN] = '\0';
 
                            if (strcmp(payload, "xxxxx") == 0) {
                                state.won = true;
                                // state.game_over = true;
                            }
                            // if (state.current_attempt >= MAX_ATTEMPTS && !state.won) {
                            //     state.game_over = true;
                            // }
                        }
                        waiting_for_feedback = false;
                        game_status[0] = '\0';
                        show_game_board(&state);
                    }
                    break;
                case MSG_GAME_OVER:
                    if (!state.is_mastermind && strlen(payload) == SEQUENCE_LEN) {
                        strncpy(state.master_sequence, payload, SEQUENCE_LEN);
                        state.master_sequence[SEQUENCE_LEN] = '\0';
                    }
                    state.game_over = true;
                    waiting_for_feedback = false;
                    game_status[0] = '\0';
                    break;
                case MSG_DISCONNECT:
                    printf("\n%s disconnected.\n", opp_name);
                    printf("\nPress Enter to return to lobby...");
                    fflush(stdout);
                    int c;
                    while ((c = getchar()) != '\n' && c != EOF) {}
                    game_cleanup();
                    return;
                default:
                    break;
            }
        }

        if (pfds[1].revents & POLLIN) {
            char input[64];
            if (fgets(input, sizeof(input), stdin) != NULL) {
                size_t len = strlen(input);
                if (len > 0 && input[len - 1] == '\n') {
                    input[len - 1] = '\0';
                }

                if (!state.is_mastermind && !state.game_over) {
                    if (waiting_for_feedback || state.current_attempt >= MAX_ATTEMPTS) {
                        snprintf(game_status, sizeof(game_status), "Please wait for the current guess's result.");
                        show_game_board(&state);
                    } else if (validate_seq(input)) {
                        game_status[0] = '\0';
                        strncpy(state.attempts[state.current_attempt], input, SEQUENCE_LEN);
                        state.attempts[state.current_attempt][SEQUENCE_LEN] = '\0';
                        strcpy(state.feedback[state.current_attempt], ".....");
                        state.current_attempt++;
                        waiting_for_feedback = true;

                        tcp_send_mssg(game_sock, MSG_GUESS, input);
                        show_game_board(&state);
                    } else {
                        snprintf(game_status, sizeof(game_status), "Invalid guess. Enter exactly 5 digits (0-9).");
                        show_game_board(&state);
                    }
                } else if (state.is_mastermind && !state.game_over) {
                    snprintf(game_status, sizeof(game_status), "You are the Mastermind; wait for %s to guess.", opp_name);
                    show_game_board(&state);
                }
            }
        }
    }

    if (state.game_over) {
        show_game_board(&state);
        logger_log_game_end(state.won, state.master_sequence);
        
        printf("\nPress Enter to return to lobby...");
        fflush(stdout);
        int c;
        while ((c = getchar()) != '\n' && c != EOF) {}
    }
    
    game_cleanup();
}

static void handle_cmmd(const char *cmd) {
    int id;

    if (sscanf(cmd, "challenge %d", &id) == 1 || sscanf(cmd, "c %d", &id) == 1) {
        const player_info *player = get_player_by_id(id);
        if (player == NULL) {
            printf("Invalid player ID\n");
            return;
        } else {
            if (flag_cost_cutting) {
                if (initiate_rudp_challenge(player)) {
                    rudp_game_loop();
                }
            } else {
                if (initiate_challenge(player)) {
                    game_loop();
                }
            }
        }
        return;
    }

    if (strcmp(cmd, "quit") == 0 || strcmp(cmd, "q") == 0) {
        running = false;
    } else if (strcmp(cmd, "refresh") == 0 || strcmp(cmd, "r") == 0) {

    }
}

static void parse_args(int argc, char *argv[]) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--cost-cutting") == 0) {
            flag_cost_cutting = true;
        } else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            my_port = (uint16_t)atoi(argv[++i]);
        } else if (strcmp(argv[i], "--log") == 0) {
            flag_log = true;
        }
    }
}

int main(int argc, char *argv[]) {
    parse_args(argc, argv);

    if (flag_log) {
        if (logger_init() < 0) {
            fprintf(stderr, "Warning: Failed to initialize logger\n");
        } else {
            logger_set_enabled(true);
        }
    }

    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    get_name();
    player_list_init();

    int discovery_sock = discovery_init(DISCOVERY_PORT);
    if (discovery_sock < 0) {
        fprintf(stderr, "Failed to initialize discovery socket\n");
        return 1;
    }

    tcp_listen_sock = tcp_listen_init(my_port);
    if (tcp_listen_sock < 0) {
        fprintf(stderr, "Failed to initialize TCP listen socket on port %u\n", my_port);
        discovery_close(discovery_sock);
        return 1;
    }
    tcp_set_non_blocking(tcp_listen_sock);

    game_udp_sock = rudp_init(my_port);
    if (game_udp_sock < 0) {
        fprintf(stderr, "Failed to initialize game UDP socket on port %u\n", my_port);
        tcp_close(tcp_listen_sock);
        discovery_close(discovery_sock);
        return 1;
    }

    printf("Starting as '%s' on port %u...\n", my_name, my_port);
    if (flag_cost_cutting) {
        printf("Cost-cutting mode enabled\n");
    }
    if (flag_log) {
        printf("Logging enabled\n");
    }

    refresh_display();

    time_t last_broadcast = 0;

    while (running) {
        time_t now = time(NULL);

        if (now - last_broadcast >= BROADCAST_INTERVAL) {
            discovery_broadcast(discovery_sock, my_name, my_port);
            last_broadcast = now;
        }
        
        if (now - last_stale_check >= 1) {
            int removed = player_remove_stale(STALE_TIMEOUT);
            if (removed > 0) {
                refresh_display();
            }
            last_stale_check = now;
        }

        struct pollfd pfds[4] = {
            {.fd = discovery_sock, .events = POLLIN},
            {.fd = tcp_listen_sock, .events = POLLIN},
            {.fd = game_udp_sock, .events = POLLIN},
            {.fd = STDIN_FILENO, .events = POLLIN}
        };
        int poll_result = poll(pfds, 4, 100);
        if (poll_result < 0) {
            if (running && errno != EINTR) {
                perror("poll");
            }
            continue;
        }

        if (pfds[0].revents & POLLIN) {
            player_info player;
            struct sockaddr_in addr;
            int result = discovery_receive(discovery_sock, &player, &addr);
            if (result > 0) {
                if (strcmp(player.name, my_name) != 0) {
                    player_list_update(player.name, player.ip_addr, player.port);
                    if (player_list_changed()) {
                        refresh_display();
                    }
                }
            }
        }

        if (pfds[1].revents & POLLIN) {
            char ip[16];
            int conn_fd = tcp_accept(tcp_listen_sock, ip);

            if (conn_fd >= 0) {
                mssg_type_t type;
                char payload[MAX_PAYLOAD_LEN];
                int recv_result = tcp_recv_mssg(conn_fd, &type, payload, sizeof(payload));
                
                if (recv_result > 0 && type == MSG_CHALLENGE) {
                    if (handle_incom_challenge(conn_fd, payload)) {
                        game_loop();
                        refresh_display();
                    }
                } else {
                    tcp_close(conn_fd);
                }
            }
        }

        if (pfds[2].revents & POLLIN) {
            if (flag_cost_cutting && !in_game) {
                struct sockaddr_in src;
                mssg_type_t type = 0;
                char payload[256] = {0};

                int recv_result = rudp_recv(game_udp_sock, &src, &type, payload, sizeof(payload));
                if (recv_result > 0 && type == MSG_RUDP_CHALLENGE) {
                    if (handle_incoming_udp_challenge(&src, payload)) {
                        rudp_game_loop();
                        refresh_display();
                    }
                }
            } else if (!flag_cost_cutting) {
                char discard[256];
                struct sockaddr_in src;
                socklen_t sl = sizeof(src);
                recvfrom(game_udp_sock, discard, sizeof(discard), 0, (struct sockaddr *)&src, &sl);
            }
        }

        if (pfds[3].revents & POLLIN) {
            char input[256];
            if (fgets(input, sizeof(input), stdin) != NULL) {
                size_t len = strlen(input);
                if (len > 0 && input[len - 1] == '\n') {
                    input[len - 1] = '\0';
                }

                handle_cmmd(input);

                if (running) {
                    refresh_display();
                }
            }
        }
    }

    printf("\nShutting down...\n");
    game_cleanup();
    if (tcp_listen_sock >= 0) {
        tcp_close(tcp_listen_sock);
    }
    if (game_udp_sock >= 0) {
        rudp_close(game_udp_sock);
    }
    discovery_close(discovery_sock);
    logger_close();
    return 0;
}