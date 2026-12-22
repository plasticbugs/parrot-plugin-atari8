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
// the bottom.
//
// Across: each 8 pixels of the Atari's become 6 of the TMS9918's, so the
// 320 fit in 240, from column 8 to 247, with the Atari's border colour
// outside them. Of the 8 pixels, the middle 4 stay as they are, and the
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
static uint8_t band[8][256];
static int top = A8V_TOP;       // the first of the Atari's 240 lines shown
static int y;                   // the line ANTIC is on
static bool drawing;            // this frame is the next picture
static int first_pf, last_pf;   // this frame's first and last playfield lines
static int moving;              // frames the playfield has been out of view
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

static void palette_init(void) {
    for (int c = 0; c < 256; c++) lut[c] = TMS_OF[c >> 4][c >> 1 & 7];
}

void *a8v_scratch(size_t n) { return n <= sizeof enc ? (void *)&enc : NULL; }

void a8v_init(void) {
    nescv_init(&enc);
    palette_init();
}

uint8_t a8v_colour(int atari_colour) { return lut[atari_colour & 0xFF]; }

int a8v_top(void) { return top; }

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

void a8v_frame_start(bool picture) {
    y = 0;
    drawing = picture;
    first_pf = last_pf = -1;
}

// antic.c (A8_LINE_HOOK): ANTIC has drawn line y into Screen_atari
void A8_LineDone(const uint8_t *src, int playfield) {
    if (playfield) {
        if (first_pf < 0) first_pf = y;
        last_pf = y;
    }
    const int r = y - top;
    y++;
    if (!drawing || r < 0 || r >= 192) return;
    line(src, band[r & 7]);
    if ((r & 7) == 7) nescv_band(&enc, r >> 3, &band[0][0], 256, lut);
}

// where the 192 lines should start, for the playfield this frame had
static void follow(void) {
    if (first_pf < 0) return;                       // nothing on the screen: stay
    const int span = last_pf - first_pf + 1;
    int want = top;
    if (span <= 192) {
        if (first_pf < top || last_pf >= top + 192) want = first_pf - (192 - span) / 2;
    } else {
        want = first_pf + (span - 192) / 2;
    }
    if (want < 0) want = 0;
    if (want > A8_SCREEN_H - 192) want = A8_SCREEN_H - 192;
    if (want == top) {
        moving = 0;
    } else if (++moving >= 30) {
        top = want;
        moving = 0;
    }
}

bool a8v_frame_end(uint64_t index, int border) {
    const bool whole = drawing && y >= top + 192;
    if (whole) nescv_band_done(&enc, index, lut[border & 0xFF]);
    drawing = false;
    if (y == A8_SCREEN_H) follow();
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

const nescv_stats_t *a8v_stats(void) { return &enc.stats; }
