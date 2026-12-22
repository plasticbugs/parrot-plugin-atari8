// SPDX-License-Identifier: GPL-3.0-only
// a8fuji.h: a FujiNet on the Atari's serial port (a8fuji.c).
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "cvsd.h"             // (and fsro.h)

// Where FujiNet's own folder keeps things on the card
#define A8FN_DISKS    "/FujiNet/Atari 800"         // CONFIG's disk, and disks from servers
#define A8FN_CONFIG   A8FN_DISKS "/autorun.atr"    // CONFIG (fujinet-config), as FujiNet's flash has it
#define A8FN_SETTINGS "/FujiNet/Settings"          // fnconfig.ini and the app keys
#define A8FN_ENTRY    "(FujiNet).fuji"             // the FujiNet entry, at the top of the home folder

// The memory a8fuji_init() takes: its state, the card's file system first
uint32_t a8fuji_size(void);
// At the start, before the Atari: state (a8fuji_size() bytes, in the PSRAM,
// with the card's fs_t at its start, mounted already if mounted), the
// memory disk images go in (lo to hi), and the function that keeps the
// console served while the card is busy.
void a8fuji_init(void *state, bool mounted, uint8_t *lo, uint8_t *hi, void (*yield)(void));
// Started from the FujiNet entry: CONFIG is in D1 (the launched "/GAME"),
// as when a FujiNet is switched on
void a8fuji_power_on(void);
// The FujiNet entry, made in home if CONFIG is on the card and it isn't there
void a8fuji_entry(const char *home);
// Each pass of the main loop: card and network work for the command
// waiting, until the time (time_us_32()) end
void a8fuji_poll(uint32_t end);
// A command waits for the card or the network
bool a8fuji_busy(void);
// Each pass of the main loop, busy or not: the netstream's bytes to and
// from the adapter, and when the adapter came
void a8fuji_task(void);
// The Atari was reset: a command it was waiting for is forgotten. Cold (the
// power): the network units are closed too, as a FujiNet's are when the
// Atari's power goes
void a8fuji_reset(bool cold);

// For a8fnio_local.c: the card (NULL without one), a sector's buffer, one
// sector read that keeps the console served
fs_t *a8fuji_fs(void);
uint8_t *a8fuji_sector(void);
bool a8fuji_read(uint32_t lba, uint8_t *buf);
