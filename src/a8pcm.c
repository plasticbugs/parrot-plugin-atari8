// SPDX-License-Identifier: GPL-3.0-only
// a8pcm.c: POKEY's sound made into samples, for the console's sound chip
// used as a DAC (lib/arcade's arcdac), 100 a list.
//
// The core hands over each write to POKEY's sound registers and to the
// console speaker as the 6502 makes it (A8_SoundWrite), with the Atari's
// cycle. POKEY is run up to that cycle first, so a change is heard when it
// was made, inside a frame too: speech and drums played by writing a
// channel's volume thousands of times a second come out whole.
//
// POKEY here goes from event to event, not a cycle at a time. A channel's
// event is its counter running out. What's done then, to the cycle:
//
//   clocks       64 kHz, 15 kHz or 1.79 MHz, and two channels joined into
//                one 16-bit counter
//   output       a square, or a bit of the 4-, 5-, 9- or 17-bit noise at
//                that cycle, as AUDC says
//   filters      channel 3's event keeps channel 1's output, 4's keeps 2's,
//                and the channel is heard while its output differs
//   volume only  the channel's volume is the level, whatever its counter does
//   SKCTL        POKEY held still (bits 0 and 1), channels 3 and 4 stopped
//                (bit 4), and the two-tone mode (bit 3)
//
// Channels nobody hears (volume 0) have no events unless another needs them.
//
// The four volumes are added, and POKEY's own curve (a8pcm_mix) makes the
// sum a level: it isn't linear when it's loud. The level's average over each
// step (4 to a sample, 23,650 a second, 75.7 cycles each) goes into `line`,
// and a low pass takes the steps to the DAC's rate. So what is above half
// that rate (2,957 Hz) is mostly gone instead of folded down as false notes:
// - a pure tone above 3.3 kHz is its average, with no events at all;
// - noise clocked faster than NOISE_MIN is worked out at a slower clock, and
//   as much quieter as keeps it as loud below 3 kHz.
//
// The behaviour is as MAME's POKEY has it (lib/pokey, BSD-3-Clause, by Brad
// Oliver, Eric Smith and Juergen Buchmueller), which the tests compare this
// with. The code and the tables (tools/a8pcm) are this plugin's.
#include "a8pcm.h"

#include <math.h>
#include <string.h>

#include "config.h"
#include "antic.h"
#include "atari.h"
#include "pokey.h"

#include "a8pcmtab.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#define PCM_HOT __attribute__((section(".time_critical.a8pcm")))
#else
#define PCM_HOT
#endif
#if defined(__ARM_FEATURE_DSP) && __ARM_FEATURE_DSP
static inline int32_t smlad(uint32_t x, uint32_t y, int32_t a) {    // two 16-bit products added to a
    int32_t r;
    __asm("smlad %0, %1, %2, %3" : "=r"(r) : "r"(x), "r"(y), "r"(a));
    return r;
}
static inline uint32_t swap16(uint32_t x) { return x >> 16 | x << 16; }
#endif

// ---- the registers ----------------------------------------------------------------
static uint8_t audf[4], audc[4], audctl, skctl, speaker;
#define JOIN12 0x10
#define JOIN34 0x08
#define FAST1  0x40
#define FAST3  0x20
#define FILT1  0x04
#define FILT2  0x02

// ---- the channels -------------------------------------------------------------------
#define SPEAKER_VOL 4                   // the console speaker, next to a channel's 15
#define UNIT 16                         // a volume's parts, for the noise worked out slower
#define TONE_MIN  271                   // a pure tone's shortest half wave (3.3 kHz)
#define NOISE_MIN 24                    // the shortest time between a noise's bits
typedef struct {
    uint32_t next;                      // the cycle its counter runs out
    uint32_t per;                       // and how often it does
    uint8_t out, held;                  // its output, and what the filter keeps (1 without one)
    uint8_t kind;                       // KIND_*
    uint16_t on, off;                   // its level with out ^ held set and not
} chan_t;
enum { KIND_PURE, KIND_P4, KIND_P9, KIND_P17, KIND_GATED = 4 };     // GATED: only when the 5-bit noise says
static chan_t ch[4];
static uint8_t live;                    // the channels with events, a bit each
static bool on;                         // samples are wanted
static uint32_t now;                    // POKEY has got to here
static uint32_t t0;                     // when its clocks and noises started, or were stopped (SKCTL)

static const uint8_t poly4[15] = {1, 1, 1, 0, 1, 1, 0, 0, 1, 0, 1, 0, 0, 0, 0};
static const uint8_t poly5[31] = {1, 1, 1, 0, 0, 1, 0, 0, 0, 1, 0, 1, 0, 1, 1, 1,
                                  1, 0, 1, 1, 0, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0};

// ---- the steps ------------------------------------------------------------------------
#define TAPS 64
#define ROOM (2 * A8PCM_STEPS + 16)     // steps waiting at most: a list's, and a frame's
#define Q 12                            // a cycle's parts
// a step in 1/4096ths of a cycle (the Atari's clock is half the console's)
#define STEP ((uint32_t)(((uint64_t)ARC_PCM_PERIOD_T << (Q - 1)) / A8PCM_STEPS))
static int16_t line[TAPS + ROOM] __attribute__((aligned(4)));
static int steps;                       // in line, after the TAPS
static uint32_t level;                  // now, 0 to 4095
static uint32_t acc, at_q, end_q;       // the step under way: its sum, how far it is, its end
static bool moved;                      // the level has changed

static void PCM_HOT fill(uint32_t t) {
    const uint32_t tq = t << Q;
    while ((int32_t)(tq - end_q) >= 0) {
        acc += level * (end_q - at_q);
        if (steps < ROOM) line[TAPS + steps++] = (int16_t)((uint64_t)acc * (uint32_t)(4294967296.0 / STEP * 4) >> 32);
        acc = 0;
        at_q = end_q;
        end_q += STEP;
    }
    acc += level * (tq - at_q);
    at_q = tq;
}

static inline uint32_t ch_level(const chan_t *c) { return c->out ^ c->held ? c->on : c->off; }
static inline void set_level(uint32_t t) {
    const uint32_t v = ch_level(&ch[0]) + ch_level(&ch[1]) + ch_level(&ch[2]) + ch_level(&ch[3]) + speaker;
    const uint32_t a = a8pcm_mix[v / UNIT], b = a8pcm_mix[v / UNIT + 1];
    const uint32_t l = a + (b - a) * (v % UNIT) / UNIT;
    if (l == level) return;
    fill(t);
    level = l;
    moved = true;
}

// channel c's counter runs out at cycle t
static inline void output(int c, uint32_t t) {
    chan_t *const k = &ch[c];
    const uint32_t n = t - t0;
    if ((k->kind & KIND_GATED) && !poly5[n % 31]) return;
    switch (k->kind & 3) {
    case KIND_PURE: k->out ^= 1; break;
    case KIND_P4: k->out = poly4[n % 15]; break;
    case KIND_P9: k->out = POKEY_poly9_lookup[n % 511] & 1; break;
    default: {
        const uint32_t i = n % 131071;
        k->out = POKEY_poly17_lookup[i >> 3] >> (i & 7) & 1;
        break;
    }
    }
}

// a counter's first end after cycle t, when it starts there: n + 1 ticks of its clock
static uint32_t slow_end(uint32_t t, uint32_t n) {
    const uint32_t div = audctl & 1 ? 114 : 28;
    const uint32_t gone = (t - t0) % div;       // (its ticks are the clock's, whenever it starts)
    return t - gone + (n + 1) * div;
}
static uint32_t start(int c, uint32_t t) {
    const bool fast = c == 0 ? audctl & FAST1 : c == 2 && (audctl & FAST3);
    const bool join = audctl & (c < 2 ? JOIN12 : JOIN34);
    if (c & 1 && join) {                        // the pair, by its low channel's clock
        const uint32_t n = (uint32_t)audf[c] << 8 | audf[c - 1];
        return audctl & (c == 1 ? FAST1 : FAST3) ? t + n + 7 : slow_end(t, n);
    }
    return fast ? t + audf[c] + (join ? 7 : 4) : slow_end(t, audf[c]);
}

// The clocks change from ctl `was`: each counter goes on from where it is, on
// its new clock. So, the ticks it has left, by its old one, and when that is
// by its new one. A pair's count is its high one's and its low one's.
static uint32_t tick_of(uint32_t t, uint8_t ctl) { return (t - t0) / (ctl & 1 ? 114 : 28); }
static uint32_t clock_now(void) { return skctl & 3 ? now : t0; }      // (stopped, no time passes)
static uint32_t ticks_left(int c, uint8_t ctl, bool fast, int more) {
    if (!fast) return tick_of(ch[c].next, ctl) - tick_of(clock_now(), ctl);
    const int32_t n = (int32_t)(ch[c].next - clock_now()) - more;
    return n > 0 ? (uint32_t)n : 1;
}
static uint32_t in_ticks(uint32_t n, bool fast, int more) {
    return fast ? clock_now() + n + (uint32_t)more : t0 + (tick_of(clock_now(), audctl) + n) * (audctl & 1 ? 114 : 28);
}
static void carry_over(uint8_t was) {
    for (int c = 0; c < 4; c += 2) {
        const uint8_t j = c ? JOIN34 : JOIN12, f = c ? FAST3 : FAST1;
        if (!((was ^ audctl) & (j | f | 1))) continue;
        uint32_t lo = ticks_left(c, was, was & f, was & j ? 6 : 3);
        uint32_t hi = ticks_left(c + 1, was, was & j && was & f, 6);
        if (was & j) hi = (hi - lo) / 256 + 1;
        if (audctl & j) hi = (hi - 1) * 256 + lo;
        ch[c].next = in_ticks(lo, audctl & f, audctl & j ? 6 : 3);
        ch[c + 1].next = in_ticks(hi, audctl & j && audctl & f, 6);
    }
}

// SKCTL stops the clocks, which start from 0 after: channel c's time to go then
static uint32_t still_left(int c) {
    const uint8_t j = c >= 2 ? JOIN34 : JOIN12, f = c >= 2 ? FAST3 : FAST1;
    const bool fast = audctl & f && (!(c & 1) || audctl & j);
    return fast ? ch[c].next - now : ticks_left(c, audctl, false, 0) * (audctl & 1 ? 114 : 28);
}

static void PCM_HOT events(uint32_t to) {
    if (!live) {
        now = to;
        return;
    }
    for (;;) {
        // the first to run out: channel 3, then 4, 1 and 2 when they're together, as in POKEY
        int c = -1;
        int32_t in = (int32_t)(to - now) + 1;
        if (live & 4 && (int32_t)(ch[2].next - now) < in) c = 2, in = (int32_t)(ch[2].next - now);
        if (live & 8 && (int32_t)(ch[3].next - now) < in) c = 3, in = (int32_t)(ch[3].next - now);
        if (live & 1 && (int32_t)(ch[0].next - now) < in) c = 0, in = (int32_t)(ch[0].next - now);
        if (live & 2 && (int32_t)(ch[1].next - now) < in) c = 1, in = (int32_t)(ch[1].next - now);
        if (c < 0) break;
        const uint32_t t = ch[c].next;
        now = t;
        ch[c].next = t + ch[c].per;
        output(c, t);
        if (c >= 2) {
            if (audctl & (c == 2 ? FILT1 : FILT2)) ch[c - 2].held = ch[c - 2].out;
            if (c == 3 && audctl & JOIN34) ch[2].next = start(2, t);
        } else if (c == 1 && audctl & JOIN12) {
            ch[0].next = start(0, t);
        } else if (skctl & 8) {                 // two-tone: each starts the other again
            if (c == 1) ch[0].next = start(0, t);
            else if (!(skctl & 0x80)) ch[1].next = start(1, t);
        }
        set_level(t);
    }
    now = to;
}

// The registers have changed at cycle `now`: what each channel does from
// here on. `again`: the counters start again (all of them, or bits of it)
static void set_up(unsigned again) {
    static uint8_t ctl_was;                     // the clocks the counters are on
    const bool still = !(skctl & 3);
    // the channels without events: their counters, up to now
    for (int c = 0; c < 4; c++) {
        chan_t *const k = &ch[c];
        const bool held = still || (c >= 2 && skctl & 0x10);
        if (!(live >> c & 1) && !held && (int32_t)(k->next - now) <= 0 && k->per) {
            const uint32_t n = (now - k->next) / k->per + 1;
            k->next += n * k->per;
            // the last few give its output (the noises: the last one that counts)
            for (uint32_t m = (n - 1) % 62 + 1; m; m--) output(c, k->next - m * k->per);
        }
        // a pair's low counter starts again with its high one
        if (c & 1 && ctl_was & (c == 1 ? JOIN12 : JOIN34) && !(live >> (c - 1) & 1) && ch[c - 1].per) {
            chan_t *const lo = &ch[c - 1];
            const bool fast = ctl_was & (c == 1 ? FAST1 : FAST3);
            lo->next = k->next - (k->per - (fast ? 6 : 0) - 1) / lo->per * lo->per;
            while ((int32_t)(lo->next - now) <= 0) lo->next += lo->per;
        }
    }
    if (ctl_was != audctl) carry_over(ctl_was);
    ctl_was = audctl;
    uint8_t heard = 0;
    for (int c = 0; c < 4; c++) {
        chan_t *const k = &ch[c];
        const uint8_t a = audc[c], vol = a & 15;
        const bool join = audctl & (c < 2 ? JOIN12 : JOIN34);
        const uint32_t base = audctl & 1 ? 114 : 28;
        const uint8_t fast = c < 2 ? FAST1 : FAST3;
        if (join) {
            const uint32_t n = c & 1 ? (uint32_t)audf[c] << 8 | audf[c - 1] : 255;
            k->per = audctl & fast ? (c & 1 ? n + 7 : 256) : (n + 1) * base;
        } else {
            k->per = !(c & 1) && audctl & fast ? audf[c] + 4u : (audf[c] + 1u) * base;
        }
        if (again >> c & 1) k->next = start(c, clock_now());
        k->kind = (uint8_t)((a & 0x80 ? 0 : KIND_GATED) |
                            (a & 0x20 ? KIND_PURE : a & 0x40 ? KIND_P4 : audctl & 0x80 ? KIND_P9 : KIND_P17));
        const bool filt = c < 2 && audctl & (c ? FILT2 : FILT1);
        if (!filt) k->held = c < 2;
        k->on = (uint16_t)(vol * UNIT);
        k->off = 0;
        if (a & 0x10) {                         // volume only
            k->off = k->on;
        } else if (vol) {
            const bool alone = !filt && !join && !(c >= 2 && audctl & (c == 2 ? FILT1 : FILT2)) && !(skctl & 8);
            if (alone && k->kind == KIND_PURE && k->per < TONE_MIN) {
                k->on = k->off = (uint16_t)(vol * (UNIT / 2));      // too high to play: its average
            } else {
                heard |= (uint8_t)(1u << c);
                if (alone && k->per < NOISE_MIN) {
                    // a bit in every m: as loud in what's heard at 1 / sqrt(m)
                    static const uint8_t half[6] = {8, 6, 5, 4, 4, 3};      // 8 / sqrt(m), m 1 to 6
                    const uint32_t m = (NOISE_MIN + k->per - 1) / k->per;
                    k->per *= m;
                    const uint32_t h = half[m > 6 ? 5 : m - 1];
                    k->on = (uint16_t)(vol * (UNIT / 2 + h));
                    k->off = (uint16_t)(vol * (UNIT / 2 - h));
                }
            }
        }
    }
    // the channels those need: the filters' clocks, a pair's high one, the two tones
    if (heard & 1 && audctl & FILT1) heard |= 4;
    if (heard & 2 && audctl & FILT2) heard |= 8;
    if (heard & 1 && audctl & JOIN12) heard |= 2;
    if (heard & 4 && audctl & JOIN34) heard |= 8;
    if (skctl & 8 && heard & 3 && !(audctl & JOIN12)) heard |= 3;
    if (skctl & 0x10) heard &= 3;               // (waiting for the serial port: held)
    live = still ? 0 : heard;
    set_level(now);
}

void a8pcm_run(uint32_t to) {
    if (!on || (int32_t)(to - now) <= 0) return;
    events(to);
    fill(to);
}

// from pokey.c and gtia.c
void PCM_HOT A8_SoundWrite(int reg, int byte) {
    const uint8_t b = (uint8_t)byte;
    unsigned again = 0;
    if (reg < 8) {
        uint8_t *const r = reg & 1 ? &audc[reg >> 1] : &audf[reg >> 1];
        if (*r == b) return;
        if (!on) {
            *r = b;
            return;
        }
        const uint32_t t = ANTIC_CPU_CLOCK;
        if ((int32_t)(t - now) > 0) events(t);
        const uint8_t was = *r;
        *r = b;
        chan_t *const k = &ch[reg >> 1];
        if (reg & 1 && was & b & 0x10) {        // the commonest by far: samples played by volume
            k->on = k->off = (uint16_t)((b & 15) * UNIT);
            set_level(now);
            return;
        }
        set_up(0);
        return;
    }
    if (reg == POKEY_OFFSET_AUDCTL) {
        if (audctl == b) return;
    } else if (reg == POKEY_OFFSET_SKCTL) {
        if (skctl == b) return;
    } else if (reg == A8_SOUND_SPEAKER) {
        const uint8_t s = b & 8 || Atari800_machine_type == Atari800_MACHINE_5200 ? 0 : SPEAKER_VOL * UNIT;
        if (speaker == s) return;
        if (on) {
            const uint32_t t = ANTIC_CPU_CLOCK;
            if ((int32_t)(t - now) > 0) events(t);
        }
        speaker = s;
        if (on) set_level(now);
        return;
    } else if (reg != POKEY_OFFSET_STIMER) {
        return;
    }
    const uint32_t t = ANTIC_CPU_CLOCK;
    if (on && (int32_t)(t - now) > 0) events(t);
    if (reg == POKEY_OFFSET_AUDCTL) {
        audctl = b;
    } else if (reg == POKEY_OFFSET_SKCTL) {
        const bool was_still = !(skctl & 3);
        if (!was_still && !(b & 3)) {           // held still: its clocks and noises start again,
            for (int c = 0; c < 4; c++)         // and its counters go on when it's let go
                ch[c].next = on ? t + still_left(c) : t;
            t0 = t;
            now = t;
        } else if (was_still && b & 3) {
            for (int c = 0; c < 4; c++) ch[c].next += t - t0;
            t0 = t;
        }
        if ((skctl ^ b) & 0x10) again |= 12;
        skctl = b;
    } else {
        again = 15;
        for (int c = 0; c < 4; c++) ch[c].out = 0, ch[c].held = c < 2;
    }
    if (on) set_up(again);
}

// ---- the samples ---------------------------------------------------------------------------
// How loud. A full wave of one channel at its loudest is 14 of a8pcm_mix's
// 24 volumes. A gain takes 4095 (the 24) to that many of arc_dac_samples()'s
// units, 65,535 from the DAC's one end to the other: 6 leaves room for four
// loud channels at once, and one alone at a game's usual volume is then 8 dB
// under the same note as a tone. So, as in the Commodore 64 plugin, the gain
// follows the game's level, within 8 dB: down in about a second, up over
// five. Notes keep their shape and the channels their balance.
#ifndef GAIN_MIN                        // (test/pcm_test.c has both 6)
#define GAIN_MIN 6.0f
#define GAIN_MAX 15.0f
#endif
#define GAIN_RMS 8500.0f                // the level it aims at
static float level2 = (GAIN_RMS / 11.0f) * (GAIN_RMS / 11.0f);  // the game's mean square, before the gain
static float gain = GAIN_MIN < 11.0f && GAIN_MAX > 11.0f ? 11.0f : GAIN_MIN;
#define DC (2.0f * 3.14159265f * 16.0f / 5913.0f)       // the Atari's coupling capacitor: 16 Hz
static float dc;

void a8pcm_on(bool want, uint32_t t) {
    if (on == want) return;
    on = want;
    if (!on) return;
    now = t;
    at_q = t << Q;
    end_q = at_q + STEP;
    acc = 0;
    steps = 0;
    live = 0;
    level = 0;
    set_up(15);
    // as if the level now had been there for ever
    for (int i = 0; i < TAPS; i++) line[i] = (int16_t)(level * 4);
    dc = (float)level;
    moved = false;
}

int a8pcm_have(void) { return steps; }

bool a8pcm_heard(void) {
    const bool m = moved;
    moved = false;
    return m;
}

void a8pcm_keep(int n) {
    if (steps <= n) return;
    memmove(line, line + steps - n, (size_t)(TAPS + n) * sizeof line[0]);
    steps = n;
    dc = (float)level;                          // (it has been that for a while)
}

bool PCM_HOT a8pcm_list(int16_t s[ARC_PCM_N]) {
    bool quiet = true;
    float d = dc, g = gain, power = 0.0f;
    float want = GAIN_RMS / sqrtf(level2);
    want = want < GAIN_MIN ? GAIN_MIN : want > GAIN_MAX ? GAIN_MAX : want;
    const float gstep = (want - g) * (1.0f / ARC_PCM_N);
    for (int k = 0; k < ARC_PCM_N; k++) {
        const int16_t *const x = line + A8PCM_OVER * (k + 1);
        int32_t a = 0;
#if defined(__ARM_FEATURE_DSP) && __ARM_FEATURE_DSP
        const uint32_t *px = (const uint32_t *)(const void *)x, *pf = (const uint32_t *)(const void *)a8pcm_fir;
        const uint32_t *pe = px + TAPS / 2 - 1;
        for (int i = 0; i < TAPS / 4; i += 2) {     // (the taps the same from both ends)
            a = smlad(px[i], pf[i], a);
            a = smlad(swap16(pe[-i]), pf[i], a);
            a = smlad(px[i + 1], pf[i + 1], a);
            a = smlad(swap16(pe[-i - 1]), pf[i + 1], a);
        }
#else
        for (int i = 0; i < TAPS / 2; i++) a += (x[i] + x[TAPS - 1 - i]) * a8pcm_fir[i];
#endif
        const float y = (float)a * (1.0f / 131072.0f);
        d += (y - d) * DC;
        g += gstep;
        power += (y - d) * (y - d);
        const float o = (y - d) * g;
        if (o > 64.0f || o < -64.0f) quiet = false;         // (a level of the DAC)
        s[k] = (int16_t)(o > 32767.0f ? 32767.0f : o < -32768.0f ? -32768.0f : o);
    }
    dc = d;
    gain = want;
    power *= 1.0f / ARC_PCM_N;
    if (power > 60.0f * 60.0f)          // (silence, and what's nearly that, say nothing about the game)
        level2 += (power - level2) * (power > level2 ? 1.0f / 60.0f : 1.0f / 300.0f);
    steps -= A8PCM_STEPS;
    memmove(line, line + A8PCM_STEPS, (size_t)(TAPS + steps) * sizeof line[0]);
    return !quiet;
}
