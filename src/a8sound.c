// SPDX-License-Identifier: GPL-3.0-only
// a8sound.c: POKEY's sound on the console's SN76489, worked out once a
// frame from POKEY's registers.
//
// POKEY has four channels. Each counts down from AUDF at 64 kHz, 15 kHz or
// 1.79 MHz (AUDCTL), and pairs can be joined into 16-bit counters. AUDC
// gives each a volume (0-15) and a distortion: a pure square wave, or the
// counter's ticks sampled from a 4-, 5-, 9- or 17-bit noise counter. The
// SN76489 has three square waves and a noise voice.
//
// - Pure tones (AUDC $A0 and $E0) are square waves at clock / 2N.
// - Distortion $C0 (the 4-bit counter, the Atari's "buzzy" bass): the
//   counter runs at 1.79 MHz whatever the channel does, so a tick takes the
//   bit so many clocks on. The pattern repeats every 15 ticks, but every 5
//   when the clocks between two ticks divide by 3, every 3 when they divide
//   by 5, and it's silent when they divide by both. Games' bass lines use
//   all three, so it has to be the right one (M.U.L.E.'s was 3 or 5 times
//   too low before 0.2.8, then folded up by octaves to a wrong note).
// - $20 / $60 (the 5-bit counter) repeat every 62 ticks. Most of what's
//   heard is the 5th part of that, so it's the square wave's pitch. When the
//   clocks divide by 31 it's a pure tone.
// - The rest ($00, $40, $80: the 17- or 9-bit counter) are noise: the
//   loudest one goes to the noise voice, its rate from the counter's.
// - The three loudest tones get the three square waves. A channel keeps its
//   voice while it plays, so a note doesn't jump from voice to voice.
// - A note below the SN76489's lowest (about 110 Hz) goes up an octave
//   until it fits; one above 15 kHz (a channel parked at AUDF 0) is silent.
// - Volume-only mode (AUDC bit 4: samples, speech) can't be played this way
//   and is silent.
// - POKEY's volume is linear and the SN76489's in 2 dB steps; the SN76489
//   plays it 2 dB louder (ATT below).
//
// Every list carries the whole chip, as the kit says: a byte the console
// misreads is put right by the next list.
#include "a8sound.h"
#include <string.h>

#define CPU_HZ   1789772.5f     // the NTSC Atari's clock (floats: the M33 has no double unit)
#define PSG_HZ   3579545.0f     // the console's sound chip

// 20 log10(15 / v) / 2, rounded, less one step: POKEY's linear volume as
// attenuation, 2 dB up. Atari games play at lower volumes than ColecoVision
// ones (POKEY mixes four channels), and tools/loudness.sh put them 2 to 4 dB
// under the console's cartridges without it.
static const uint8_t ATT[16] = {15, 11, 8, 6, 5, 4, 3, 2, 2, 1, 1, 0, 0, 0, 0, 0};

enum { K_OFF, K_TONE, K_NOISE };

typedef struct {
    int kind;
    float hz;       // the tone's pitch, or the noise counter's tick rate
    int vol;        // 0-15
} chan_t;

static int8_t voice_of[4];      // the SN76489 voice each POKEY channel has (-1: none)
static int16_t noise_ctl = -1;   // the noise register last sent

void a8snd_init(void) {
    memset(voice_of, -1, sizeof voice_of);
    noise_ctl = -1;
}

// channel c's counter: the Atari's clocks from one tick to the next
static unsigned tick_clocks(const uint8_t *f, uint8_t ctl, int c) {
    const unsigned base = ctl & 0x01 ? 114 : 28;
    const bool fast = (c == 0 && (ctl & 0x40)) || (c == 2 && (ctl & 0x20));
    const bool high16 = (c == 1 && (ctl & 0x10)) || (c == 3 && (ctl & 0x08));
    if (high16) {               // the pair's 16-bit counter, clocked as its low channel
        const int lo = c - 1;
        const unsigned n = (unsigned)f[c] << 8 | f[lo];
        const bool lofast = (lo == 0 && (ctl & 0x40)) || (lo == 2 && (ctl & 0x20));
        return lofast ? n + 7 : base * (n + 1);
    }
    return fast ? f[c] + 4u : base * (f[c] + 1u);
}

static void read_channels(const uint8_t *audf, const uint8_t *audc, uint8_t audctl, chan_t ch[4]) {
    for (int c = 0; c < 4; c++) {
        chan_t *k = &ch[c];
        k->kind = K_OFF;
        k->vol = audc[c] & 15;
        // the low half of a 16-bit pair is only the counter
        const bool low16 = (c == 0 && (audctl & 0x10)) || (c == 2 && (audctl & 0x08));
        if (low16 || !k->vol || (audc[c] & 0x10)) continue;
        const unsigned clocks = tick_clocks(audf, audctl, c);
        const float t = CPU_HZ / (float)clocks;
        switch (audc[c] >> 5) {
        case 5: case 7:                 // pure tone
            k->kind = K_TONE;
            k->hz = t / 2;
            break;
        case 6: {                       // the 4-bit counter: 15 ticks, or 5 or 3 of them
            const float ticks = (clocks % 3 ? 3 : 1) * (clocks % 5 ? 5 : 1);
            if (ticks == 1) break;      // always the same bit: no sound
            k->kind = K_TONE;
            k->hz = t / ticks;
            break;
        }
        case 1: case 3:                 // the 5-bit counter: 62 ticks, the loudest part 5 times that
            k->kind = K_TONE;
            k->hz = clocks % 31 ? t * 5 / 62 : t / 2;
            break;
        case 4:                         // the 9-bit counter (AUDCTL bit 7) is a low buzz, the 17-bit noise
            if (audctl & 0x80) {
                k->kind = K_TONE;
                k->hz = t / 511 * 8;    // its pattern is too long to hear as a note: an octave or so of buzz
            } else {
                k->kind = K_NOISE;
                k->hz = t;
            }
            break;
        default:                        // 0 and 2: the 5-bit counter with the 17- or 4-bit one
            k->kind = K_NOISE;
            k->hz = t;
            break;
        }
        if (k->kind == K_TONE && k->hz > 15000) k->kind = K_OFF;
    }
}

static uint16_t period(float hz) {
    while (hz < 110.0f) hz *= 2;                    // below the PSG's lowest: up an octave
    float n = PSG_HZ / 32 / hz + 0.5005f;           // (a half goes up, however the floats round)
    if (n < 1) n = 1;
    if (n > 1023) n = 1023;
    return (uint16_t)n;
}

int a8snd_psg(const uint8_t *audf, const uint8_t *audc, uint8_t audctl, uint8_t out[A8SND_MAX]) {
    chan_t ch[4];
    read_channels(audf, audc, audctl, ch);

    // voices: channels that still play keep theirs, then the loudest get the rest
    int8_t owner[3] = {-1, -1, -1};
    for (int c = 0; c < 4; c++) {
        if (voice_of[c] >= 0 && ch[c].kind == K_TONE) owner[voice_of[c]] = (int8_t)c;
        else voice_of[c] = -1;
    }
    for (;;) {
        int best = -1;
        for (int c = 0; c < 4; c++)
            if (ch[c].kind == K_TONE && voice_of[c] < 0 && (best < 0 || ch[c].vol > ch[best].vol)) best = c;
        if (best < 0) break;
        int v = 0;
        while (v < 3 && owner[v] >= 0) v++;
        if (v == 3) {                               // all taken: it takes a quieter one's
            int q = -1;
            for (int u = 0; u < 3; u++)
                if (ch[owner[u]].vol < ch[best].vol && (q < 0 || ch[owner[u]].vol < ch[owner[q]].vol)) q = u;
            if (q < 0) break;
            voice_of[owner[q]] = -1;
            v = q;
        }
        owner[v] = (int8_t)best;
        voice_of[best] = (int8_t)v;
    }

    // the loudest noise
    int noisy = -1;
    for (int c = 0; c < 4; c++)
        if (ch[c].kind == K_NOISE && (noisy < 0 || ch[c].vol > ch[noisy].vol)) noisy = c;

    // the PSG's noise shifts at 3579545 / 512, 1024 or 2048 (6991, 3496, 1748 Hz),
    // or with voice 2's tone: that one for a slow counter when voice 2 is free
    int ctl = -1, v2_for_noise = 0;
    uint16_t v2_period = 0;
    if (noisy >= 0) {
        const float t = ch[noisy].hz;
        if (t >= 5000) ctl = 0xE4;
        else if (t >= 2500) ctl = 0xE5;
        else if (t >= 1250 || owner[2] >= 0) ctl = 0xE6;
        else {
            ctl = 0xE7;
            v2_for_noise = 1;
            float n = PSG_HZ / 32 / (t > 30 ? t : 30) + 0.5f;     // a shift each of voice 2's periods
            v2_period = (uint16_t)(n > 1023 ? 1023 : n < 1 ? 1 : n);
        }
    }

    int n = 0;
    for (int v = 0; v < 3; v++) {
        uint16_t p = 1;
        uint8_t att = 15;
        if (owner[v] >= 0) {
            p = period(ch[owner[v]].hz);
            att = ATT[ch[owner[v]].vol];
        } else if (v == 2 && v2_for_noise) {
            p = v2_period;                          // silent: it only clocks the noise
        }
        out[n++] = (uint8_t)(0x80 | v << 5 | (p & 15));
        out[n++] = (uint8_t)((p >> 4) & 0x3F);
        out[n++] = (uint8_t)(0x90 | v << 5 | att);
    }
    // the noise's kind and rate only when they change: writing them restarts it
    if (ctl >= 0 && ctl != noise_ctl) {
        out[n++] = (uint8_t)ctl;
        noise_ctl = (int16_t)ctl;
    }
    out[n++] = (uint8_t)(0xF0 | (noisy >= 0 ? ATT[ch[noisy].vol] : 15));
    return n;
}
