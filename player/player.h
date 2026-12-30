/* The frame sequence shared by every platform: fixed 60 Hz steps, pausing on
 * script errors, and hot reload. The platform owns the loop and calls in here;
 * the player calls back through platform.h for input, audio and presenting. */
#ifndef CARTWHEEL_PLAYER_H
#define CARTWHEEL_PLAYER_H

#include "../core/cartwheel.h"
#include "../script/script.h"

typedef struct Player {
    CwCore core;
    Script *script;             /* NULL if the game failed to load */
    char game_dir[CW_PATH_MAX];
    char title[64];
    bool paused;                /* stopped on `error` until the next reload */
    CwError error;
    double unspent_time;        /* seconds not yet turned into steps */
} Player;

/* Load the game. If that fails, the player starts out paused on the error. */
void player_init(Player *player, const char *game_dir);

/* Throw away all game state and load the game again from disk. */
void player_reload(Player *player);

/* Run however many steps `elapsed` seconds calls for, then present. */
void player_frame(Player *player, double elapsed);

void player_shutdown(Player *player);

#endif
