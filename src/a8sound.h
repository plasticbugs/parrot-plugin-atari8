// SPDX-License-Identifier: GPL-3.0-only
// a8sound.h: POKEY's channels as the console's SN76489 bytes (a8sound.c)
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define A8SND_MAX 11            // the whole chip, and the noise's kind when it changes

void a8snd_init(void);
// From POKEY's registers after a frame (AUDF1-4, AUDC1-4, AUDCTL): the PSG
// bytes for the list; returns how many
int a8snd_psg(const uint8_t *audf, const uint8_t *audc, uint8_t audctl, uint8_t out[A8SND_MAX]);
