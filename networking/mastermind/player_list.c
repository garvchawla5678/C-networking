#include "player_list.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static player_info players[MAX_PLAYERS];
static int players_count = 0;
static bool list_changed = false;

void player_list_init(void) {
    memset(players, 0, sizeof(players));
    players_count = 0;
    list_changed = true;
}

bool player_list_update(const char *name, const char *ip, uint16_t port) {
    time_t now = time(NULL);
    for (int i = 0; i < players_count; i++) {
        if (strcmp(players[i].name, name) == 0 && strcmp(players[i].ip_addr, ip) == 0) {
            players[i].port = port;
            players[i].last_seen = now;
            return true;
        }
    }
    if (players_count >= MAX_PLAYERS) return false;

    player_info *p = &players[players_count];
    p->id = players_count + 1;
    strncpy(p->name, name, MAX_NAME_LEN - 1);
    p->name[MAX_NAME_LEN - 1] = '\0';
    strncpy(p->ip_addr, ip, sizeof(p->ip_addr) - 1);
    p->ip_addr[sizeof(p->ip_addr) - 1] = '\0';
    p->port = port;
    p->last_seen = now;
    players_count++;
    list_changed = true;

    return true;
}

int player_remove_stale(int timeout_sec) {
    int removed = 0;
    time_t now = time(NULL);
    for (int i = 0; i < players_count; ) {
        if (now - players[i].last_seen > timeout_sec) {
            for (int j = i; j < players_count - 1; j++) {
                players[j] = players[j + 1];
                players[j].id = j + 1;
            }
            players_count--;
            list_changed = true;
            removed++;
        } else {
            i++;
        }
    }
    return removed;
}

void display(void) {
    time_t now = time(NULL);

    printf("\n");
    printf("┌────┬────────────────────────────────┬─────────────────┬───────┬──────────┐\n");
    printf("│ ID │ Name                           │ IP              │ Port  │ Last Seen│\n");
    printf("├────┼────────────────────────────────┼─────────────────┼───────┼──────────┤\n");

    if (players_count == 0) {
        printf("│    │ No players online              │                 │       │          │\n");
    } else {
        for (int i = 0; i < players_count; i++) {
            int seconds_ago = (int)(now - players[i].last_seen);
            printf("│ %2d │ %-30s │ %-15s │ %5u │ %4ds ago│\n", players[i].id, players[i].name, players[i].ip_addr, players[i].port, seconds_ago);
        }
    }
    printf("└────┴────────────────────────────────┴─────────────────┴───────┴──────────┘\n");
}

const player_info *get_player_by_id(int id) {
    if (id < 1 || id > players_count) return NULL;
    return &players[id - 1];
}

int player_count(void) {
    return players_count;
}

bool player_list_changed(void) {
    bool changed = list_changed;
    list_changed = false;
    return changed;
}