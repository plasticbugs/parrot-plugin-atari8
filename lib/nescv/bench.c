// SPDX-License-Identifier: LGPL-2.1
// lib/nescv/bench.c -- what nescv's lists cost the cart, for tools/armcount
// (README.md has the commands). A picture of 64 made-up tiles in two
// colours a row, scrolling a pixel a list, offered whenever the encoder
// wants one; each list nescv_tv_frame()'s, or with -DBENCH_PCM (and
// -DNESCV_PCM) nescv_pcm_list()'s with a tone through lib/arcade's DAC.
// The lists alone are timed with the bench's clock, and those that start
// no picture apart (a picture's start, its cells looked up, is the same
// either way): --print work_us_sum, work_us_max, work_count, pictures.
#include <stdint.h>
#include <string.h>
#include "benchclock.h"
#include "nescv/nescv.h"
#ifdef BENCH_PCM
#include "arcade/arcdac.h"
static arc_dac_t dac;
#endif
uint8_t bench_data[4];
uint32_t list_us_sum, list_us_max, list_count, pictures;     // the lists alone (--print)
uint32_t work_us_sum, work_us_max, work_count;                // those that start no picture
static nescv_t enc;
static uint8_t list[NESCV_LIST_MAX], band[8][256 + 8], tiles[64][8][8], map[24][40];
static uint32_t frame, rng = 1;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
void __attribute__((noinline)) bench_mark(void) { __asm volatile("" ::: "memory"); }
int main(void) {
    bench_load(bench_data, sizeof bench_data);
    for (int t = 0; t < 64; t++)
        for (int y = 0; y < 8; y++) {
            const uint32_t bits = rnd();
            const uint8_t a = (uint8_t)(1 + rnd() % 15), b = (uint8_t)(1 + rnd() % 15);
            for (int x = 0; x < 8; x++) tiles[t][y][x] = bits >> x & 1 ? a : b;
        }
    for (int r = 0; r < 24; r++)
        for (int c = 0; c < 40; c++) map[r][c] = (uint8_t)(rnd() % 64);
    nescv_init(&enc);
#ifdef BENCH_PCM
    arc_dac_init(&dac);
#endif
    uint64_t index = 0;
    for (;;) {
        frame++;
        if (nescv_wants_picture(&enc)) {
            const int sx = (int)(frame % 64);
            for (int r = 0; r < NESCV_ROWS; r++) {
                for (int y = 0; y < 8; y++)
                    for (int x = 0; x < 256; x++) {
                        const int X = x + sx;
                        band[y][x] = tiles[map[r][(X >> 3) % 40]][y][X & 7];
                    }
                nescv_band(&enc, r, &band[0][0], 256 + 8, NULL);
            }
            nescv_band_done(&enc, ++index, 1);
            pictures++;
        }
        const uint64_t before = enc.target_index;
        const uint32_t t0 = bench_us();
#ifdef BENCH_PCM
        int16_t s[ARC_PCM_N];
        for (int k = 0; k < ARC_PCM_N; k++) {
            const int ph = (int)((frame * ARC_PCM_N + (uint32_t)k) * 37 & 255);
            s[k] = (int16_t)((ph < 128 ? ph : 255 - ph) * 256 - 16384);
        }
        (void)nescv_pcm_list(&enc, arc_dac_samples(&dac, s, ARC_PCM_N), list);
#else
        static const uint8_t psg[4] = {0x9F, 0xBF, 0xDF, 0xFF};
        (void)nescv_tv_frame(&enc, psg, 4, list);
#endif
        const uint32_t us = bench_us() - t0;
        if (frame > 20) {
            list_us_sum += us;
            list_count++;
            if (us > list_us_max) list_us_max = us;
            if (enc.target_index == before) {      // (no picture started in it)
                work_us_sum += us;
                work_count++;
                if (us > work_us_max) work_us_max = us;
            }
        }
        bench_mark();
    }
}
extern uint32_t __stack_top;
void __attribute__((naked, noreturn)) _start(void) { __asm volatile("ldr sp, =__stack_top\n bl main\n b ."); }
void *_sbrk(int n) { (void)n; return (void *)-1; }
