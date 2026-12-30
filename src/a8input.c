// SPDX-License-Identifier: GPL-3.0-only
// a8input.c: the console's controllers, USB pads and a USB keyboard as the
// Atari's joysticks, console keys and keyboard.
//
// Joysticks: the console's controller 1 and USB pad 1 are joystick 1,
// controller 2 and pad 2 joystick 2. Either fire button is the fire button
// (on a 5200 the right one is the second button).
//
// The keypad, on either controller:
//   1 START   2 SELECT   3 OPTION   4 RESET (held half a second)
//   5 SPACE   6 RETURN   7 ESC      8 Y      9 N
//   * 0 #     the 1, 2 and 3 keys
// On a 5200 the keypad is the 5200's (they're laid out the same). Both fire
// buttons held with 1, 2 or 3, on either controller, are START, PAUSE and
// RESET, and so are controller 2's 1, 2 and 3 alone (the USB pad's + and -,
// and the keyboard's F4, P and F5, are too). # held half a second is START
// and * PAUSE; tapped, they're # and * (hash_star()).
//
// The view (a8video.c), on either machine: both fire buttons of a controller
// held, then 4 goes to the next picture (auto, usual, fit, close-up), 5 squeezes
// it (and back), 6 and 9 move it up and down, 0 and # move a close-up left
// and right, 8 makes it automatic again, and 7 is the sound: samples or
// tones. The Atari gets neither the key nor the fire buttons from then until
// they're all let go (view_frame()). On a USB keyboard: F1 the picture, F8
// squeezes, F9 and F10 up and down (with Shift, left and right), F11
// automatic, F12 the sound. A pad's right stick pressed in squeezes, its
// left stick pressed in is the next picture, and held in, the sound. On a
// computer its right stick moves a close-up.
//
// A USB pad: the d-pad or left stick and the bottom or right face button
// are the joystick; + START, - SELECT, top button OPTION, left button
// SPACE (a 5200's second button), L ESC, R RETURN. (Select and Start held
// for 2 seconds go back to the menu: the SDK's.) On a 5200 the left stick
// moves the stick's pots in proportion (the d-pad gives their ends), L and
// R are * and #, ZL and ZR 1 and 2, the top button 3, + START and - PAUSE,
// and with one pad plugged in its right stick is controller 2's stick.
// A 5200 stick at rest is rolled to its edges for 8 frames whenever a game
// turns its pots on, for the games that learn its range (sweep_frame()).
//
// A USB keyboard is the Atari's, by what's printed on the keys (a US
// layout): Shift and Control as the Atari's, the arrows as Control and
// - = + *, Backspace DELETE, Caps Lock CAPS, ` the Atari key (inverse).
// F2 OPTION, F3 SELECT, F4 START, F5 RESET (Shift F5: power off and on),
// F6 HELP, F7 or Pause BREAK, as in atari800.
//
// The Atari reads one key at a time. Keys typed faster than the Atari takes
// them wait their turn, each held for at least three frames with a frame
// of no key between, so a fast typist doesn't lose letters.
#include "a8input.h"
#include <string.h>
#include "config.h"
#include "akey.h"
#include "a8plat.h"
#include "a8video.h"
#include "cvinput.h"
#include "cvusb.h"

// ---- the keyboard's queue ------------------------------------------------------
#define KQ 16
typedef struct {
    int code;                   // AKEY_*
    uint8_t usage;              // the USB key that typed it
    bool down;                  // still held
} kq_t;
static kq_t queue[KQ];
static int queued;
static kq_t now = {AKEY_NONE, 0, false};
static int now_frames, gap;
static uint8_t mods;            // CVKEY_* held
static bool typed;
// the console keys and others held on the keyboard
static bool kb_start, kb_select, kb_option, kb_help, kb_break, kb_reset;

static bool sound_asked;         // a8in_take_sound()

bool a8in_typed(void) { return typed; }

// a US keyboard's characters as Atari keys
static int ascii_key(char c) {
    if (c >= 'a' && c <= 'z') {
        static const uint8_t L[26] = {AKEY_a, AKEY_b, AKEY_c, AKEY_d, AKEY_e, AKEY_f, AKEY_g, AKEY_h, AKEY_i,
                                      AKEY_j, AKEY_k, AKEY_l, AKEY_m, AKEY_n, AKEY_o, AKEY_p, AKEY_q, AKEY_r,
                                      AKEY_s, AKEY_t, AKEY_u, AKEY_v, AKEY_w, AKEY_x, AKEY_y, AKEY_z};
        return L[c - 'a'];
    }
    if (c >= 'A' && c <= 'Z') return AKEY_SHFT | ascii_key((char)(c - 'A' + 'a'));
    switch (c) {
    case '0': return AKEY_0;
    case '1': return AKEY_1;
    case '2': return AKEY_2;
    case '3': return AKEY_3;
    case '4': return AKEY_4;
    case '5': return AKEY_5;
    case '6': return AKEY_6;
    case '7': return AKEY_7;
    case '8': return AKEY_8;
    case '9': return AKEY_9;
    case ' ': return AKEY_SPACE;
    case '!': return AKEY_EXCLAMATION;
    case '"': return AKEY_DBLQUOTE;
    case '#': return AKEY_HASH;
    case '$': return AKEY_DOLLAR;
    case '%': return AKEY_PERCENT;
    case '&': return AKEY_AMPERSAND;
    case '\'': return AKEY_QUOTE;
    case '@': return AKEY_AT;
    case '(': return AKEY_PARENLEFT;
    case ')': return AKEY_PARENRIGHT;
    case '<': return AKEY_LESS;
    case '>': return AKEY_GREATER;
    case '=': return AKEY_EQUAL;
    case '?': return AKEY_QUESTION;
    case '-': return AKEY_MINUS;
    case '+': return AKEY_PLUS;
    case '*': return AKEY_ASTERISK;
    case '/': return AKEY_SLASH;
    case ':': return AKEY_COLON;
    case ';': return AKEY_SEMICOLON;
    case ',': return AKEY_COMMA;
    case '.': return AKEY_FULLSTOP;
    case '_': return AKEY_UNDERSCORE;
    case '[': return AKEY_BRACKETLEFT;
    case ']': return AKEY_BRACKETRIGHT;
    case '^': return AKEY_CIRCUMFLEX;
    case '\\': return AKEY_BACKSLASH;
    case '|': return AKEY_BAR;
    case '`': case '~': return AKEY_ATARI;
    default: return AKEY_NONE;
    }
}

// a key that types: its Atari code, or AKEY_NONE
static int usb_key(const cvkey_t *k) {
    const bool ctrl = k->mods & CVKEY_CTRL, shift = k->mods & CVKEY_SHIFT;
    switch (k->usage) {
    case 0x28: case 0x58: return AKEY_RETURN;                   // Enter, keypad Enter
    case 0x29: return AKEY_ESCAPE;
    case 0x2A: return shift ? AKEY_DELETE_LINE : AKEY_BACKSPACE;
    case 0x2B: return shift ? AKEY_SETTAB : ctrl ? AKEY_CLRTAB : AKEY_TAB;
    case 0x39: return AKEY_CAPSTOGGLE;
    case 0x49: return shift ? AKEY_INSERT_LINE : AKEY_INSERT_CHAR;
    case 0x4A: return AKEY_CLEAR;                               // Home
    case 0x4C: return shift ? AKEY_DELETE_LINE : AKEY_DELETE_CHAR;
    case 0x4F: return AKEY_RIGHT;
    case 0x50: return AKEY_LEFT;
    case 0x51: return AKEY_DOWN;
    case 0x52: return AKEY_UP;
    default: break;
    }
    int code;
    if (k->usage >= 0x04 && k->usage <= 0x1D) {                 // letters: Shift and Control as the Atari's
        code = ascii_key((char)('a' + k->usage - 0x04));
        if (shift) code |= AKEY_SHFT;
    } else if (k->usage >= 0x1E && k->usage <= 0x27 && (ctrl || !shift)) {   // digits (Shift: the US symbols)
        code = ascii_key(k->usage == 0x27 ? '0' : (char)('1' + k->usage - 0x1E));
    } else {
        code = ascii_key(k->ascii);
    }
    if (code == AKEY_NONE) return code;
    if (ctrl) code |= AKEY_CTRL;
    return code;
}

// a 5200's keypad from the keyboard: digits, * and #, START P(ause) and RESET
static int key_5200(const cvkey_t *k) {
    if (k->usage >= 0x1E && k->usage <= 0x27 && !(k->mods & CVKEY_SHIFT)) {
        static const uint8_t D[10] = {AKEY_5200_1, AKEY_5200_2, AKEY_5200_3, AKEY_5200_4, AKEY_5200_5,
                                      AKEY_5200_6, AKEY_5200_7, AKEY_5200_8, AKEY_5200_9, AKEY_5200_0};
        return D[k->usage - 0x1E];
    }
    if (k->ascii == '*') return AKEY_5200_ASTERISK;
    if (k->ascii == '#') return AKEY_5200_HASH;
    if (k->ascii == 'p' || k->ascii == 'P') return AKEY_5200_PAUSE;
    if (k->usage == 0x28) return AKEY_5200_START;
    return AKEY_NONE;
}

void a8in_key(const cvkey_t *k) {
    mods = k->mods;
    typed = true;
    const bool down = k->down;
    switch (k->usage) {                                          // keys that are held, not typed
    case 0x3B: kb_option = down; return;                         // F2
    case 0x3C: kb_select = down; return;                         // F3
    case 0x3D: kb_start = down; return;                          // F4
    case 0x3E:                                                   // F5
        if (down) {
            if (k->mods & CVKEY_SHIFT) a8_coldstart();
            else kb_reset = true;
        }
        return;
    case 0x3F: kb_help = down; return;                           // F6
    case 0x40: case 0x48: kb_break = down; return;               // F7, Pause
    case 0x41: case 0x42: case 0x43: case 0x44: {                // F8 to F11
        static const uint8_t V[2][4] = {{A8V_SQUEEZE, A8V_UP, A8V_DOWN, A8V_AUTO},
                                        {A8V_SQUEEZE, A8V_LEFT, A8V_RIGHT, A8V_AUTO}};
        if (down) a8v_view(V[(k->mods & CVKEY_SHIFT) != 0][k->usage - 0x41]);
        return;
    }
    case 0x3A:                                                   // F1
        if (down) a8v_view(A8V_PICTURE);
        return;
    case 0x45:                                                   // F12
        if (down) sound_asked = true;
        return;
    default: break;
    }
    if (!down) {
        if (now.usage == k->usage) now.down = false;
        for (int i = 0; i < queued; i++)
            if (queue[i].usage == k->usage) queue[i].down = false;
        return;
    }
    const int code = a8_machine() == A8_MACHINE_5200 ? key_5200(k) : usb_key(k);
    if (code == AKEY_NONE || queued == KQ) return;
    queue[queued++] = (kq_t){code, k->usage, true};
}

// the key the keyboard holds this frame
static int keyboard_frame(void) {
    if (now.code != AKEY_NONE) {
        if (++now_frames >= 3 && !now.down) {
            now.code = AKEY_NONE;
            gap = 1;
        }
    }
    if (now.code == AKEY_NONE) {
        if (gap > 0) {
            gap--;
        } else if (queued) {
            now = queue[0];
            memmove(queue, queue + 1, (size_t)--queued * sizeof queue[0]);
            now_frames = 0;
        }
    }
    return now.code;
}

// ---- the controllers --------------------------------------------------------------
static uint8_t stick_of(uint8_t joy) {     // the console's N E S W, low = pressed
    return (uint8_t)((joy & 1 ? 0 : A8_UP) | (joy & 2 ? 0 : A8_RIGHT) | (joy & 4 ? 0 : A8_DOWN) |
                     (joy & 8 ? 0 : A8_LEFT));
}

// Both fire buttons and a key from 4 on: the view's keys and the sound's. True while controller
// n's keypad and fire buttons aren't the Atari's: from the key's press until
// all of them are let go, so the view can be moved a few times in a row, and
// letting one fire button go before the other isn't a shot.
bool a8in_take_sound(void) {
    const bool s = sound_asked;
    sound_asked = false;
    return s;
}
static bool view_frame(int n, uint8_t fire, int k) {
    static int last[2] = {-1, -1};
    static bool held[2];
    const bool pressed = k != last[n];
    last[n] = k;
    // (4 to 9, then 0 and #; not * nor 1 to 3)
    static const uint8_t V[6] = {A8V_PICTURE, A8V_SQUEEZE, A8V_UP, 0, A8V_AUTO, A8V_DOWN};
    if ((fire & 3) == 0 && pressed && ((k >= 4 && k <= 9) || k == 0 || k == CVIN_HASH)) {
        if (k == 7) sound_asked = true;
        else a8v_view(k == 0 ? A8V_LEFT : k == CVIN_HASH ? A8V_RIGHT : V[k - 4]);
        held[n] = true;
    } else if ((fire & 3) == 3 && k < 0) {
        held[n] = false;
    }
    return held[n];
}

static int reset_frames;

// A 5200's # and * on the console's keypad. Games read both as keys, so a
// tap is still the key: it goes to the game when it's let go, held as long
// as it was. Held half a second, # is START and * is PAUSE, for as long as
// it stays held, and the game never sees the # or *.
#define HOLD_FRAMES 30
static int hold_k = -1, hold_frames;            // CVIN_HASH or CVIN_STAR held, and for how many frames
static int tap_code, tap_frames;                // a tap on its way to the game

// k: the # or * held this frame, or -1. The key for the game this frame, or -1.
static int hash_star(int k) {
    if (hold_k >= 0 && k != hold_k) {           // let go
        if (hold_frames < HOLD_FRAMES) {
            tap_code = hold_k == CVIN_HASH ? AKEY_5200_HASH : AKEY_5200_ASTERISK;
            tap_frames = hold_frames < 4 ? 4 : hold_frames;
        }
        hold_k = -1;
    }
    if (k >= 0) {
        if (hold_k != k) {
            hold_k = k;
            hold_frames = 0;
        }
        if (hold_frames < HOLD_FRAMES) hold_frames++;
        if (hold_frames == HOLD_FRAMES) {
            tap_frames = 0;
            return k == CVIN_HASH ? AKEY_5200_START : AKEY_5200_PAUSE;
        }
    }
    if (tap_frames > 0) {
        tap_frames--;
        return tap_code;
    }
    return -1;
}

// A USB pad's left stick as a 5200 stick, in proportion: the pots' centre
// inside a dead zone of an eighth of the way, so a stick at rest (or one
// that rests a little off centre) reads exactly the centre, and a digital
// stick's ends at nine tenths of the way, as pads seldom reach the edge on
// a diagonal. The same ends as a digital stick's, so a game that learns
// the range as it goes learns the same one from either.
#define POT_DEAD 256
#define POT_FULL 1843
static int pot_axis(int v) {                    // v: -2048..2047, right or down +
    int a = v < 0 ? -v : v;
    if (a <= POT_DEAD) return A8_5200_CENTRE;
    if (a > POT_FULL) a = POT_FULL;
    const int span = v < 0 ? A8_5200_CENTRE - A8_5200_MIN : A8_5200_MAX - A8_5200_CENTRE;
    const int off = ((a - POT_DEAD) * span + (POT_FULL - POT_DEAD) / 2) / (POT_FULL - POT_DEAD);
    return v < 0 ? A8_5200_CENTRE - off : A8_5200_CENTRE + off;
}

// A stick (x, y up) as pot[0] (x) and pot[1] (y); false (and none) at rest
static bool stick_pots(int sx, int sy, uint8_t pot[2]) {
    const int x = pot_axis(sx), y = pot_axis(-sy);
    if (x == A8_5200_CENTRE && y == A8_5200_CENTRE) return false;
    pot[0] = (uint8_t)x;
    pot[1] = (uint8_t)y;
    return true;
}

// ---- a 5200 stick sweep ----------------------------------------------------------
// Some 5200 games learn the stick's range as they're played, from a guess
// that can make a centred stick read as pushed until it has been all the
// way over once. (Players of the real thing rolled the stick round its edge
// first.) Galaxian's ship drifts right, Xevious's ship left and up, the
// Tempest prototype's start level climbs, and a RealSports Basketball
// player walks up the court. So when a game turns its pots on (pot common,
// CONSOL bit 2: at power-on, and in some games as play, a life or a race
// starts, which is when they start learning), each controller whose stick
// is at rest has its pots taken to their ends, two frames each: left,
// right, up, down, then back to the centre. 8 frames, ending the moment
// the player touches that stick. Not after START: a game already in play
// then moves its player (Missile Command's cursor ends up 13 pixels over).
// The games that need it turn their pots on as play starts anyway, and the
// ones that only learn afresh at START start from a guess that reads a
// centred stick as centred.
#define SWEEP_WAIT 2            // frames from pots on to the sweep
#define SWEEP_FRAMES 8
static int sweep_wait;          // frames to go before a sweep, 0 none
static int sweep_t = -1;        // the sweep's frame, -1 none
static uint8_t sweep_ports;     // the controllers in it (bits 0, 1)
static bool pots_were_live;

static void sweep_frame(a8_input_t *in) {
    const bool live = a8_pots_live();
    if (live && !pots_were_live) sweep_wait = SWEEP_WAIT;
    pots_were_live = live;
    if (sweep_wait > 0 && --sweep_wait == 0) {
        sweep_t = 0;
        sweep_ports = 3;
    }
    if (sweep_t < 0) return;
    for (int n = 0; n < 2; n++) {
        uint8_t *pot = &in->pot[2 * n];
        if (in->stick[n] || pot[0] || pot[1]) sweep_ports &= (uint8_t)~(1 << n);    // touched: stop
        if (!(sweep_ports & (1 << n))) continue;
        const int axis = sweep_t / 4, end = (sweep_t / 2) & 1;
        pot[axis] = end ? A8_5200_MAX : A8_5200_MIN;
        pot[axis ^ 1] = A8_5200_CENTRE;
    }
    if (++sweep_t == SWEEP_FRAMES) sweep_t = -1;
}

void a8in_frame(const uint8_t joy[2], const uint8_t fire[2], const uint8_t key[2]) {
    const bool is5200 = a8_machine() == A8_MACHINE_5200;
    a8_input_t in;
    memset(&in, 0, sizeof in);
    int pad_key = -1;           // a key from the controllers (keypad, pad buttons)
    bool second = false;        // a 5200's second button
    bool pause = false;
    int hs = -1;                // a 5200's # or * held on a keypad
    for (int n = 0; n < 2; n++) {
        in.stick[n] = stick_of(joy[n]);
        const int k = cvin_decode_key(key[n]);
        if (view_frame(n, fire[n], k)) continue;
        // a 5200's START PAUSE RESET: both fire buttons and 1 2 3, or controller 2's 1 2 3
        // alone. The fire buttons held for it don't reach the game, nor for both fire
        // buttons and * (the cart's menu, held 2 seconds: the SDK's).
        const bool both = (fire[n] & 3) == 0;
        const bool spr = is5200 && k >= 1 && k <= 3 && (both || n == 1);
        const bool menu = is5200 && k == CVIN_STAR && both;
        in.trig[n] = !spr && !menu && ((fire[n] & 1) == 0 || (!is5200 && (fire[n] & 2) == 0));
        if (is5200 && n == 0 && !spr && !menu && (fire[n] & 2) == 0) second = true;
        if (k < 0 || menu) continue;
        if (is5200 && (k == CVIN_HASH || k == CVIN_STAR)) {
            if (hs < 0) hs = k;
            continue;
        }
        if (pad_key >= 0) continue;
        if (spr) {
            static const uint8_t SPR[3] = {AKEY_5200_START, AKEY_5200_PAUSE, AKEY_5200_RESET};
            pad_key = SPR[k - 1];
            continue;
        }
        if (is5200) {
            static const uint8_t K[10] = {AKEY_5200_0, AKEY_5200_1, AKEY_5200_2, AKEY_5200_3, AKEY_5200_4,
                                          AKEY_5200_5, AKEY_5200_6, AKEY_5200_7, AKEY_5200_8, AKEY_5200_9};
            pad_key = K[k];
            continue;
        }
        switch (k) {
        case 1: in.start = 1; break;
        case 2: in.select = 1; break;
        case 3: in.option = 1; break;
        case 4: pad_key = -2; break;                    // RESET, held
        case 5: pad_key = AKEY_SPACE; break;
        case 6: pad_key = AKEY_RETURN; break;
        case 7: pad_key = AKEY_ESCAPE; break;
        case 8: pad_key = AKEY_y; break;
        case 9: pad_key = AKEY_n; break;
        case CVIN_STAR: pad_key = AKEY_1; break;
        case 0: pad_key = AKEY_2; break;
        case CVIN_HASH: pad_key = AKEY_3; break;
        }
    }
#if CVUSB_PADS
    gamepad_t pads[CVUSB_PAD_MAX];
    bool have[CVUSB_PAD_MAX];
    static uint32_t clicked;    // the pads whose right stick is pressed in
    for (int n = 0; n < CVUSB_PAD_MAX; n++) have[n] = cvusb_pad(n, &pads[n]);
    for (int n = 0; n < CVUSB_PAD_MAX; n++) {
        if (!have[n]) continue;
        const gamepad_t *p = &pads[n];
        const uint32_t b = p->buttons;
        if (!(b & GP_RSTICK)) clicked &= ~(1u << n);
        else if (!(clicked & 1u << n)) clicked |= 1u << n, a8v_view(A8V_SQUEEZE);
        // the left stick pressed in: the picture as it's let go, the sound once it's been held
        static uint8_t in_for[CVUSB_PAD_MAX];
        if (b & GP_LSTICK) {
            if (in_for[n] < 255 && ++in_for[n] == HOLD_FRAMES) sound_asked = true;
        } else {
            if (in_for[n] && in_for[n] < HOLD_FRAMES) a8v_view(A8V_PICTURE);
            in_for[n] = 0;
        }
        // a close-up moves with the right stick, a step each 8 frames it's pushed
        static uint8_t push[CVUSB_PAD_MAX];
        if (!is5200 && a8v_picture() == A8V_CLOSE && (p->rx > 1024 || p->rx < -1024 || p->ry > 1024 || p->ry < -1024)) {
            if ((push[n]++ & 7) == 0) {
                if (p->rx > 1024 || p->rx < -1024) a8v_view(p->rx > 0 ? A8V_RIGHT : A8V_LEFT);
                if (p->ry > 1024 || p->ry < -1024) a8v_view(p->ry > 0 ? A8V_UP : A8V_DOWN);
            }
        } else {
            push[n] = 0;
        }
        uint32_t d = cvusb_pad_dirs(p);
        // a 5200: the d-pad's directions, or the left stick in proportion
        if (is5200 && !(b & (GP_UP | GP_DOWN | GP_LEFT | GP_RIGHT)) && stick_pots(p->lx, p->ly, &in.pot[2 * n]))
            d = 0;
        in.stick[n] |= (uint8_t)((d & GP_UP ? A8_UP : 0) | (d & GP_DOWN ? A8_DOWN : 0) |
                                 (d & GP_LEFT ? A8_LEFT : 0) | (d & GP_RIGHT ? A8_RIGHT : 0));
        if (b & (GP_SOUTH | GP_EAST)) in.trig[n] = 1;
        if (is5200) {
            if (n == 0 && (b & GP_WEST)) second = true;
            // with one pad, its right stick is controller 2's stick: Robotron's and
            // Space Dungeon's second stick, which aims the shots
            if (n == 0 && !have[1]) stick_pots(p->rx, p->ry, &in.pot[2]);
            // the keys games ask for most: * and # (game options), 1 and 2 (players, skill)
            if (b & GP_NORTH) pad_key = AKEY_5200_3;
            if (b & GP_ZL) pad_key = AKEY_5200_1;
            if (b & GP_ZR) pad_key = AKEY_5200_2;
            if (b & GP_L) pad_key = AKEY_5200_ASTERISK;
            if (b & GP_R) pad_key = AKEY_5200_HASH;
            if (b & GP_PLUS) pad_key = AKEY_5200_START;
            if (b & GP_MINUS) pause = true;
            continue;
        }
        if (b & GP_PLUS) in.start = 1;
        if (b & GP_MINUS) in.select = 1;
        if (b & GP_NORTH) in.option = 1;
        if (pad_key == -1) {
            if (b & GP_WEST) pad_key = AKEY_SPACE;
            else if (b & GP_L) pad_key = AKEY_ESCAPE;
            else if (b & GP_R) pad_key = AKEY_RETURN;
        }
    }
#endif
    if (is5200) {
        const int c = hash_star(hs);
        if (c >= 0 && pad_key < 0) pad_key = c;
    }
    // RESET: keypad 4 held half a second, or F5
    if (pad_key == -2) {
        if (++reset_frames == 30) a8_warmstart();
        pad_key = -1;
    } else {
        reset_frames = 0;
    }
    if (kb_reset) {
        kb_reset = false;
        a8_warmstart();
    }
    if (kb_start && is5200) pad_key = AKEY_5200_START;
    else if (kb_start) in.start = 1;
    if (kb_select) in.select = 1;
    if (kb_option) in.option = 1;
    in.brk = kb_break;
    const int kb = keyboard_frame();
    in.key = kb != AKEY_NONE ? kb : kb_help ? AKEY_HELP : pad_key >= 0 ? pad_key : AKEY_NONE;
    if (pause) in.key = AKEY_5200_PAUSE;
    if (is5200) {
        in.shift = second;
        sweep_frame(&in);
    } else {
        in.shift = (mods & CVKEY_SHIFT) != 0;
        in.ctrl = (mods & CVKEY_CTRL) != 0;
    }
    a8_input = in;
}
