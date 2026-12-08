// SPDX-License-Identifier: GPL-3.0-only
// a8video.h: the Atari's picture on the TMS9918 (a8video.c)
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "nescv/nescv.h"

#define A8V_TOP 24              // the usual first line shown, of atari800's 240 (scanline 32)

// The encoder's memory, n bytes of it, for the plugin's start: until a8v_init()
void *a8v_scratch(size_t n);
void a8v_init(void);            // after the machine has started (its palette)
uint8_t a8v_colour(int atari_colour);
int a8v_top(void);              // the first of the Atari's 240 lines shown now
bool a8v_wants(void);           // the encoder takes a new picture now
// Around each Atari frame: picture, whether the lines ANTIC draws are the
// next picture; a8v_frame_end() then hands it over (border: the Atari's
// COLBK) and says whether it was whole (a crash cuts a frame short).
void a8v_frame_start(bool picture);
bool a8v_frame_end(uint64_t index, int border);
// this TV frame's list (NESCV_LIST_MAX bytes), with the sound bytes
size_t a8v_list(const uint8_t *psg, int npsg, uint8_t *out);
const nescv_stats_t *a8v_stats(void);
