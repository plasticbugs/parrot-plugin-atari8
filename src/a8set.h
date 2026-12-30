// SPDX-License-Identifier: GPL-3.0-only
// a8set.h: each game's choices, kept on the card (a8set.c)
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "cvsd.h"             // (and fsro.h)

#define A8SET_TONES   4         // the sound as tones, not samples
#define A8SET_PICTURE 3         // the picture: A8V_BY_ITSELF (0), A8V_USUAL, A8V_FIT or A8V_CLOSE
#define A8SET_ROOM    1024      // the memory it works in

// The choices for a game, by the path and size the menu gave ("" and 0: BASIC).
// 0, the start's, if it has none.
unsigned a8set_load(fs_t *fs, void *room, const char *path, uint32_t size);
// False: not saved (no room, read-only, no card), and nothing else harmed.
// Both open a file on fs: one opened before isn't open any more.
bool a8set_save(fs_t *fs, void *room, const char *path, uint32_t size, unsigned set);
