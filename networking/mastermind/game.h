#ifndef GAME_H
#define GAME_H

#include <stdbool.h>
#define SEQUENCE_LEN 5
#define MAX_ATTEMPTS 12

typedef struct {
    char master_sequence[SEQUENCE_LEN + 1];
    char attempts[MAX_ATTEMPTS][SEQUENCE_LEN + 1];
    char feedback[MAX_ATTEMPTS][SEQUENCE_LEN + 1];
    int current_attempt;
    bool is_mastermind;
    bool game_over;
    bool won;
} game_state_t;

void game_init(game_state_t *state, bool is_mastermind);
bool validate_seq(const char *seq);
bool validate_feedback(const char *fb);
void cal_feedback(const char *master, const char *guess, char *feedback);
void game_rec_attempt(game_state_t *state, const char *guess, const char *fb);
bool is_game_over(const game_state_t *state);
bool set_master_seq(game_state_t *state, const char *seq);

#endif