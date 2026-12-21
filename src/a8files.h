// SPDX-License-Identifier: GPL-3.0-only
// a8files.h: the files the atari800 core can open, all of them already in
// memory (the game in the PSRAM, the Atari's ROMs when the card has them).
// The core's fopen() is a8_fopen() (vendor/atari800/src/config.h).
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

void a8_files_clear(void);
// name: a short path of the plugin's own, "/GAME", "/OSXL" (a8plat.c)
bool a8_files_add(const char *name, const uint8_t *data, uint32_t size);
bool a8_files_have(const char *name);
bool a8_files_get(const char *name, const uint8_t **data, uint32_t *size);
