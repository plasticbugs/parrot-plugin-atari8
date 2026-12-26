// SPDX-License-Identifier: GPL-3.0-only
// a8plat.c: the atari800 platform layer (PLATFORM_* in platform.h).
//
// After Pico2Atari8's a8_platform.c (alijani1/Pico2Atari8, GPL-3.0), which
// is modelled on upstream's libatari800: the core asks for the keyboard,
// the joysticks and the console keys once a frame, and draws each frame
// into Screen_atari. Here the answers come from a8_input (main.c fills it
// from the controllers), the picture goes to a8video.c, and POKEY's sound
// isn't made at all (a8sound.c reads its registers).
#include "config.h"
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "atari.h"
#include "afile.h"
#include "akey.h"
#include "antic.h"
#include "cartridge.h"
#include "colours.h"
#include "cpu.h"
#include "devices.h"
#include "gtia.h"
#include "input.h"
#include "log.h"
#include "memory.h"
#include "platform.h"
#include "pokey.h"
#include "screen.h"
#include "sio.h"
#include "ui.h"
#include "a8plat.h"
#include "a8fuji.h"
#include "a8video.h"

extern UBYTE *ANTIC_A8_spare;   // antic.c (A8_SPARE_RAM)

a8_input_t a8_input;
char a8_last_log[64];

// The Atari's picture: one line, which ANTIC draws each line into in turn
// (A8_LINE_HOOK: a8video.c takes each one as it's done). Screen_Initialise
// leaves Screen_atari alone when the platform has set it.
static ULONG screen_line[Screen_WIDTH / sizeof(ULONG)];

int a8_palette(int c) { return Colours_table[c & 0xFF]; }

int PLATFORM_Initialise(int *argc, char *argv[]) {
    (void)argc;
    (void)argv;
    Screen_atari = screen_line;
    return TRUE;
}

// ---- the log: atari800's Log_print (upstream's log.c isn't built) ----------
void Log_print(const char *format, ...) {
    char line[128];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof line, format, args);
    va_end(args);
    if (line[0]) {
        strncpy(a8_last_log, line, sizeof a8_last_log - 1);
        a8_last_log[sizeof a8_last_log - 1] = 0;
    }
#ifndef PICO_ON_DEVICE
    fprintf(stderr, "[atari800] %s\n", line);
#endif
}
void Log_flushlog(void) {}

// ---- crashes ----------------------------------------------------------------
// When the 6502 hits a crash (CIM) opcode, atari800 "enters the monitor":
// Atari800_Exit(TRUE), then PLATFORM_Exit(TRUE). There's no monitor here,
// and carrying on would run the same opcode for ever, so (as libatari800 and
// Pico2Atari8 do) the frame is left with a longjmp and the crash flagged.
static jmp_buf frame_jmp;
static volatile bool in_frame;
volatile bool a8_crashed;
static unsigned crash_pc;

int PLATFORM_Exit(int run_monitor) {
    if (run_monitor && in_frame) {
        a8_crashed = true;
        crash_pc = CPU_regPC;
        longjmp(frame_jmp, 1);
    }
    return 0;
}

unsigned a8_crash_pc(void) { return crash_pc; }

// The core paces itself by these (Atari800_Sync, not called here) and
// times a few things with them. The plugin runs a frame for each TV frame,
// so time is the frame count.
double PLATFORM_Time(void) { return Atari800_nframes / 59.9227; }
void PLATFORM_Sleep(double s) { (void)s; }

// ---- input ------------------------------------------------------------------
static int pending_key = AKEY_NONE;     // a warm or cold start, for one frame
void a8_warmstart(void) { pending_key = AKEY_WARMSTART; }
void a8_coldstart(void) { pending_key = AKEY_COLDSTART; }

int PLATFORM_Keyboard(void) {
    INPUT_key_consol = INPUT_CONSOL_NONE;
    if (a8_input.start) INPUT_key_consol &= ~INPUT_CONSOL_START;
    if (a8_input.select) INPUT_key_consol &= ~INPUT_CONSOL_SELECT;
    if (a8_input.option) INPUT_key_consol &= ~INPUT_CONSOL_OPTION;
    INPUT_key_shift = a8_input.shift;
    if (pending_key != AKEY_NONE) {
        const int k = pending_key;
        pending_key = AKEY_NONE;
        return k;
    }
    if (a8_input.brk) return AKEY_BREAK;
    return a8_input.key;        // with its AKEY_SHFT / AKEY_CTRL (a8input.c)
}

// Sticks: bit set = held (up 1, down 2, left 4, right 8); the hardware reads
// active low. PORTA is sticks 0 and 1; PORTB sticks 2 and 3 (the 400/800 only).
int PLATFORM_PORT(int num) {
    if (num == 0) return ((a8_input.stick[0] & 0x0f) | ((a8_input.stick[1] & 0x0f) << 4)) ^ 0xff;
    if (num == 1) return ((a8_input.stick[2] & 0x0f) | ((a8_input.stick[3] & 0x0f) << 4)) ^ 0xff;
    return 0xff;
}

int PLATFORM_TRIG(int num) {
    if (num < 0 || num > 3) return 1;
    return a8_input.trig[num] ? 0 : 1;
}

// 5200 sticks (input.c, A8_POT_INPUT, at the start of each frame). A 5200
// stick's pots hang off pot common, which the game turns on with bit 2 of
// CONSOL (GTIA). It's off at power on. With it off a stick's pots never
// charge and read 228, but a Trak-Ball's still give values: that's how
// Pole Position, Super Breakout, Missile Command, Centipede, Galaxian and
// others tell a Trak-Ball from a stick, at power on or as a game starts.
// atari800 and MAME don't model it, so those games took the sticks for
// Trak-Balls, and Pole Position's wheel kept turning while the stick was
// off centre and stayed turned when it was let go.
// With it on: the USB pad's analog stick (a8input.c), or the centre, so
// that input.c takes the stick's directions.
// Paddles on the 400/800/XL: none (228).
extern UBYTE consol_mask;       // gtia.c: CONSOL as last written, inverted (bits 0-3)
int Atari_POT(int num) {
    if (Atari800_machine_type != Atari800_MACHINE_5200) return 228;
    if (consol_mask & 0x04) return 228;
    const int v = a8_input.pot[num & 7];
    return v ? v : INPUT_joy_5200_center;
}
bool a8_pots_live(void) { return !(consol_mask & 0x04); }

// ---- the machine ---------------------------------------------------------------
static int machine;
int a8_machine(void) { return machine; }
int a8_ram_kb = 64;
uint8_t *a8_spare;

// Raw cartridges (.rom/.bin) carry no type: the commonest one for the size
// (KB). A .car file names its type and never gets here. (Pico2Atari8)
static int guess_cart_type(int kb) {
    switch (kb) {
    case 2: return CARTRIDGE_STD_2;
    case 4: return CARTRIDGE_STD_4;
    case 8: return CARTRIDGE_STD_8;
    case 16: return CARTRIDGE_STD_16;
    case 32: return CARTRIDGE_XEGS_32;
    case 40: return CARTRIDGE_BBSB_40;
    case 64: return CARTRIDGE_XEGS_07_64;
    case 128: return CARTRIDGE_XEGS_128;
    case 256: return CARTRIDGE_XEGS_256;
    case 512: return CARTRIDGE_XEGS_512;
    case 1024: return CARTRIDGE_XEGS_1024;
    default: return CARTRIDGE_NONE;
    }
}

// A raw 5200 cartridge. Its size says it all but for 16 KB, which is one
// chip (NS) or, more often, two (EE): look at where the first 8 KB's JMPs
// and JSRs go. (Pico2Atari8)
static int guess_5200_cart_type(int kb, const UBYTE *image) {
    switch (kb) {
    case 4: return CARTRIDGE_5200_4;
    case 8: return CARTRIDGE_5200_8;
    case 32: return CARTRIDGE_5200_32;
    case 40: return CARTRIDGE_5200_40;
    case 64: return CARTRIDGE_5200_SUPER_64;
    case 128: return CARTRIDGE_5200_SUPER_128;
    case 256: return CARTRIDGE_5200_SUPER_256;
    case 512: return CARTRIDGE_5200_SUPER_512;
    case 16: {
        int low = 0, high = 0;
        if (image == NULL) return CARTRIDGE_5200_EE_16;
        for (int i = 0; i + 2 < 0x2000; i++)
            if (image[i] == 0x4c || image[i] == 0x20) {
                const UBYTE hi = image[i + 2];
                if (hi >= 0x40 && hi < 0x80) low++;
                else if (hi >= 0x80 && hi < 0xa0) high++;
            }
        return high > low ? CARTRIDGE_5200_NS_16 : CARTRIDGE_5200_EE_16;
    }
    default: return CARTRIDGE_NONE;
    }
}

int a8_raw_cart_is_5200(const uint8_t *tail, long size) {
    if (size > 40 * 1024) return 0;
    if (tail[2] == 0x00 && (tail[3] & ~0x85) == 0) return 0;
    if (tail[5] >= 0x40 && tail[5] < 0xc0) return 1;
    return -1;
}

bool a8_car_is_5200(const uint8_t *header) {
    if (memcmp(header, "CART", 4) != 0) return false;
    const int type = header[4] << 24 | header[5] << 16 | header[6] << 8 | header[7];
    switch (type) {
    case CARTRIDGE_5200_32: case CARTRIDGE_5200_EE_16: case CARTRIDGE_5200_40:
    case CARTRIDGE_5200_40_ALT: case CARTRIDGE_5200_NS_16: case CARTRIDGE_5200_8:
    case CARTRIDGE_5200_4: case CARTRIDGE_5200_SUPER_64: case CARTRIDGE_5200_SUPER_128:
    case CARTRIDGE_5200_SUPER_256: case CARTRIDGE_5200_SUPER_512:
        return true;
    default:
        return false;
    }
}

// The machine, as Pico2Atari8 starts it: command-line options to
// Atari800_Initialise. a8files.c answers for the files named here: the
// game, and the Atari's own ROMs when the card has them (they're used
// instead of AltirraOS, which some early games need).
bool a8_files_have(const char *name);

static bool start_machine(int m, bool have_game, bool basic) {
    static char *argv[24];
    static char arg0[] = "atari800", xl[] = "-xl", xe[] = "-xe", xe320[] = "-320xe", atari[] = "-atari",
                a5200[] = "-5200", ntsc[] = "-ntsc", nobasic[] = "-nobasic", basic_on[] = "-basic",
                osb_opt[] = "-osb_rom", osb_file[] = "/OSB", xl_opt[] = "-xlxe_rom", xl_file[] = "/OSXL",
                bas_opt[] = "-basic_rom", bas_file[] = "/BASIC", b52_opt[] = "-5200_rom", b52_file[] = "/5200",
                game[] = "/GAME";
    int argc = 0;
    argv[argc++] = arg0;
    argv[argc++] = m == A8_MACHINE_5200 ? a5200
                 : m == A8_MACHINE_800 ? atari
                 : a8_ram_kb >= 320 ? xe320 : a8_ram_kb >= 128 ? xe : xl;
    argv[argc++] = ntsc;
    argv[argc++] = basic ? basic_on : nobasic;
#if !(defined(PICO_ON_DEVICE) && PICO_ON_DEVICE)
    static char nopatch[] = "-nopatch";             // the tests' way to the serial port's own path (A8_NOPATCH=1)
    if (getenv("A8_NOPATCH")) argv[argc++] = nopatch;
#endif
    if (a8_files_have(osb_file)) { argv[argc++] = osb_opt; argv[argc++] = osb_file; }
    if (a8_files_have(xl_file)) { argv[argc++] = xl_opt; argv[argc++] = xl_file; }
    if (a8_files_have(bas_file)) { argv[argc++] = bas_opt; argv[argc++] = bas_file; }
    if (a8_files_have(b52_file)) { argv[argc++] = b52_opt; argv[argc++] = b52_file; }
    if (have_game) argv[argc++] = game;
    argv[argc] = NULL;
    machine = m;
    MEMORY_A8_Place(a8_spare, A8_XE_SPARE);
    MEMORY_A8_PlaceMapRAM(a8_spare + A8_MAPRAM_AT);
    POKEY_poly17_lookup = a8_spare + A8_POLY17_AT;
    ANTIC_A8_spare = a8_spare + A8_ARTIF_AT;
    Screen_show_atari_speed = FALSE;
    Screen_show_disk_led = FALSE;
    Screen_show_sector_counter = FALSE;
    if (!Atari800_Initialise(&argc, argv)) return false;
    return true;
}

static bool started;
bool a8_start(int m, bool have_game, bool basic) {
    if (!started) {
        started = true;
        return start_machine(m, have_game, basic);
    }
    // A second start (a crash on the XL): the chips are set up already
    Atari800_SetMachineType(m == A8_MACHINE_5200 ? Atari800_MACHINE_5200
                            : m == A8_MACHINE_800 ? Atari800_MACHINE_800 : Atari800_MACHINE_XLXE);
    MEMORY_ram_size = m == A8_MACHINE_5200 ? 16 : m == A8_MACHINE_800 ? 48 : a8_ram_kb;
    machine = m;
    Atari800_InitialiseMachine();
    if (!have_game) return true;
    const int r = AFILE_OpenFile("/GAME", TRUE, 1, TRUE);
    if ((r & 0xff) == AFILE_ROM && (r >> 8) > 0) {
        CARTRIDGE_SetType(&CARTRIDGE_main, UI_SelectCartType(r >> 8));
        Atari800_Coldstart();
    }
    return r != AFILE_ERROR;
}

bool a8_handle_crash(bool have_game) {
    a8_crashed = false;
    if (Atari800_machine_type != Atari800_MACHINE_XLXE) return false;
    Log_print("6502 crashed on the XL (PC %04X): again as an 800", crash_pc);
    return a8_start(A8_MACHINE_800, have_game, false);
}

// ---- one frame ------------------------------------------------------------------
// Atari800_Frame() without its pacing (Atari800_Sync), its status drawing
// and its frame skipping: the plugin runs one frame for each TV frame and
// says whether ANTIC draws it.
void a8_frame(bool draw) {
    INPUT_key_code = PLATFORM_Keyboard();
    if (setjmp(frame_jmp)) {            // the 6502 crashed: a8_crashed is set
        in_frame = false;
        return;
    }
    in_frame = true;
    switch (INPUT_key_code) {
    case AKEY_COLDSTART: a8v_new_program(); a8fuji_reset(true); Atari800_Coldstart(); break;
    case AKEY_WARMSTART: a8fuji_reset(false); Atari800_Warmstart(); break;
    default: break;
    }
    INPUT_Frame();
    GTIA_Frame();
    ANTIC_Frame(draw ? TRUE : FALSE);
    POKEY_Frame();
    Atari800_nframes++;
    in_frame = false;
}

void PLATFORM_DisplayScreen(void) {}

// ---- UI stubs (upstream's text UI isn't built) ----------------------------------
int UI_is_active = FALSE;
int UI_alt_function = -1;
int UI_current_function = -1;
int UI_crash_code;
UWORD UI_crash_address;
UWORD UI_crash_afterCIM;
char UI_atari_files_dir[UI_MAX_DIRECTORIES][FILENAME_MAX];
char UI_saved_files_dir[UI_MAX_DIRECTORIES][FILENAME_MAX];
int UI_n_atari_files_dir;
int UI_n_saved_files_dir;
int UI_show_hidden_files = FALSE;

int UI_Initialise(int *argc, char *argv[]) {
    (void)argc;
    (void)argv;
    return TRUE;
}
void UI_Run(void) {}

int UI_SelectCartType(int k) {
    return Atari800_machine_type == Atari800_MACHINE_5200 ? guess_5200_cart_type(k, CARTRIDGE_main.image)
                                                          : guess_cart_type(k);
}

int UI_SelectCartTypeBetween(int *types) { return types && types[0] ? types[0] : CARTRIDGE_NONE; }
