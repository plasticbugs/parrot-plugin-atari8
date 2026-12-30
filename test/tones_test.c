// SPDX-License-Identifier: GPL-3.0-only
// test/tones_test.c: the pitch src/a8sound.c gives POKEY's distortions $C0,
// $20 and $60, for every AUDF, against the pattern itself: the 4- and 5-bit
// counters run a clock at a time, and the channel's output is followed till
// it repeats.
#include <math.h>
#include <stdio.h>
#include "../src/a8sound.c"

// the noise counters: an n-bit shift register that taps two bits. POKEY's
// shift in XNOR, so they're the other way up: 15 ones of 31, 7 of 15
static int noise(int bits, int tap, unsigned char *out) {
    unsigned r = 1;
    const int len = (1 << bits) - 1;
    for (int i = 0; i < len; i++) {
        out[i] = !(r & 1);
        r = r >> 1 | ((r ^ r >> tap) & 1) << (bits - 1);
    }
    return len;
}

// the ticks from one start of the pattern to the next; 1: the output never changes
static int pattern(const unsigned char *poly, int len, unsigned clocks, int flips) {
    unsigned char o[400];
    int q = 0;
    unsigned long t = 0;
    for (int i = 0; i < 400; i++, t += clocks) {
        const int b = poly[t % (unsigned)len];
        if (flips) q ^= b;
        else q = b;
        o[i] = (unsigned char)q;
    }
    for (int p = 1; p < 200; p++) {
        int i = 100;
        while (i < 400 - p && o[i] == o[i + p]) i++;
        if (i == 400 - p) return p;
    }
    return 0;
}

int main(void) {
    unsigned char p4[15], p5[31], out[A8SND_MAX];
    noise(4, 1, p4), noise(5, 2, p5);
    int bad = 0, n = 0;
    for (int ctl = 0; ctl < 2; ctl++)
        for (int f = 0; f < 256; f++)
            for (int d = 0; d < 3; d++) {
                const unsigned clocks = (ctl ? 114u : 28u) * (unsigned)(f + 1);
                const uint8_t audc = d == 0 ? 0xC8 : d == 1 ? 0x28 : 0x68;
                const uint8_t audf[4] = {(uint8_t)f}, c[4] = {audc};
                const int p = d ? pattern(p5, 31, clocks, 1) : pattern(p4, 15, clocks, 0);
                double hz = 1789772.5 / clocks / p;
                if (d && p > 2) hz *= 5;                    // its loudest part
                while (hz < 110) hz *= 2;
                a8snd_init();
                a8snd_psg(audf, c, (uint8_t)ctl, out);
                const int per = (out[0] & 15) | (out[1] & 63) << 4, on = out[2] != 0x9F;
                const double got = 3579545.0 / 32 / per;
                // (the 5-bit counter always at 0 is silent and at 1 a pure tone, by its phase: a tone here)
                const int want_on = d ? 1 : p > 1;
                if (hz > 15000) continue;
                n++;
                if (d && p == 1) continue;
                if (on != want_on || (on && fabs(log2(got / hz)) > 0.05 + 0.6 / per)) {
                    if (bad++ < 5) printf("AUDCTL %d AUDF %d AUDC %02X: %.0f Hz, not %.0f\n", ctl, f, audc, on ? got : 0, hz);
                }
            }
    if (bad) printf("tones: FAIL, %d of %d wrong\n", bad, n);
    else printf("tones: %d pitches right\n", n);
    return bad != 0;
}
