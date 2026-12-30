// SPDX-License-Identifier: GPL-3.0-only
// test/bench.c: the plugin's work for each TV frame, for
// tools/armcount/armcount.py (the kit's tools/armcount/bench.c, made
// this plugin's): an Atari frame with its picture and sound, and the
// list made of them. test/bench.sh builds and runs it.
//
// The game is at the PSRAM's start (--load 0x11000000=GAME) and its size
// in bench_size (--load bench_size=FILE: 4 bytes, little-endian). A
// script holds START now and then and moves the joystick, so a game gets
// going and keeps moving.
//
// After the passes it was asked for (bench_lists, 4 bytes), it reports in
// lists that spin: the Atari's frames, the pictures and the TV's frames
// (from pass BENCH_FROM), then the emulator's deepest stack, malloc's heap
// and the lists with samples that came late.
//
// BENCH_TONES: the sound as tones. BENCH_BUSY_US: time taken from each pass,
// as the FujiNet's work takes it. BENCH_PICTURE: a8video.h's A8V_FIT or
// A8V_CLOSE.
#include <stdint.h>
#include <string.h>

#include "benchclock.h"
#include "cvpsram.h"

#include "config.h"
#include "akey.h"
#include "atari.h"
#include "gtia.h"

#include "a8files.h"
#include "a8plat.h"
#include "a8pcm.h"
#include "a8play.h"
#include "a8video.h"

uint8_t bench_size[4];
uint8_t bench_lists[4];

static uint8_t list[NESCV_LIST_MAX];

#ifndef BENCH_MHZ
#define BENCH_MHZ 150       // the clock the TV's frames are counted at
#endif
#ifndef BENCH_FROM
#define BENCH_FROM 300      // the pass the counts start at
#endif

static uint32_t word(const uint8_t *b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; }

#ifdef BENCH_HOST
#include <stdio.h>
#include <stdlib.h>
void bench_mark(void) {
    static uint32_t lists, limit, t0;
    if (!limit) {
        const char *n = getenv("BENCH_LISTS");
        limit = n && atoi(n) > 0 ? (uint32_t)atoi(n) : 600;
        t0 = bench_us();
    }
    if (++lists >= limit) {
        printf("%u lists in %u ms on this computer\n", (unsigned)lists, (unsigned)((bench_us() - t0) / 1000));
        exit(0);
    }
}
#else
void __attribute__((noinline)) bench_mark(void) { __asm volatile("" ::: "memory"); }

// a heap for newlib's malloc (the core's, fmemopen's)
static uint8_t heap[24 * 1024] __attribute__((aligned(8)));
static uint32_t heap_used;
void *_sbrk(int n) {
    if (n < 0 || heap_used + (uint32_t)n > sizeof heap) return (void *)-1;
    void *p = heap + heap_used;
    heap_used += (uint32_t)n;
    return p;
}
#endif

static void spin(uint32_t n) {
    for (volatile uint32_t i = 0; i < n; i++) {
    }
}

#define PAINT 32768u
static uint8_t *paint_base;

int main(void) {
#ifndef BENCH_HOST
    {   // paint the stack below here
        uint8_t here;
        paint_base = &here - 256 - PAINT;
        memset(paint_base, 0xA8, PAINT);
    }
#endif
    const uint32_t size = word(bench_size);
    const uint32_t lists = word(bench_lists) ? word(bench_lists) : 600;
    a8_files_clear();
    if (size) a8_files_add("/GAME", CVPSRAM_CACHED, size);
    a8_spare = CVPSRAM_CACHED + (6u << 20);
    a8_roms_place(CVPSRAM_CACHED + (6u << 20) + 0x60000);     // (main.c's ROMS_AT)
    #ifdef BENCH_5200
    const int machine = A8_MACHINE_5200;
#else
    const int machine = A8_MACHINE_XL;
#endif
    if (!a8_start(machine, size != 0, size == 0)) for (;;) bench_mark();
    a8v_init();
    a8play_init();
#ifdef BENCH_TONES
    a8play_set(false);
#endif
#ifdef BENCH_PICTURE
    a8v_set_choice(BENCH_PICTURE);
#endif
    // main.c's loop, with the TV's frames kept from the cycles each pass
    // takes (BENCH_MHZ's): a pass starts at a TV frame, or at once if one
    // began while the last pass ran, and after a pass that let 2 or more go
    // by it runs one Atari frame more, without a picture. With samples a list
    // is made as soon as the one before it is taken, which is when the one
    // before that ends: it's late if it's not ready then.
    uint64_t start = 0;                 // when the last list handed over starts
    uint32_t late = 0;
    bool behind = false;
    const uint64_t tv_cycles = 2516000ull * BENCH_MHZ / 150;
    const uint64_t b2b_cycles = tv_cycles * ARC_PCM_PERIOD_T / 59736;
    uint64_t now = 0, index = 0;
    uint32_t seen = 0, frames = 0, pictures = 0, tv0 = 0;
    for (uint32_t pass = 1; pass <= lists; pass++) {
        const bool b2b = a8play_b2b();
        uint32_t tv = (uint32_t)(now / tv_cycles);
        if (!b2b && tv == seen) now = (uint64_t)++tv * tv_cycles;       // wait for the next
        const uint32_t passed = tv - seen;
        seen = tv;
        if (pass == BENCH_FROM) frames = pictures = late = 0, tv0 = tv;
#ifdef BENCH_SQUEEZE
        if (pass == BENCH_FROM / 2) a8v_view(A8V_SQUEEZE);
#endif
        const uint32_t c0 = bench_cycles();
        memset(&a8_input, 0, sizeof a8_input);
        a8_input.key = AKEY_NONE;
        const uint32_t t = tv % 600;
        a8_input.start = t >= 240 && t < 246;
        if (machine == A8_MACHINE_5200 && t >= 240 && t < 246) a8_input.key = AKEY_5200_START;
        static const uint8_t DIRS[4] = {A8_LEFT, A8_UP, A8_RIGHT, A8_DOWN};
        a8_input.stick[0] = DIRS[(tv / 40) % 4];
        a8_input.trig[0] = (tv / 8) % 3 == 0;
        const int n = !b2b && passed >= 2 ? 2 : 1;
        for (int f = 0; f < n || (b2b && f < 3 && a8play_short()); f++) {
            a8v_frame_start(f == n - 1 && !(b2b && (behind || a8play_two())) && a8v_wants());
            a8_frame(true);
            if (a8v_frame_end(index + 1, GTIA_COLBK)) index++, pictures++;
            if (a8_crashed) a8_handle_crash(size != 0);
            frames++;
        }
        a8play_list(list);
        now += bench_cycles() - c0;
#ifdef BENCH_BUSY_US
        now += (uint64_t)BENCH_BUSY_US * BENCH_MHZ;
#endif
        if (a8play_b2b()) {
            behind = now > start + (b2b ? 0 : tv_cycles);       // the console was waiting for it (main.c)
            if (now < start) now = start;
            const uint64_t end = start + (b2b ? b2b_cycles : tv_cycles);
            if (b2b && now > end) late++;
            start = now > end ? now : end;
        } else {
            start = now;
        }
        bench_mark();
    }
    // the report, as lists that spin: 10,000 times, then once for each Atari
    // frame, picture and TV frame since BENCH_FROM, each byte of stack the
    // emulator used, and each byte of heap newlib's malloc took
    const uint32_t tvs = (uint32_t)(now / tv_cycles) - tv0;
#ifndef BENCH_HOST
    uint32_t used = PAINT;
    for (uint32_t i = 0; i < PAINT; i++)
        if (paint_base[i] != 0xA8) {
            used = PAINT - i;
            break;
        }
    bench_mark();
    const uint32_t report[7] = {10000, frames, pictures, tvs, used, heap_used, late * 100};
    for (int i = 0; i < 7; i++) {
        spin(report[i]);
        bench_mark();
    }
#else
    printf("%u Atari frames, %u pictures in %u TV frames, %u late\n", (unsigned)frames, (unsigned)pictures, (unsigned)tvs, (unsigned)late);
#endif
    for (;;) bench_mark();
}

#ifndef BENCH_HOST
extern uint32_t __stack_top;
void __attribute__((naked, noreturn)) _start(void) {
    __asm volatile("ldr sp, =__stack_top\n bl main\n b .");
}
#endif
