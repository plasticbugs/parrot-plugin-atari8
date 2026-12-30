// SPDX-License-Identifier: GPL-3.0-only
// a8video.c: the Atari's picture on the TMS9918.
//
// atari800 draws each frame as 384 x 240 colour numbers (Screen_atari).
// The Atari's ordinary playfield is 320 pixels across (160 colour clocks,
// each two pixels wide) and 192 lines down; the TMS9918 has 256 x 192 and
// the TV hides about 8 pixels at each side.
//
// Down: 192 of the Atari's lines are the TMS9918's 192, one for one. Most
// screens are 192 lines (scanlines 32 to 223), and those are shown. A game
// whose display list puts its playfield higher or lower is followed: once
// it has stayed put for half a second, the 192 lines move to cover it,
// centred. One taller than 192 loses the same few lines at the top and
// the bottom. The player can move the 192 lines, which stops the following,
// or squeeze the picture, with lines left out: a8view.c.
//
// Across: each 8 pixels of the Atari's become 6 of the TMS9918's, so the
// 320 fit in 240, from column 8 to 247, with the Atari's border colour
// outside them (or the 8 pixels more a side of a wide playfield, which is
// all of it that atari800 draws). Of the 8 pixels, the middle 4 stay as they are, and the
// two at each end become one. That loses nothing where it matters most:
// - the Atari's own font draws its characters in the middle 6 columns of
//   8 (columns 0 and 7 are the gap between letters), so 40-column text
//   keeps every stroke, 6 pixels a letter;
// - a colour clock is two pixels, so in the 160-wide modes (most games'
//   graphics) the two ends of a group are each one colour clock already.
// Where the two at an end differ (a fine line in the 320-wide mode), the
// one that is a lone stroke is kept: the one that differs from its
// neighbour outside the pair, when the other matches its own.
//
// That is the usual picture. The player can have two others (a8view.c), and
// a screen that is mostly 320 pixels wide gets the first by itself:
// - the fit (fine()): each 5 pixels become 4, so the 320 are the TMS9918's
//   256. In each 8 lines, the two that become one are the pair that loses
//   least, and stripes and checks a pixel wide lose a line and its gap;
// - the close-up: 256 of the 320, as they are.
//
// The 15 colours: a fixed table, by hue (the colour number's top four
// bits) and brightness (the next three; the lowest bit doesn't show),
// gives each Atari colour a TMS9918 colour of the same family, so yellow
// stays yellow and dark green stays green. The TMS9918's colours are all
// middling to light, so dark shades take the family's darkest (dark red
// for browns, dark blue, dark green), and lighter shades step up through
// the family where it has more than one, which keeps text in one hue on a
// darker shade of it readable. Hue 0 is black, grey and white. A hue's
// darkest shade is black, except in the deep blues, and the palest reds,
// pinks, purples and blues, nearly white on an Atari, are white. The
// table was picked by eye against MAME's 5200 picture. lib/nescv then picks
// two of them for each 8-pixel row of each cell, keeps a cache of cells
// on the console, and sends what changed, a list a TV frame, with the
// name tables double-buffered so a picture is never shown half drawn.
#include "a8video.h"
#include <string.h>
#include "a8plat.h"
#include "nescv/nescv.h"

static nescv_t enc;
static uint8_t lut[256];
#define PITCH 324               // (fine() has the Atari's 320 and one each side in them first)
static uint8_t band[8][PITCH];
static int show_top = A8V_TOP, show_n = 192;   // this frame's lines shown (a8view.c)
static int shown_as, shown_left;        // and how, across
static int row, next_y;         // the next line of the picture, and the Atari's line it is
static int y;                   // the line ANTIC is on
static bool drawing;            // this frame is the next picture
static int first_pf, last_pf;   // this frame's first and last playfield lines
static int hires;               // and how many are 320-pixel graphics
enum { BLK = 1, MGRN, LGRN, DBLU, LBLU, DRED, CYAN, MRED, LRED, DYEL, LYEL, DGRN, MAG, GREY, WHITE };
static const uint8_t TMS_OF[16][8] = {
    // brightness 0     2     4     6     8     A     C     E
    {BLK,  BLK,  BLK,  GREY, GREY, GREY, GREY, WHITE},   // 0 grey
    {BLK,  DRED, DRED, DRED, DYEL, DYEL, LYEL, LYEL},    // 1 gold
    {BLK,  DRED, DRED, DRED, DYEL, DYEL, LYEL, LYEL},    // 2 orange
    {BLK,  DRED, DRED, DRED, MRED, LRED, LRED, WHITE},   // 3 red-orange
    {BLK,  DRED, DRED, DRED, MRED, LRED, LRED, WHITE},   // 4 red, pink
    {BLK,  MAG,  MAG,  MAG,  MAG,  MAG,  LRED, WHITE},   // 5 magenta
    {DBLU, DBLU, DBLU, LBLU, LBLU, MAG,  MAG,  WHITE},   // 6 purple
    {DBLU, DBLU, DBLU, DBLU, LBLU, LBLU, LBLU, WHITE},   // 7 violet
    {DBLU, DBLU, DBLU, DBLU, LBLU, LBLU, LBLU, WHITE},   // 8 blue
    {DBLU, DBLU, DBLU, DBLU, LBLU, CYAN, CYAN, CYAN},    // 9 light blue
    {BLK,  DBLU, DBLU, DBLU, CYAN, CYAN, CYAN, CYAN},    // A turquoise
    {BLK,  DGRN, DGRN, DGRN, MGRN, LGRN, LGRN, CYAN},    // B green-blue
    {BLK,  DGRN, DGRN, DGRN, MGRN, LGRN, LGRN, LGRN},    // C green
    {BLK,  DGRN, DGRN, DGRN, MGRN, LGRN, LGRN, LGRN},    // D yellow-green
    {BLK,  DGRN, DGRN, DGRN, DYEL, DYEL, LYEL, LYEL},    // E olive
    {BLK,  DRED, DRED, DRED, DYEL, DYEL, LYEL, LYEL},    // F gold
};

static void fine_init(void);
static void palette_init(void) {
    for (int c = 0; c < 256; c++) lut[c] = TMS_OF[c >> 4][c >> 1 & 7];
}

void *a8v_scratch(size_t n) { return n <= sizeof enc ? (void *)&enc : NULL; }

void a8v_init(void) {
    nescv_init(&enc);
    palette_init();
    fine_init();
}

uint8_t a8v_colour(int atari_colour) { return lut[atari_colour & 0xFF]; }

int a8v_top(void) { return show_top; }

bool a8v_wants(void) { return nescv_wants_picture(&enc); }

// a pair at the left end of a group: p0 p1 between a (left of p0) and b (right of p1)
static inline uint8_t keep_left(uint8_t a, uint8_t p0, uint8_t p1, uint8_t b) {
    return p0 != p1 && p0 != a && p1 == b ? p0 : p1;
}
// and at the right end: p6 p7 between a (left of p6) and b, c (right of
// p7). A run of two across the groups' line (p7 and b the same, c not)
// would be shown by neither end, each leaving it to the other. It's shown
// here when it's lighter than p6: a line on a dark background, like the T
// of the FujiNet logo as CONFIG loads, or the gap between two letters of
// inverse text. A darker one stays out: the gap between letters of normal
// text, whose letters stay as they were. (Pixels two wide, 160 across,
// never make such a run.)
static inline uint8_t keep_right(uint8_t a, uint8_t p6, uint8_t p7, uint8_t b, uint8_t c) {
    if (p6 == p7 || p6 != a) return p6;
    return p7 != b || (c != b && (p7 & 0x0E) > (p6 & 0x0E)) ? p7 : p6;
}

// one of the Atari's lines (384 colour numbers) as 256
static inline void line(const uint8_t *src, uint8_t *o) {
    memcpy(o, src + 24, 8);                 // the border at the left
    memcpy(o + 248, src + 352, 8);          // and at the right
    const uint8_t *s = src + 32;
    o += 8;
    for (int g = 0; g < 40; g++, s += 8, o += 6) {
        o[0] = keep_left(s[-1], s[0], s[1], s[2]);
        o[1] = s[2];
        o[2] = s[3];
        o[3] = s[4];
        o[4] = s[5];
        o[5] = keep_right(s[5], s[6], s[7], s[8], s[9]);
    }
}

// The fine picture: each 5 pixels become 4, so the 320 are the TMS9918's
// whole 256, and one column in five goes instead of one in four. It's the
// same for all 8 lines of a band, so what's upright stays upright.
//
// Stripes and checks a pixel wide: of each 10 pixels two next to each other
// go, a line and a gap, so what's left is as regular as it was.
//
// Everything else: of each 5, two that are next to each other become one, the
// two that lose least (loss()): nothing in a run of 3 or more the same,
// little in a run of 2 (a stroke, or the gap between two letters, gets
// thinner) or at an edge, and the most where a line or a gap one pixel wide
// would go. When the pair of the band above is nearly as good, that one stays, for
// lines that run on down. Where the two differ, the one kept is the lone
// stroke, as in the usual picture.
//
// In place: the 256 end up at the start of each 320.
#ifndef FINE_KEEP
#define FINE_KEEP 1             // the pair of the band above stays unless another loses this much less
#endif
#define FINE_ALT  36            // so many of a block's 64 threes are line, gap, line: stripes
static uint8_t merged[64];      // the pair in the band above, 0 to 3

// For speed it all goes by a row's 6 edges, e: bit i is set when pixels i - 1
// and i of a 5 differ (0 is with the 5 before, 5 with the one after).
// LOSS[e] has what each of the 4 pairs loses, 6 bits each, and in the top
// bits how many of the row's threes are line, gap, line. So a 5's 8 rows are
// 8 of them added up.
static uint32_t LOSS[64];
#define FIELD(v, k) ((v) >> (6 * (k)) & 63)
#define THREES(v) ((v) >> 24)

static void fine_init(void) {
    for (unsigned e = 0; e < 64; e++) {
        uint32_t v = 0;
        for (unsigned k = 0; k < 4; k++) {              // making pixels k and k + 1 one
            const bool l = !(e >> k & 1), pair = !(e >> (k + 1) & 1), r = !(e >> (k + 2) & 1);
            v |= (uint32_t)(pair ? (l || r ? 0 : 1) : l && r ? 2 : 6) << (6 * k);
            v += (uint32_t)(!pair && !r) << 24;
        }
        LOSS[e] = v;
    }
}
static inline uint32_t load4(const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}
static inline unsigned four(uint32_t x) {               // which of x's bytes aren't 0
    x = (((x & 0x7F7F7F7Fu) + 0x7F7F7F7Fu) | x) & 0x80808080u;
    return (x >> 7) * 0x10204080u >> 28 & 15;
}

#if defined(__GNUC__) && !defined(__clang__)
#define FINE_O2 __attribute__((noinline, optimize("O2")))       // (3 KB at -O3, and no faster)
#else
#define FINE_O2
#endif
static FINE_O2 void fine5(int g, uint32_t v, const uint8_t e[8]) {
    unsigned best = merged[g], least = FIELD(v, best);
    least = least > FINE_KEEP ? least - FINE_KEEP : 0;
    for (unsigned k = 0; k < 4 && least; k++)
        if (FIELD(v, k) < least) least = FIELD(v, k), best = k;
    merged[g] = (uint8_t)best;
    const uint8_t *p = &band[0][1 + 5 * g];
    uint8_t *o = &band[0][4 * g];
    const uint32_t kept = (1u << (8 * best)) - 1;       // the pixels before the pair, then it, then those after
    const uint32_t later = best < 3 ? ~(kept << 8 | 0xFFu) : 0;
    for (int r = 0; r < 8; r++, p += PITCH, o += PITCH) {
        uint8_t one = p[best];
        if (e[r] >> (best + 1) & 1) one = keep_left(p[(int)best - 1], p[best], p[best + 1], p[best + 2]);
        const uint32_t n = (load4(p) & kept) | (uint32_t)one << (8 * best) | (load4(p + 1) & later);
        memcpy(o, &n, 4);
    }
}
static FINE_O2 void fine(void) {
    for (int b = 0; b < 32; b++) {
        const uint8_t *const s = &band[0][1 + 10 * b];
        uint32_t v[2] = {0, 0};
        uint8_t e[2][8];
        for (int h = 0; h < 2; h++) {
            const uint8_t *p = s + 5 * h;
            for (int r = 0; r < 8; r++, p += PITCH) {
                e[h][r] = (uint8_t)(four(load4(p - 1) ^ load4(p)) | (p[3] != p[4]) << 4 | (p[4] != p[5]) << 5);
                v[h] += LOSS[e[h][r]];
            }
        }
        if (THREES(v[0]) + THREES(v[1]) < FINE_ALT) {
            fine5(2 * b, v[0], e[0]), fine5(2 * b + 1, v[1], e[1]);
            continue;
        }
        // The two that go: where the most lines go on as if nothing had.
        unsigned best = 4, least = ~0u;
        for (unsigned k = 0; k < 8 && least; k++) {
            unsigned l = 0;
            for (int r = 0; r < 8; r++) l += s[r * PITCH + k] != s[r * PITCH + k + 2];
            if (l < least) least = l, best = k;
        }
        for (int r = 0; r < 8; r++) {
            const uint8_t *p = s + r * PITCH;
            uint8_t *const o = &band[r][8 * b];
            for (unsigned i = 0; i < 8; i++) o[i] = p[i < best ? i : i + 2];
        }
    }
}

// ---- a word on the picture ------------------------------------------------------------
// White on black, in the middle near the top, for a second: 8 rows of text
// in 16 of the picture, whichever way it's shown.
#define SAY_FRAMES 70
#define SAY_ROW 16
static char said[13];
static uint8_t say_n, say_frames;
static const char LETTERS[] = "-ACEFILMNOPSTU";
static const uint8_t GLYPH[][7] = {             // 5 x 7, bit 7 at the left
    {0x00, 0x00, 0x00, 0xF8, 0x00, 0x00, 0x00}, {0x70, 0x88, 0x88, 0xF8, 0x88, 0x88, 0x88},
    {0x70, 0x88, 0x80, 0x80, 0x80, 0x88, 0x70}, {0xF8, 0x80, 0x80, 0xF0, 0x80, 0x80, 0xF8},
    {0xF8, 0x80, 0x80, 0xF0, 0x80, 0x80, 0x80}, {0x70, 0x20, 0x20, 0x20, 0x20, 0x20, 0x70},
    {0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0xF8}, {0x88, 0xD8, 0xA8, 0xA8, 0x88, 0x88, 0x88},
    {0x88, 0xC8, 0xA8, 0x98, 0x88, 0x88, 0x88}, {0x70, 0x88, 0x88, 0x88, 0x88, 0x88, 0x70},
    {0xF0, 0x88, 0x88, 0xF0, 0x80, 0x80, 0x80}, {0x78, 0x80, 0x80, 0x70, 0x08, 0x08, 0xF0},
    {0xF8, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20}, {0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x70},
};

void a8v_say(const char *s) {
    for (say_n = 0; s[say_n] && say_n < sizeof said - 1; say_n++) said[say_n] = s[say_n];
    say_frames = SAY_FRAMES;
}

static void say_row(int r, uint8_t *o) {        // r: 0 to 15
    if (say_n >= sizeof said) return;
    const int x = 128 - 4 * say_n;
    memset(o + x - 8, 0x00, (size_t)(8 * say_n + 16));
    if (r < 4 || r > 10) return;
    for (int i = 0; i < say_n; i++) {
        const char *l = strchr(LETTERS, said[i]);
        if (!l) continue;
        for (int b = 0; b < 5; b++)
            if (GLYPH[l - LETTERS][r - 4] << b & 0x80) o[x + 8 * i + 1 + b] = 0x0E;
    }
}

void a8v_frame_start(bool picture) {
    if (say_frames) say_frames--;
    y = 0;
    drawing = picture;
    a8v_lines(&show_top, &show_n);
    shown_as = a8v_picture();
    shown_left = a8v_left();
    row = 0;
    next_y = show_top;
    first_pf = last_pf = -1;
    hires = 0;
    memset(merged, 1, sizeof merged);   // (a still picture comes out the same each time)
}

// antic.c (A8_LINE_HOOK): ANTIC has drawn line y into Screen_atari
void A8_LineDone(const uint8_t *src, int playfield) {
    if (playfield) {
        if (first_pf < 0) first_pf = y;
        last_pf = y;
        hires += playfield == 2;
    }
    if (y++ != next_y || !drawing) return;
    const int r = row++;
    next_y = row < 192 ? show_top + (2 * row + 1) * show_n / 384 : -1;
    uint8_t *const o = band[r & 7];
    switch (shown_as) {
    case A8V_FIT: memcpy(o, src + 31, 322); break;
    case A8V_CLOSE: memcpy(o, src + 32 + shown_left, 256); break;
    default: line(src, o); break;
    }
    if ((r & 7) != 7) return;
    if (shown_as == A8V_FIT) fine();
    if (say_frames && r >= SAY_ROW && r < SAY_ROW + 16)
        for (int i = 0; i < 8; i++) say_row((r & 8) + i, band[i]);
    nescv_band(&enc, r >> 3, &band[0][0], PITCH, lut);
}

bool a8v_frame_end(uint64_t index, int border) {
    const bool whole = drawing && row == 192;
    if (whole) nescv_band_done(&enc, index, lut[border & 0xFF]);
    drawing = false;
    if (y == A8_SCREEN_H) a8v_follow(first_pf, last_pf, hires);
    return whole;
}

// lib/nescv times each list from the frame kernel's start as it is without
// CONTROLLER2 (480 T). With it, the kernel reads controller 2 too, 180 T
// more, which nescv would give to video writes, and the list's first part
// would run 180 T past where it has to end. So each list starts with a
// write nescv counts the 180 T on: the border register, rewritten as it is
// (114 T), with the 180 added to its time.
#define CTRL2_T 180

size_t a8v_list(const uint8_t *psg, int npsg, uint8_t *out) {
    if (nescv_reg(&enc, 7, (uint8_t)(enc.vram_r7 >= 0 ? enc.vram_r7 : enc.backdrop))) enc.extra_t += CTRL2_T;
    return nescv_tv_frame(&enc, psg, npsg, out);
}

// a list with samples, which runs on from the one before it
size_t a8v_pcm_list(const arc_pcm_t *p, uint8_t *out) { return nescv_pcm_list(&enc, p, out); }

const nescv_stats_t *a8v_stats(void) { return &enc.stats; }
