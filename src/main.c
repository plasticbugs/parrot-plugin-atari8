// SPDX-License-Identifier: GPL-3.0-only
// Atari 8-bit: the Atari 400, 800, XL and XE computers, and the 5200, on
// the ColecoVision.
//
// The emulator is atari800 (vendor/atari800), as Pico2Atari8 built it for
// the RP2350, with AltirraOS and Altirra BASIC built in. Each TV frame the
// plugin runs one frame of the Atari (both are 59.92 a second), with the
// controllers read just before it. ANTIC hands each line to a8video.c as
// it draws it, and after the frame a8sound.c reads POKEY's registers; the
// two make the frame's list for the console.
//
// The game is the file the menu opened the plugin with, read into the
// PSRAM at the start: an executable (.xex .com .exe), a disk (.atr .xfd) or
// a cartridge (.car, and a 5200's .a52). Started from the Plugins page it's
// an 800XL with BASIC. The Atari's own ROMs are used instead of Altirra's
// when the card has them in /BIOS (ATARIXL.ROM, ATARIOSB.ROM, ATARIBAS.ROM,
// 5200.ROM).
//
// A FujiNet is on the Atari's serial port (a8fuji.c). The home folder's
// "FujiNet" entry starts it as a FujiNet starts: FujiNet's CONFIG, from the
// card's /FujiNet/Atari 800/autorun.atr, in D1.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "pico/stdlib.h"

#include "cvdiag.h"
#include "cvframes.h"
#include "cvheap.h"
#include "cvpsram.h"
#include "cvsd.h"
#include "cvusb.h"
#if CVUSB_NET
#include "cvnet.h"
#endif
#include "gbkernel.h"
#include "handoff.h"

#include "config.h"
#include "atari.h"
#include "gtia.h"
#include "pokey.h"

#include "a8files.h"
#include "a8fuji.h"
#include "a8input.h"
#include "a8plat.h"
#include "a8sound.h"
#include "a8video.h"

#define NAME "Atari 8-bit"

static char note[33];
static void __attribute__((format(printf, 1, 2))) say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(note, sizeof note, fmt, ap);
    va_end(ap);
    cvf_note(note);
}

// ---- the emulator's stack ------------------------------------------------------
// Core 0's own stack is 2 KB. The emulator runs on a stack of its own, 4
// KB, with the stack limit set near its foot: going past it is a fault the
// menu's note names ("stack over"), not memory quietly overwritten. (On
// the M33 model, test/bench.sh, it goes about 600 bytes deep.)
#define EMU_STACK 4096

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
static uint32_t emu_stack[EMU_STACK / 4] __attribute__((aligned(8)));
static void __attribute__((noinline)) on_emu_stack(void (*fn)(void)) {
    register void (*f)(void) __asm__("r0") = fn;
    register uint32_t *top __asm__("r1") = emu_stack + EMU_STACK / 4;
    register uint32_t *limit __asm__("r2") = emu_stack + 64;
    __asm volatile(
        "mov r4, sp\n\t"
        "msr msplim, r2\n\t"
        "mov sp, r1\n\t"
        "blx r0\n\t"
        "mov sp, r4\n\t"
        "movs r1, #0\n\t"
        "msr msplim, r1\n\t"
        : "+r"(f), "+r"(top), "+r"(limit)
        :
        : "r3", "r4", "r12", "lr", "memory", "cc");
}
#else
static void on_emu_stack(void (*fn)(void)) { fn(); }   // the Mac: its own stack is plenty
#endif

// ---- the card: the game, and the Atari's ROMs if it has them -------------------
// The file system's structures (13 KB) are in the PSRAM, at the start of the
// FujiNet's (FN_AT), which uses the card all the time.
static fs_t *fs;
static bool mounted;
static uint8_t sector[512];
// The PSRAM: the game from 0, then the ROMs, then the FujiNet's disks; from
// 6 MB, the machine's own spare memory (a8_spare); after it, the built-in
// ROMs (a8roms.c), the card's writer's scratch (fsro.c, built with
// FSRO_WSCRATCH: 12 KB of RAM spared), then the FujiNet's state (a8fuji.c)
#define SPARE_AT    (6u << 20)
#define ROMS_AT     (SPARE_AT + 0x60000u)
#define WSCRATCH_AT (SPARE_AT + 0x70000u)
#define FN_AT       (SPARE_AT + 0x80000u)
#define FN_MAX      (0x800000u - FN_AT)
_Static_assert(A8_SPARE_SIZE <= ROMS_AT - SPARE_AT, "a8_spare ends before the built-in ROMs");
_Static_assert(ROMS_AT + A8_ROMS_SIZE <= WSCRATCH_AT, "the built-in ROMs end before the writer's scratch");
_Static_assert(WSCRATCH_AT + FS_WSCRATCH <= FN_AT, "the writer's scratch ends before the FujiNet's state");
static uint32_t psram_used;

// the file open on fs (fs_open), into the PSRAM; NULL if it won't fit or a read fails
static const uint8_t *load(uint32_t size) {
    if (size > SPARE_AT - psram_used) return NULL;
    uint8_t *dst = CVPSRAM_CACHED + psram_used;
    for (uint32_t k = 0; k * 512 < size; k++) {
        cvf_task(time_us_32());                         // the console's frames go on
        const uint32_t lba = fs_lba(fs, k);
        if (!lba || !cvsd_read(lba, sector)) return NULL;
        const uint32_t n = size - k * 512 < 512 ? size - k * 512 : 512;
        memcpy(dst + k * 512, sector, n);
    }
    psram_used += (size + 15) & ~15u;
    return dst;
}

static bool name_has(const char *name, const char *what) {
    for (const char *p = name; *p; p++)
        if (strncasecmp(p, what, strlen(what)) == 0) return true;
    return false;
}

static bool ext_is(const char *path, const char *ext) {
    const char *dot = strrchr(path, '.');
    return dot && strcasecmp(dot, ext) == 0;
}

// The Atari's ROMs in /BIOS, for atari800 to use instead of Altirra's: by
// their usual names, at their sizes (atari800 then checks them itself).
static int bios_roms;
static void bios_load(void) {
    static const struct {
        const char *path, *name;
        uint32_t size;
    } ROM[] = {
        {"/BIOS/ATARIXL.ROM", "/OSXL", 16384},     // the XL/XE's OS
        {"/BIOS/ATARIOSB.ROM", "/OSB", 10240},     // the 400/800's OS, revision B
        {"/BIOS/ATARIBAS.ROM", "/BASIC", 8192},    // Atari BASIC
        {"/BIOS/5200.ROM", "/5200", 2048},         // the 5200's
    };
    if (!mounted) return;
    for (unsigned i = 0; i < sizeof ROM / sizeof ROM[0]; i++) {
        fs_file_t e;
        if (fs_find(fs, ROM[i].path, &e) != FS_OK || e.is_dir || e.size != ROM[i].size) continue;
        if (fs_open(fs, &e) != FS_OK) continue;
        const uint8_t *p = load(ROM[i].size);
        if (p && a8_files_add(ROM[i].name, p, ROM[i].size)) bios_roms++;
    }
}

// the launched file into the PSRAM as "/GAME"
static char game_name[24];
static uint32_t game_size;
static const uint8_t *game;
static int machine = A8_MACHINE_XL;
static bool fujinet;                // started from the FujiNet entry

static bool game_load(void) {
    const cvl_t *b = cvf_launch();
    if (!b || !b->path[0]) {                        // from the Plugins page: the card for /BIOS only
        mounted = cvsd_card_in() && cvsd_init() && fs_mount(fs, cvsd_read) == FS_OK;
        return true;
    }
    const char *slash = strrchr(b->path, '/');
    snprintf(game_name, sizeof game_name, "%.23s", slash ? slash + 1 : b->path);
    fs_file_t f;
    if (cvsd_open_launched(fs, b, false, &f) != FS_OK) {
        say("Can't open %.21s", game_name);
        return false;
    }
    mounted = true;
    if (ext_is(b->path, ".fuji")) {                 // the FujiNet entry: CONFIG in D1
        fujinet = true;
        strcpy(game_name, "FujiNet");
        if (fs_find(fs, A8FN_CONFIG, &f) != FS_OK || f.is_dir || fs_open(fs, &f) != FS_OK) {
            say("No FujiNet CONFIG on the card");
            return false;
        }
    }
    game_size = (uint32_t)f.size;
    if (game_size == 0 || game_size > SPARE_AT - 64 * 1024) {
        say("Won't fit: %.21s", game_name);
        return false;
    }
    game = load(game_size);
    if (!game) {
        say("Can't read %.21s", game_name);
        return false;
    }
    a8_files_add("/GAME", game, game_size);
    // the machine: a 5200 for its cartridges, an 800XL for the rest, or a
    // 130XE for a game whose name asks for one ("Caribbean Treasure (130 XE)",
    // "Pang (320 XE)": the collections name them so) and for a cartridge
    // over 128 KB (Prince of Persia's 1 MB one wants the XE's memory)
    if (ext_is(b->path, ".a52") || (game_size >= 16 && a8_car_is_5200(game))) machine = A8_MACHINE_5200;
    if (name_has(game_name, "320")) a8_ram_kb = 320;
    else if (name_has(game_name, "130") || name_has(game_name, "XE)")) a8_ram_kb = 128;
    else if (ext_is(b->path, ".car") && game_size > 128 * 1024 + 16) a8_ram_kb = 128;   // the big new cartridges are made for XEs
    return true;
}

// ---- the FujiNet --------------------------------------------------------------------
// Its card and network work, between the Atari's frames: a few ms at a time
static void fuji_yield(void) { cvf_task(time_us_32()); }
static uint32_t fuji_end;
static void fuji_poll(void) { a8fuji_poll(fuji_end); }
// The FujiNet's work on a command the Atari waits for (the card, the
// network), for up to us. It gets what time a pass has to spare before the
// next TV frame, and a turn of its own (FUJI_TURN_US) in each pass that had
// none: a pass that takes its whole frame (a busy picture, a slow network
// read) would leave it nothing, and the Atari would wait in vain.
#define FUJI_TURN_US 2000
static void fuji_run(uint32_t us) {
    fuji_end = time_us_32() + us;
    on_emu_stack(fuji_poll);
}
#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#define spare true
#else
static bool spare = true;       // A8_NOSPARE=1 (the Mac's tests): no time to spare in any pass
#endif

// ---- the Atari --------------------------------------------------------------------
static bool started;
static void emu_start(void) { started = a8_start(machine, game != NULL, game == NULL); }
static void emu_frame(void) { a8_frame(true); }
static bool again;
static void emu_crash(void) { again = a8_handle_crash(game != NULL); }

// ---- the list for each TV frame ----------------------------------------------------
static uint8_t list[NESCV_LIST_MAX];
static size_t len;
static uint8_t psg[A8SND_MAX];
static int npsg;

static void silence(void) {
    static const uint8_t OFF[] = {0x9F, 0xBF, 0xDF, 0xFF};
    memcpy(psg, OFF, sizeof OFF);
    npsg = sizeof OFF;
}

// ---- the note: how it's going, on the menu's bottom line when RESET goes back ------
// "Pac-Man.xex XL 60/s 31p": the Atari's frames a second, and the pictures
// the TV got a second (30 or more is smooth)
static unsigned per_second = 60, pictures_second = 60;

static void note_status(void) {
    const char *m = a8_machine() == A8_MACHINE_5200 ? "5200" : a8_machine() == A8_MACHINE_800 ? "800"
                  : a8_ram_kb >= 128 ? "XE" : "XL";
    if (game) say("%.14s %s %u/s %up", game_name, m, per_second, pictures_second);
    else say("Atari BASIC %s %u/s %up", m, per_second, pictures_second);
}

int main(void) {
    static const cvf_config_t cfg = {gbkernel_bin, GBKERNEL_BIN_LEN, handoff_bin, HANDOFF_BIN_LEN};
    cvf_start(&cfg);
    cvd_start();
    say(NAME);
#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE  // (test/host's models have neither)
    cvheap_reserve();           // before the first malloc (the core's, fmemopen's)
    cvd_stack(emu_stack, EMU_STACK);
#endif
    bool ok = cvpsram_init();
    if (!ok) say("No PSRAM on this cart");
    fs = ok ? (fs_t *)(CVPSRAM_CACHED + FN_AT) : a8v_scratch(sizeof *fs);   // (a8fuji.c's state starts with it)
#ifdef FSRO_WSCRATCH
    if (ok) fs_set_scratch(CVPSRAM_CACHED + WSCRATCH_AT);     // (without it, nothing is written: no FujiNet)
#endif
    a8_files_clear();
    a8_spare = CVPSRAM_CACHED + SPARE_AT;
    if (ok) a8_roms_place(CVPSRAM_CACHED + ROMS_AT);
    if (ok) ok = game_load();
    cvf_task(time_us_32());     // (after each step that takes a while: the card's start, the ROMs, the Atari's)
    if (ok) bios_load();
    cvf_task(time_us_32());
    if (ok && a8fuji_size() <= FN_MAX) {
        a8fuji_init(CVPSRAM_CACHED + FN_AT, mounted, CVPSRAM_CACHED + psram_used, CVPSRAM_CACHED + SPARE_AT,
                    fuji_yield);
        if (fujinet) a8fuji_power_on();
        if (mounted) a8fuji_entry("/ATARI8");
        cvf_task(time_us_32());
    }
    if (ok) {
        on_emu_stack(emu_start);
        cvf_task(time_us_32());
        if (!started) say("Won't start: %.19s", a8_last_log[0] ? a8_last_log : game_name);
        ok = started;
    }
    a8v_init();
    a8snd_init();
    if (ok) note_status();
    cvusb_start();
    silence();

#if !(defined(PICO_ON_DEVICE) && PICO_ON_DEVICE)
    spare = !getenv("A8_NOSPARE");
#endif
    bool pending = false, fuji_turn = false;
    uint32_t seen = cvf_frames(), second_start = seen, frames = 0, pictures = 0;
    uint64_t index = 0;
    for (;;) {
        cvf_task(time_us_32());
        cvusb_task();
#if CVUSB_NET
        cvnet_poll();
#endif
        if (ok) a8fuji_task();      // the netstream's bytes, each pass
        cvkey_t k;
        while (cvusb_key(&k)) a8in_key(&k);
        // never drop a list: the encoder counts on each one it made
        if (pending && cvf_publish(list, len)) pending = false;
        if (pending) continue;
        const uint32_t tv = cvf_frames();
        if (tv == seen) {
            if (ok && spare && a8fuji_busy()) {     // the FujiNet's card and network work, until the next frame
                fuji_run(3000);
                fuji_turn = true;
            }
            continue;
        }
        const uint32_t passed = tv - seen;              // TV frames since the last pass: 2 or more, it was slow
        seen = tv;
        if (ok && !fuji_turn && a8fuji_busy()) fuji_run(FUJI_TURN_US);
        fuji_turn = false;

        if (ok) {
            uint8_t joy[2], fire[2], key[2];
            cvf_input(&joy[0], &fire[0], &key[0]);
            cvf_input2(&joy[1], &fire[1], &key[1]);
            a8in_frame(joy, fire, key);
            // The game keeps its speed: after a slow pass (a busy picture),
            // one frame more, without a picture, so the Atari still gets 60 a
            // second and only the pictures are fewer.
            for (int f = passed >= 2 ? 2 : 1; f > 0 && ok; f--) {
                const bool picture = f == 1 && a8v_wants();
                a8v_frame_start(picture);
                on_emu_stack(emu_frame);
                if (a8v_frame_end(index + 1, GTIA_COLBK)) {
                    index++;
                    pictures++;
                }
                if (a8_crashed) {
                    const unsigned pc = a8_crash_pc();
                    on_emu_stack(emu_crash);
                    if (!again) {
                        say("6502 crashed at %04X", pc);
                        ok = false;
                        silence();
                    }
                }
                frames++;
            }
            if (ok) npsg = a8snd_psg(POKEY_AUDF, POKEY_AUDC, POKEY_AUDCTL[0], psg);
        }
        len = a8v_list(psg, npsg, list);
        pending = true;

        if (seen - second_start >= 60) {            // the Atari's frames and the pictures in the last 60 TV frames
            per_second = frames;
            pictures_second = pictures;
            frames = pictures = 0;
            second_start = seen;
            if (ok) note_status();
        }
    }
}
