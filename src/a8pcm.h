// SPDX-License-Identifier: GPL-3.0-only
// a8pcm.h: POKEY's sound as samples (a8pcm.c)
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "arcade/arclist.h"

// A list's samples come from A8PCM_OVER steps each, A8PCM_STEPS a list
#define A8PCM_OVER  4
#define A8PCM_STEPS (ARC_PCM_N * A8PCM_OVER)

// From now on (the Atari's cycle now) the samples are wanted, or not: the
// registers are followed either way.
void a8pcm_on(bool on, uint32_t now);
// The Atari has run to cycle now: the steps up to it
void a8pcm_run(uint32_t now);
// How many steps are made and not used yet. A list takes A8PCM_STEPS.
int a8pcm_have(void);
// The next ARC_PCM_N samples, for arc_dac_samples(): only with
// a8pcm_have() >= A8PCM_STEPS. True if they aren't silence.
bool a8pcm_list(int16_t s[ARC_PCM_N]);
// Has POKEY's level moved since the last call?
bool a8pcm_heard(void);
// Leave only the last n steps waiting (while it's silent, and no list takes them)
void a8pcm_keep(int n);
