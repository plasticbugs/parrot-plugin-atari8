// SPDX-License-Identifier: GPL-3.0-only
// a8video.h: the Atari's picture on the TMS9918 (a8video.c)
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "nescv/nescv.h"

#define A8V_TOP 24              // the usual first line shown, of atari800's 240 (scanline 32)

// The encoder's memory, n bytes of it, for the plugin's start: until a8v_init()
void *a8v_scratch(size_t n);
void a8v_init(void);            // after the machine has started (its palette)
uint8_t a8v_colour(int atari_colour);
int a8v_top(void);              // the first of the Atari's 240 lines shown now
// The view: automatic (at the start), squeezed (all of a playfield over 192
// lines), or moved by the player, 8 lines a press
enum { A8V_AUTO, A8V_SQUEEZE, A8V_UP, A8V_DOWN, A8V_PICTURE, A8V_LEFT, A8V_RIGHT };
void a8v_view(int key);         // A8V_SQUEEZE again: automatic
// The picture across (A8V_PICTURE goes to the next choice): the usual, 8 of
// the Atari's pixels in 6; the fit, 5 in 4, for 320-pixel graphics; a
// close-up, one for one, 256 of the 320, which A8V_LEFT and A8V_RIGHT move;
// or by itself, the fit for a screen of 320-pixel graphics and the usual for
// the rest
enum { A8V_BY_ITSELF, A8V_USUAL, A8V_FIT, A8V_CLOSE };
int a8v_picture(void);          // what the next frame is shown as: never A8V_BY_ITSELF
int a8v_choice(void);           // the player's
void a8v_set_choice(int p);
bool a8v_take_picture(void);    // the player has changed it since the last call
int a8v_left(void);             // the close-up's first pixel of the 320
void a8v_say(const char *s);    // a word or two on the picture for a second (up to 12 of A-Z, - and space)
void a8v_new_program(void);     // a cold start: a moved view is automatic again
// a8view.c, for a8video.c: the next frame's lines, n (192 to 240) from
// first; and after each whole frame, its playfield's first and last lines
// (-1 for none), and how many of them are 320-pixel graphics (ANTIC's mode F)
void a8v_lines(int *first, int *n);
void a8v_follow(int first_pf, int last_pf, int hires);
bool a8v_wants(void);           // the encoder takes a new picture now
// Around each Atari frame: picture, whether the lines ANTIC draws are the
// next picture; a8v_frame_end() then hands it over (border: the Atari's
// COLBK) and says whether it was whole (a crash cuts a frame short).
void a8v_frame_start(bool picture);
bool a8v_frame_end(uint64_t index, int border);
// this TV frame's list (NESCV_LIST_MAX bytes), with the sound bytes
size_t a8v_list(const uint8_t *psg, int npsg, uint8_t *out);
// the same with samples, the lists back to back (a8play.c)
size_t a8v_pcm_list(const arc_pcm_t *p, uint8_t *out);
const nescv_stats_t *a8v_stats(void);
