#include "game.h"
#include <string.h>
#include <ctype.h>

void game_init(game_state_t *state, bool is_mastermind) {
    memset(state, 0, sizeof(game_state_t));
    state->is_mastermind = is_mastermind;
    state->current_attempt = 0;
    state->game_over = false;
    state->won = false;
    
    for (int i = 0; i < MAX_ATTEMPTS; i++) {
        memset(state->attempts[i], 0, SEQUENCE_LEN + 1);
        memset(state->feedback[i], 0, SEQUENCE_LEN + 1);
    }
   
    memset(state->master_sequence, 0, SEQUENCE_LEN + 1);
}

bool validate_seq(const char *seq) {
    if (seq == NULL) 
        return false;
    
    size_t len = strlen(seq);
    if (len != SEQUENCE_LEN) {
        return false;
    }
    for (int i = 0; i < SEQUENCE_LEN; i++) {
        if (!isdigit((unsigned char)seq[i])) {
            return false;
        }
    }   
    return true;
}

bool validate_feedback(const char *fb) {
    if (fb == NULL) 
        return false;
    
    size_t len = strlen(fb);
    if (len != SEQUENCE_LEN) {
        return false;
    }
    for (int i = 0; i < SEQUENCE_LEN; i++) {
        if (fb[i] != 'x' && fb[i] != 'o' && fb[i] != '-') {
            return false;
        }
    }
    return true;
}

void cal_feedback(const char *master, const char *guess, char *feedback) {
    bool master_used[SEQUENCE_LEN] = {false};
    bool guess_used[SEQUENCE_LEN] = {false};
    
    int exact_matches = 0;
    int partial_matches = 0;
 
    for (int i = 0; i < SEQUENCE_LEN; i++) {
        if (guess[i] == master[i]) {
            exact_matches++;
            master_used[i] = true;
            guess_used[i] = true;
        }
    }

    for (int i = 0; i < SEQUENCE_LEN; i++) {
        if (guess_used[i]) {
            continue;  
        }
        
        for (int j = 0; j < SEQUENCE_LEN; j++) {
            if (master_used[j]) {
                continue;  
            }
            
            if (guess[i] == master[j]) {
                partial_matches++;
                master_used[j] = true;
                guess_used[i] = true;
                break;
            }
        }
    }

    int pos = 0;
    for (int i = 0; i < exact_matches; i++) {
        feedback[pos++] = 'x';
    }
    for (int i = 0; i < partial_matches; i++) {
        feedback[pos++] = 'o';
    }
    while (pos < SEQUENCE_LEN) {
        feedback[pos++] = '-';
    }
    feedback[SEQUENCE_LEN] = '\0';
}

void game_rec_attempt(game_state_t *state, const char *guess, const char *fb) {
    if (state->current_attempt >= MAX_ATTEMPTS) {
        return;
    }
    
    strncpy(state->attempts[state->current_attempt], guess, SEQUENCE_LEN);
    state->attempts[state->current_attempt][SEQUENCE_LEN] = '\0';
    
    strncpy(state->feedback[state->current_attempt], fb, SEQUENCE_LEN);
    state->feedback[state->current_attempt][SEQUENCE_LEN] = '\0';
    
    state->current_attempt++;

    if (strcmp(fb, "xxxxx") == 0) {
        state->won = true;
        state->game_over = true;
    }
    
    if (state->current_attempt >= MAX_ATTEMPTS && !state->won) {
        state->game_over = true;
    }
}

bool is_game_over(const game_state_t *state) {
    return state->game_over;
}

bool set_master_seq(game_state_t *state, const char *seq) {
    if (!validate_seq(seq)) {
        return false;
    }
    
    strncpy(state->master_sequence, seq, SEQUENCE_LEN);
    state->master_sequence[SEQUENCE_LEN] = '\0';
    return true;
}