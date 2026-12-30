// SPDX-License-Identifier: GPL-3.0-only
// a8view.c: which of the Atari's 240 lines the picture shows.
//
// Automatic, at the start: 192 lines that follow the playfield (a8video.c).
// Moved: 192 lines where the player put them.
// Squeezed: a playfield taller than 192 lines is shown whole, by leaving
// lines out, evenly and always the same ones (row y is line (y + 1/2) * n /
// 192 of n: the first and the last stay), so nothing shimmers, and never
// mixing two, so a row has no more colours than before. n is what the
// playfield needs, worked out over 64 frames at a time (fit()), as a
// scrolling playfield's height changes by a few lines from frame to frame.
// It grows when the playfield was out of view for half of them. It shrinks
// only after 10 seconds of needing 8 lines fewer, or 192. At 192 nothing is
// left out: it's the automatic view.
#include "a8video.h"
#include "a8plat.h"

static enum { AUTO, SQUEEZED, MOVED } view;
static int top = A8V_TOP;       // the first line shown, in the automatic view
static int moved_top;           // and in the moved one
static int sq_top, sq_n = 192;  // squeezed: the lines shown (at 192, the automatic view's)
static int choice;              // A8V_BY_ITSELF, A8V_USUAL, A8V_FIT or A8V_CLOSE
static bool graphics;           // by itself: the screen is 320-pixel graphics,
static int other;               // and the frames in a row it hasn't agreed
static bool picture_new;
static int left = 32;           // the close-up's first pixel: the middle 256
static int moving;              // frames the playfield has been out of view

void a8v_lines(int *first, int *n) {
    const bool sq = view == SQUEEZED && sq_n > 192;
    *first = sq ? sq_top : view == MOVED ? moved_top : top;
    *n = sq ? sq_n : 192;
}

// where the 192 lines should start, for the playfield this frame had
static void follow(int first_pf, int last_pf) {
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

// The squeezed view's lines, for a playfield from line lo to line hi
#define FIT_FRAMES 64
#define FIT_SHRINK 9            // 64s of frames
static int fit_t, fit_out, fit_small;
static int now_lo = 240, now_hi = -1;       // the playfield's lines in these 64 frames,
static int last_lo = 240, last_hi = -1;     // in the 64 before,
static int small_lo, small_hi;              // and since it has needed fewer

static int fit_n(int lo, int hi) { return hi - lo < 192 ? 192 : hi - lo + 1; }
static void fit_to(int lo, int hi) {
    sq_n = fit_n(lo, hi);
    sq_top = lo - (sq_n - (hi - lo + 1)) / 2;
    if (sq_top < 0) sq_top = 0;
    if (sq_top > A8_SCREEN_H - sq_n) sq_top = A8_SCREEN_H - sq_n;
    fit_small = 0;
}

static void fit(int first_pf, int last_pf) {
    if (first_pf >= 0) {
        if (first_pf < now_lo) now_lo = first_pf;
        if (last_pf > now_hi) now_hi = last_pf;
        const int from = sq_n > 192 ? sq_top : top;
        if (first_pf < from || last_pf >= from + sq_n) fit_out++;
    }
    if (++fit_t < FIT_FRAMES) return;
    if (now_hi >= 0) {
        const int n = fit_n(now_lo, now_hi);
        if (fit_out >= FIT_FRAMES / 2) {
            fit_to(now_lo, now_hi);
        } else if (n == sq_n || (n > sq_n - 8 && n > 192)) {
            fit_small = 0;
        } else {
            if (!fit_small || now_lo < small_lo) small_lo = now_lo;
            if (!fit_small || now_hi > small_hi) small_hi = now_hi;
            if (++fit_small >= FIT_SHRINK) fit_to(small_lo, small_hi);
        }
        last_lo = now_lo;
        last_hi = now_hi;
    }
    fit_t = fit_out = 0;
    now_lo = 240;
    now_hi = -1;
}

void a8v_view(int key) {
    if (key == A8V_UP || key == A8V_DOWN) {
        if (view != MOVED) moved_top = top;
        view = MOVED;
        moved_top += key == A8V_UP ? -8 : 8;
        if (moved_top < 0) moved_top = 0;
        if (moved_top > A8_SCREEN_H - 192) moved_top = A8_SCREEN_H - 192;
    } else if (key == A8V_SQUEEZE && view != SQUEEZED) {
        view = SQUEEZED;
        if (last_hi >= 0) fit_to(last_lo, last_hi);         // what's on the screen now
    } else if (key == A8V_PICTURE) {
        static const char *const NAME[4] = {"AUTO", "USUAL", "FIT", "CLOSE-UP"};
        choice = (choice + 1) & 3;
        picture_new = true;
        a8v_say(NAME[choice]);
    } else if (key == A8V_LEFT || key == A8V_RIGHT) {
        left += key == A8V_LEFT ? -16 : 16;
        if (left < 0) left = 0;
        if (left > 64) left = 64;
    } else {
        view = AUTO;
        left = 32;
    }
}

int a8v_picture(void) { return choice ? choice : graphics ? A8V_FIT : A8V_USUAL; }
int a8v_choice(void) { return choice; }
void a8v_set_choice(int p) { choice = p & 3; }
int a8v_left(void) { return left; }
bool a8v_take_picture(void) {
    const bool n = picture_new;
    picture_new = false;
    return n;
}

void a8v_new_program(void) {
    if (view == MOVED) view = AUTO;
}

// The picture by itself: the fit when half the screen or more is 320-pixel
// graphics, and the usual for text and 160-pixel graphics. It changes only
// after a second of frames in a row that say so (a blank one says nothing),
// so a game that goes between the two quickly stays as it is.
#define SETTLED 60
static void settle(int lines, int hires) {
    if (lines < 48) return;
    if ((2 * hires >= lines) == graphics) {
        other = 0;
    } else if (++other >= SETTLED) {
        graphics = !graphics;
        other = 0;
    }
}

void a8v_follow(int first_pf, int last_pf, int hires) {
    settle(first_pf < 0 ? 0 : last_pf - first_pf + 1, hires);
    follow(first_pf, last_pf);
    fit(first_pf, last_pf);
}
