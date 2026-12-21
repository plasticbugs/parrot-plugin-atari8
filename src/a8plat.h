// SPDX-License-Identifier: GPL-3.0-only
// a8plat.h: the glue between the atari800 core and the rest of the plugin.
// After Pico2Atari8's a8_platform.h (alijani1/Pico2Atari8, GPL-3.0).
//
// main.c fills a8_input from the controllers before each frame, and
// a8plat.c answers the core's PLATFORM_* calls from it.
#pragma once
#include <stdbool.h>
#include <stdint.h>

// stick bits (set = held)
#define A8_UP    0x01
#define A8_DOWN  0x02
#define A8_LEFT  0x04
#define A8_RIGHT 0x08

typedef struct {
    uint8_t stick[4];       // A8_UP | A8_DOWN | A8_LEFT | A8_RIGHT, per port
    uint8_t trig[4];        // fire, per port: 1 = held
    uint8_t start, select, option;
    int key;                // the AKEY_* code held (with AKEY_SHFT, AKEY_CTRL), or AKEY_NONE
    int shift, ctrl;        // SHIFT / CONTROL held, as the Atari reads them alone (a 5200: shift is its second button)
    bool brk;               // BREAK held
    uint8_t pot[8];         // a 5200's sticks from a USB pad's analog stick: x, y for each port, or 0 for
                            // none (then the stick's directions, as A8_5200_MIN, _CENTRE and _MAX)
} a8_input_t;

// A 5200 stick's pot values, as atari800's INPUT_joy_5200_min, _center and
// _max: a digital stick reads one of these, an analog one anything between.
// 228 is a pot that never charged: no stick, or pot common off (a8plat.c).
#define A8_5200_MIN    6
#define A8_5200_CENTRE 114
#define A8_5200_MAX    220

extern a8_input_t a8_input;

enum { A8_MACHINE_XL, A8_MACHINE_800, A8_MACHINE_5200 };

// Before a8_start(): the XL's RAM (64, an 800XL; 128, a 130XE; 320, a 130XE
// with 320 KB), and memory the machine's ROM images, the RAM hidden under
// ROM and an XE's extra RAM live in, which is only copied in and out
// (A8_SPARE_RAM: vendor/atari800/src/memory.c), A8_SPARE_SIZE bytes.
extern int a8_ram_kb;
extern uint8_t *a8_spare;
#define A8_XE_SPARE   (17 * 16384)
#define A8_POLY17_AT  (0x10800 + A8_XE_SPARE)   // POKEY's random bits (16385 bytes)
#define A8_ARTIF_AT   (A8_POLY17_AT + 0x4100)   // ANTIC's artifacting tables (6 KB)
#define A8_MAPRAM_AT  (A8_ARTIF_AT + 0x1800)    // the XL's MapRAM (2 KB)
#define A8_SPARE_SIZE (A8_MAPRAM_AT + 0x800)

// The built-in ROMs (src/a8roms.c): copied to `to` (A8_ROMS_SIZE bytes, in
// the PSRAM) before the first a8_start(), once. Returns where they are.
#define A8_ROMS_SIZE 0x9000
const uint8_t *a8_roms_place(uint8_t *to);

// Start the machine: an 800XL with 64 KB (or an 800 with 48 KB, or a
// 5200), NTSC, with game ("/GAME", a8files.c) if there is one. basic: Altirra
// BASIC (or ATARIBAS.ROM) in, as with no OPTION held at power-on. False if
// the core couldn't start or open the game.
bool a8_start(int machine, bool have_game, bool basic);
int a8_machine(void);
// A 5200's pots are live: pot common on (CONSOL bit 2), so they read the sticks.
bool a8_pots_live(void);
// One frame of the Atari (262 lines). draw: ANTIC draws the picture into
// a8_screen (and works out the collisions, which games need every frame).
void a8_frame(bool draw);
// The 6502 hit a crash opcode in the last frame. a8_handle_crash() starts
// the game again on an 800 if it was on the XL (true), or gives up (false).
extern volatile bool a8_crashed;
bool a8_handle_crash(bool have_game);
void a8_warmstart(void);     // the RESET key
void a8_coldstart(void);     // power off and on
// The 6502's crash address, for the note
unsigned a8_crash_pc(void);

// The Atari's picture: 240 lines of 384 colour numbers, handed to a8video.c
// a line at a time as ANTIC draws them
#define A8_SCREEN_W 384
#define A8_SCREEN_H 240
// atari800's palette: 256 colours as 0xRRGGBB
int a8_palette(int c);

// A raw 5200 cartridge? (its last 6 bytes, and its size) 1 yes, 0 no, -1 can't tell
int a8_raw_cart_is_5200(const uint8_t *tail, long size);
// A .car header names a 5200 cartridge
bool a8_car_is_5200(const uint8_t *header);

// What the core said last (Log_print), for the note when something fails
extern char a8_last_log[64];
