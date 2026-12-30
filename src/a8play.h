// SPDX-License-Identifier: GPL-3.0-only
// a8play.h: each list, with its sound: samples or tones (a8play.c)
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void a8play_init(void);
// Samples (the start) or tones: from the next list on, without a click
void a8play_set(bool samples);
bool a8play_samples(void);
// Quiet: the sound goes down without a click and stays off until it's
// called with false. True once it's off: lists are plain then, and one that
// comes late (the card is being written) isn't heard.
bool a8play_hush(bool quiet);
// The last list had samples: the console goes straight from it into the
// next (a list a little longer than a TV frame, ARC_PCM_LIST_T), and no
// longer one each TV frame
bool a8play_b2b(void);
// The Atari hasn't run far enough for the next list's samples: another frame
bool a8play_short(void);
// Before a frame: the next list will take two (no time for a picture then)
bool a8play_two(void);
// The next list into out (NESCV_LIST_MAX), its length
size_t a8play_list(uint8_t *out);
