#ifndef GAME_H
#define GAME_H

#include "defines.h"

#define IN_LEFT  1
#define IN_RIGHT 2
#define IN_UP    4
#define IN_DOWN  8

void game_new_run(void);
void game_step(uint8_t pressed);
void game_crash_step(void);
uint8_t autoplay_input(void);

#endif
