// SPDX-License-Identifier: GPL-3.0-only
// a8play.c: each list's sound, and the list with it.
//
// Samples (the start): a8pcm.c's, on the SN76489's three tones used as a
// DAC (lib/arcade's arcdac), 100 in each list, and the lists back to back
// (lib/nescv's nescv_pcm_list). Such a list carries about a third of the
// picture's bytes a plain one does. So once POKEY has been silent for two
// seconds the lists are plain again, until it isn't.
//
// The DAC rests at its middle, and silence is its bottom. Going from one to
// the other at once is a click, so the level slides: up over the first
// list, before a sound's start has got anywhere, and down over four. The
// first two lists after samples have sound bytes and nothing else
// (arc_list_after): the console isn't in step with the TV until they're over.
//
// Tones: a8sound.c's bytes in plain lists.
//
// (The slide and the silence are done as in the Commodore 64 plugin.)
#include "a8play.h"

#include <string.h>

#include "config.h"
#include "antic.h"
#include "pokey.h"

#include "a8pcm.h"
#include "a8sound.h"
#include "a8video.h"
#include "arcade/arcdac.h"

#define SILENT_LISTS 120
#define UP   (32767 / ARC_PCM_N + 1)            // the slides' steps, of 32,767, a sample
#define DOWN (32767 / (4 * ARC_PCM_N) + 1)
#define FRAME_STEPS 394                         // an Atari frame's, at least
#define SPARE_STEPS 12                          // kept in silence: with a frame's 394, a list's 400

static arc_dac_t dac;
static bool want = true;                        // samples (the setting)
static bool quiet, off;                         // a8play_hush(), and the lists are silent
static bool pcm;                                // the last list had samples
static int32_t under;                           // how far under its middle the DAC is: 32,767 silence, 0 the middle
static uint8_t silent = SILENT_LISTS;           // lists of silence
static uint8_t after;                           // lists to go of the two after samples

void a8play_init(void) {
    arc_dac_init(&dac);
    a8snd_init();
    under = 32767;
    a8pcm_on(want, ANTIC_CPU_CLOCK);
}

void a8play_set(bool samples) { want = samples; }
bool a8play_samples(void) { return want; }
bool a8play_b2b(void) { return pcm || after; }

bool a8play_hush(bool q) {
    quiet = q;
    if (!q) off = false;
    return off;
}

static size_t samples_list(uint8_t *out, bool up) {
    static int16_t x[ARC_PCM_N];
    if (a8pcm_list(x)) silent = 0;
    else if (silent < SILENT_LISTS) silent++;
    if (up ? under > 0 : under < 32767) {
        for (int k = 0; k < ARC_PCM_N; k++) {
            if (up) under = under > UP ? under - UP : 0;
            else under = under < 32767 - DOWN ? under + DOWN : 32767;
            // (smooth at both ends: the slide's square from the bottom, and from the top)
            const int32_t a = under >> 1, b = 16384 - a;
            const int32_t w = a < 8192 ? a * a >> 13 : 16384 - (b * b >> 13);
            x[k] = (int16_t)((x[k] * (16384 - w) >> 14) - 2 * w + (w ? 1 : 0));
        }
    }
    if (!dac.on) {                              // (arcdac's rise from silence is slower: the slide is this file's)
        dac.on = true;
        dac.att[0] = dac.att[1] = dac.att[2] = 15;
    }
    dac.gain = 32;
    pcm = true;
    return a8v_pcm_list(arc_dac_samples(&dac, x, ARC_PCM_N), out);
}

bool a8play_short(void) {
    a8pcm_run(ANTIC_CPU_CLOCK);
    return pcm && a8pcm_have() < A8PCM_STEPS;
}

bool a8play_two(void) { return pcm && a8pcm_have() < A8PCM_STEPS - FRAME_STEPS; }

size_t a8play_list(uint8_t *out) {
    uint8_t psg[A8SND_MAX];
    const bool play = want && !quiet;
    if (play) a8pcm_on(true, ANTIC_CPU_CLOCK);
    a8pcm_run(ANTIC_CPU_CLOCK);
    if (a8pcm_have() >= A8PCM_STEPS) {
        if (a8pcm_heard() && !pcm) silent = 0;          // (since: samples_list() says)
        if (play && silent < SILENT_LISTS && !after) return samples_list(out, true);
        if (pcm && under < 32767) return samples_list(out, false);
    }
    a8pcm_keep(SPARE_STEPS);
    if (!want) a8pcm_on(false, 0);
    if (pcm) {
        pcm = false;
        after = 2;
        a8snd_init();
    }
    if (want || quiet) {                        // silence
        const int n = arc_dac_silence(&dac, psg);
        if (after) return after--, arc_list_after(out, psg, n);
        off = quiet;
        return a8v_list(psg, n, out);
    }
    dac.on = false;
    const int n = a8snd_psg(POKEY_AUDF, POKEY_AUDC, POKEY_AUDCTL[0], psg);
    if (after) return after--, arc_list_after(out, psg, n);
    return a8v_list(psg, n, out);
}
