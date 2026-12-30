// SPDX-License-Identifier: GPL-3.0-only
// test/pcm_test.c: src/a8pcm.c's samples against MAME's POKEY (lib/pokey).
//
//   pcm_test                    a set of made-up sounds, each against lib/pokey
//   pcm_test LOG [OUT]          a log of a game's writes ("cycle register
//                               value" a line; 31 is the console speaker)
//
// Both get the same writes at the same cycles. lib/pokey's four volumes, a
// clock at a time, go through a8pcm.c's own curve, steps and low pass, so
// what's compared is POKEY: every edge. The difference is in dB under the
// sound (higher is better). With OUT: OUT-ref.wav (lib/pokey at 48 kHz)
// and OUT-pcm.wav (the samples as the console's DAC holds them).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../lib/pokey/pokey.c"
#undef CB
#undef POLY9
#undef POLY4
static uint32_t the_clock;
int Atari800_machine_type;
// (atari800's pokey.h has six of lib/pokey's names)
#define POKEY_AUDCTL a8_audctl
#define POKEY_KBCODE a8_kbcode
#define POKEY_IRQST a8_irqst
#define POKEY_IRQEN a8_irqen
#define POKEY_SKSTAT a8_skstat
#define POKEY_SKCTL a8_skctl
#include "config.h"
#undef fopen
#undef fclose
#include "antic.h"
#undef ANTIC_CPU_CLOCK
#define ANTIC_CPU_CLOCK the_clock
#undef POKEY_POLY9
#define GAIN 6.0f
#define GAIN_MIN GAIN
#define GAIN_MAX GAIN
#include "../src/a8pcm.c"
#include "../lib/arcade/arcdac.h"

UBYTE POKEY_poly9_lookup[POKEY_POLY9_SIZE];
static UBYTE p17[16385];
#undef POKEY_poly17_lookup
UBYTE *POKEY_poly17_lookup = p17;

typedef struct { uint32_t t; int reg, val; } wr_t;

// ---- the reference --------------------------------------------------------------------
static pokey_t pk;
static uint32_t raw, spk, ref_from;
static double *cur;                 // the level at each step
static uint32_t ref_steps;
static double racc;
static float *hi;                   // 48 kHz-ish: the average over 37 cycles
static uint32_t hi_n;
#define HI 37
static double curve(uint32_t v16) {
    const uint32_t a = a8pcm_mix[v16 / 16], b = a8pcm_mix[v16 / 16 + 1];
    return a + (double)(b - a) * (v16 % 16) / 16;
}
static uint32_t vsum(uint32_t r) { return (r & 15) + (r >> 4 & 15) + (r >> 8 & 15) + (r >> 12 & 15); }
static void ref_out(pokey_t *p, uint32_t r) { (void)p; raw = r; }

static void reference(const wr_t *w, int n, uint32_t end) {
    memset(&pk, 0, sizeof pk);
    pk.out = ref_out;
    pokey_init(&pk);
    pk.out = ref_out;
    pk.exact = true;
    pokey_reset(&pk);
    for (int i = 0; i < 4; i++) pk.ch[i].audc = 0;
    raw = spk = 0;
    ref_steps = hi_n = 0;
    racc = 0;
    double hacc = 0;
    int i = 0, hk = 0;
    double q = 0;
    for (uint32_t t = 0; t < end; t++) {
        while (i < n && w[i].t <= t) {
            if (w[i].reg == 31) spk = w[i].val & 8 ? 0 : SPEAKER_VOL * 16;
            else if (w[i].reg < 10 || w[i].reg == 15) pokey_write_now(&pk, (unsigned)w[i].reg, (uint8_t)w[i].val);
            i++;
        }
        pokey_run(&pk, 1);
        const double l = curve(vsum(raw) * 16 + spk);
        // cycle t to t + 1, over the steps
        double left = 1;
        while (q + left * 4096 >= STEP) {
            const double part = (STEP - q) / 4096;
            racc += l * part;
            cur[ref_steps++] = racc * 4096 / STEP;
            racc = 0;
            left -= part;
            q = 0;
        }
        racc += l * left;
        q += left * 4096;
        hacc += l;
        if (++hk == HI) hi[hi_n++] = (float)(hacc / HI), hacc = 0, hk = 0;
    }
}

static void wav(const char *fn, const float *s, uint32_t n, int rate, double scale) {
    FILE *f = fopen(fn, "wb");
    uint32_t h[11] = {0x46464952, 36 + n * 2, 0x45564157, 0x20746d66, 16, 0x10001, (uint32_t)rate, (uint32_t)rate * 2,
                      0x100002, 0x61746164, n * 2};
    fwrite(h, 4, 11, f);
    double d = s[0];
    for (uint32_t i = 0; i < n; i++) {
        d += (s[i] - d) * 2 * 3.14159265 * 16 / rate;
        double v = (s[i] - d) * scale;
        int16_t x = (int16_t)(v > 32767 ? 32767 : v < -32767 ? -32767 : v);
        fwrite(&x, 2, 1, f);
    }
    fclose(f);
}

// the same writes through both: how far under the sound the difference is
static double run(const wr_t *w, int n, uint32_t end, const char *out, double *lev) {
    const uint32_t lists = (uint32_t)((uint64_t)end * 4096 / STEP / A8PCM_STEPS);
    cur = calloc(lists * A8PCM_STEPS + 4096, sizeof *cur);
    hi = calloc(end / HI + 16, sizeof *hi);
    float *held = calloc((size_t)lists * ARC_PCM_N * 8, sizeof *held);
    reference(w, n, end);
    // a8pcm.c, from power on
    memset(audf, 0, 4), memset(audc, 0, 4), audctl = skctl = speaker = 0;
    memset(ch, 0, sizeof ch);
    on = false;
    the_clock = 0;
    t0 = 0;
    a8pcm_on(true, 0);
    for (int j = 0; j < 4; j++) ch[j].next = 256 * 28;      // lib/pokey's counters start at 0
    static arc_dac_t dac;
    arc_dac_init(&dac);
    int i = 0;
    double sig = 0, err = 0, s1 = 0, e1 = 0, d = cur[0];
    uint32_t k0 = 0, hn = 0;
    for (uint32_t l = 0; l < lists; l++) {
        const uint32_t to = (uint32_t)(((uint64_t)(l + 1) * A8PCM_STEPS * STEP >> 12) + 2);
        for (; i < n && w[i].t < to; i++) {
            the_clock = w[i].t;
            A8_SoundWrite(w[i].reg, w[i].val);
        }
        the_clock = to;
        a8pcm_run(to);
        while (a8pcm_have() >= A8PCM_STEPS) {
            int16_t s[ARC_PCM_N];
            a8pcm_list(s);
            for (int k = 0; k < ARC_PCM_N; k++, k0++) {
                double a = 0;
                for (int j = 0; j < 64; j++) {
                    const int at = (int)(4 * (k0 + 1)) - 64 + j;
                    a += (at < 0 ? cur[0] : cur[at]) * a8pcm_fir[j < 32 ? j : 63 - j] / 32768;
                }
                d += (a - d) * DC;
                double r = (a - d) * GAIN;
                r = r > 32767 ? 32767 : r < -32768 ? -32768 : r;
                if (getenv("EACH") && k0 % 5913 == 0) printf("%4u s: %.1f dB, %.0f\n", k0 / 5913, 10 * log10(s1 / (e1 + 1e-9)), sqrt(s1 / 5913)), s1 = e1 = 0;
                s1 += r * r, e1 += (r - s[k]) * (r - s[k]);
                sig += r * r;
                err += (r - s[k]) * (r - s[k]);
                const float v = arc_dac_want(&dac, s[k]);
                for (int j = 0; j < 8; j++) held[hn++] = v;
            }
        }
    }
    if (out) {
        char p[600];
        snprintf(p, sizeof p, "%s-ref.wav", out);
        wav(p, hi, hi_n, (int)(1789772.5 / HI + .5), GAIN);
        snprintf(p, sizeof p, "%s-pcm.wav", out);
        // (64 to a level, as the samples have it)
        wav(p, held, hn, (int)(8 * 3579545.0 * ARC_PCM_N / ARC_PCM_PERIOD_T + .5), 64 * 511 / dac.top);
    }
    if (lev) *lev = sqrt(sig / (k0 ? k0 : 1));
    free(cur), free(hi), free(held);
    return sig < 1 ? (err < k0 * 4096. ? 99 : 0) : 10 * log10(sig / (err + 1e-9));
}

int main(int c, char **v) {
    pokey_init(&pk);                // (its polynomials)
    for (int i = 0; i < 511; i++) POKEY_poly9_lookup[i] = (UBYTE)s_poly9[i];
    uint32_t l17 = s_l17_first;
    for (int i = 0; i < 131071; i++, l17 = l17_step(l17)) p17[i >> 3] |= (UBYTE)((l17 & 1) << (i & 7));
    int bad = 0;
    for (int i = 0; i < 15; i++) bad += (s_poly4[i] & 1) != poly4[i];
    for (int i = 0; i < 31; i++) bad += (s_poly5[i] & 1) != poly5[i];
    if (bad) return printf("FAIL: the 4- and 5-bit noises\n"), 1;
    static wr_t w[2000000];
    int n = 0;
    if (c > 1) {
        FILE *f = fopen(v[1], "r");
        if (!f) return 2;
        long long t, first = -1;
        int r, b;
        while (n < 2000000 && fscanf(f, "%lld %d %d", &t, &r, &b) == 3) {
            if (first < 0) first = t;
            w[n++] = (wr_t){(uint32_t)(t - first) + 10, r, b};
        }
        fclose(f);
        double lev;
        const double db = run(w, n, w[n - 1].t + 60000, c > 2 ? v[2] : NULL, &lev);
        printf("%s: %.1f dB under, level %.0f, %.0f s\n", v[1], db, lev, w[n - 1].t / 1789772.5);
        return 0;
    }
    // The made-up sounds: AUDF and AUDC of the four, AUDCTL, SKCTL, and the least dB
    static const struct { const char *name; uint8_t r[9], sk; int db; } T[] = {
        {"a pure tone",                {60, 0xA8}, 3, 30},
        {"four pure tones, loud",      {60, 0xAF, 75, 0xAF, 91, 0xAF, 121, 0xAF}, 3, 28},
        {"$C0, 15 ticks long",         {71, 0xC8}, 3, 25},
        {"$C0, 5 ticks long",          {146, 0xC8}, 3, 25},
        {"$C0, 3 ticks long",          {99, 0xCA}, 3, 25},
        {"$20, the 5-bit noise",       {40, 0x28}, 3, 25},
        {"$40, 5-bit and 4-bit",       {30, 0x48}, 3, 25},
        {"$00, 5-bit and 17-bit",      {30, 0x08}, 3, 25},
        {"$80, white noise, low",      {120, 0x88}, 3, 25},
        {"$80, white noise, higher",   {8, 0x88}, 3, 18},
        {"$80 with the 9-bit noise",   {30, 0x88, 0, 0, 0, 0, 0, 0, 0x80}, 3, 25},
        {"16-bit bass at 1.79 MHz",    {0x34, 0, 0x42, 0xA8, 0, 0, 0, 0, 0x50}, 3, 30},
        {"16-bit, both channels heard", {0x34, 0xA4, 0x12, 0xA8, 0, 0, 0, 0, 0x50}, 3, 25},
        {"3 and 4 joined, 64 kHz",     {0, 0, 0, 0, 0x80, 0, 1, 0xA9, 0x08}, 3, 40},
        {"channel 1 at 1.79 MHz",      {250, 0xA8, 0, 0, 0, 0, 0, 0, 0x40}, 3, 15},
        {"15 kHz clock",               {20, 0xA8, 33, 0xC8, 0, 0, 0, 0, 0x01}, 3, 25},
        {"filter on 1 by 3",           {60, 0xA8, 0, 0, 61, 0, 0, 0, 0x04}, 3, 22},
        {"filter on 1, 3 heard",       {60, 0xA8, 0, 0, 61, 0xA8, 0, 0, 0x04}, 3, 25},
        {"both filters",               {60, 0xA8, 90, 0xC6, 61, 0, 100, 0, 0x06}, 3, 22},
        {"filter, 1.79 MHz clocks",    {255, 0xAA, 0, 0, 254, 0, 0, 0, 0x64}, 3, 15},
        {"two-tone",                   {90, 0xA8, 140, 0xA8}, 0x0B, 25},
        {"3 and 4 held",               {60, 0xA8, 0, 0, 80, 0xA8, 80, 0xA8}, 0x13, 30},
    };
    int fails = 0;
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) {
        n = 0;
        w[n++] = (wr_t){100, 15, 0};
        w[n++] = (wr_t){1000, 15, T[i].sk};
        for (int r = 0; r < 9; r++) w[n++] = (wr_t){(uint32_t)(1100 + 13 * r), r, T[i].r[r]};
        w[n++] = (wr_t){1300, 9, 0};
        // later: another note, a volume, silence, and again
        w[n++] = (wr_t){600000, 0, (uint8_t)(T[i].r[0] + 3)};
        w[n++] = (wr_t){620011, 1, T[i].r[1] ? T[i].r[1] ^ 2 : 0};
        w[n++] = (wr_t){900003, 1, 0};
        w[n++] = (wr_t){1000007, 1, T[i].r[1]};
        w[n++] = (wr_t){1200000, 9, 0};
        const double db = run(w, n, 1800000, NULL, NULL);
        const bool ok = db >= T[i].db;
        printf("%-4s %-30s %5.1f dB\n", ok ? "ok" : "FAIL", T[i].name, db);
        fails += !ok;
    }
    // speech: a channel's volume written 5,000 times a second, a sine
    n = 0;
    w[n++] = (wr_t){1000, 15, 3};
    for (int i = 0; i < 5000; i++)
        w[n++] = (wr_t){(uint32_t)(2000 + i * 358), 1, 0x10 | (int)lround(7.5 + 7 * sin(i * 0.35))};
    double db = run(w, n, 1800000, NULL, NULL);
    printf("%-4s %-30s %5.1f dB\n", db > 40 ? "ok" : "FAIL", "volume only", db);
    fails += db <= 40;
    n = 0;
    w[n++] = (wr_t){1000, 15, 3};
    for (int i = 0; i < 1000; i++) w[n++] = (wr_t){(uint32_t)(2000 + i * 1700), 31, i & 1 ? 0 : 8};
    db = run(w, n, 1700000, NULL, NULL);
    printf("%-4s %-30s %5.1f dB\n", db > 35 ? "ok" : "FAIL", "the console speaker", db);
    fails += db <= 35;
    // turned on in the middle of a sound, the registers known already
    puts(fails ? "pcm: FAILED" : "pcm: all as lib/pokey");
    return fails != 0;
}
