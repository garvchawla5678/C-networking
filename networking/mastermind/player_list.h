#ifndef PLAYER_LIST_H
#define PLAYER_LIST_H

#include "protocol.h"
#include <stdbool.h>

void player_list_init(void);
bool player_list_update(const char *name, const char *ip, uint16_t port);
int player_remove_stale(int timeout_sec);
void display(void);
const player_info *get_player_by_id(int id); 
int player_count(void);
bool player_list_changed(void);

#endif