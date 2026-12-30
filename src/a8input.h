// SPDX-License-Identifier: GPL-3.0-only
// a8input.h: the console's controllers, USB pads and a USB keyboard as the
// Atari's joysticks, console keys and keyboard (a8input.c)
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "cvusb_keys.h"

// Each TV frame, before the Atari's frame: the console's two controllers as
// cvf_input() and cvf_input2() read them (low = pressed), and the USB pads.
// Fills a8_input (a8plat.h).
void a8in_frame(const uint8_t joy[2], const uint8_t fire[2], const uint8_t key[2]);
// Each key from the USB keyboard, down and up
void a8in_key(const cvkey_t *k);
// The keyboard has been used (for the note)
bool a8in_typed(void);
// Samples or tones: the player has asked for the other (once each time)
bool a8in_take_sound(void);
