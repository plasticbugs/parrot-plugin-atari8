/* config.h - atari800 build configuration for the Parrot Cart plugin.
 *
 * Upstream generates this with autoconf. This one started as Pico2Atari8's
 * (RP2350, no OS): it keeps the emulation core (CPU, ANTIC, GTIA, POKEY,
 * PIA, SIO, cartridges, the XEX loader) and leaves out the monitor, the
 * text UI, H:/R: host devices, recording and PBI devices.
 *
 * Changed for the cart (../VENDORED.md):
 * - no SOUND: the console plays POKEY's channels on its own sound chip, so
 *   the plugin reads POKEY's registers once a frame (src/a8sound.c) and
 *   POKEY's samples are never made.
 * - fopen() is the plugin's (src/a8files.c): every file the core opens is
 *   one the plugin has read from the card into memory already.
 * - A8_SPARE_RAM: the ROM images and the RAM hidden under ROM, which are
 *   only copied in and out of the 6502's 64 KB, POKEY's 16 KB table of
 *   random bits and ANTIC's artifacting tables (never on) live in the PSRAM.
 * - A8_ROM_POOL: AltirraOS, Altirra BASIC and the 5200's OS come in the
 *   plugin's image as the first 36 KB of MEMORY_mem (src/a8roms.c), which
 *   the plugin copies to the PSRAM before the Atari starts, so they take
 *   no RAM of their own.
 * - A8_LINE_HOOK: ANTIC hands each line over as soon as it has drawn it
 *   (src/a8video.c), so the 92 KB frame buffer isn't needed.
 * - A8_FUJINET: a FujiNet on the serial port, devices $70 to $78
 *   (src/a8fuji.c), through the SIO patch and the serial port's own path.
 * - A8_HELP 0: no -help text in the RAM (each module's -help branch is
 *   dead code, so its strings are left out).
 * The platform layer (PLATFORM_*) is src/a8plat.c.
 */
#ifndef CONFIG_H_
#define CONFIG_H_

#define PACKAGE_VERSION "parrotcart-atari8"

/* --- features ---------------------------------------------------------- */
#define SUPPORTS_PLATFORM_TIME 1    /* PLATFORM_Time / PLATFORM_Sleep: a8plat.c */
#define SUPPORTS_PLATFORM_SLEEP 1
#define NO_YPOS_BREAK_FLICKER 1
#define NO_SIMPLE_PAL_BLENDING 1
#define PAGED_ATTRIB 1              /* 256 page handlers instead of a 64 KB attribute table */
#define EMUOS_ALTIRRA 1             /* built-in AltirraOS / Altirra BASIC / 5200 OS (roms/) */
#define A8_POT_INPUT 1              /* 5200 analog sticks: Atari_POT() in a8plat.c (input.c patch) */
#define A8_MAPPED_CARTS 1           /* cartridge images stay where the plugin loaded them (cartridge.c patch) */
#define A8_LINE_HOOK 1              /* each line to the platform as it's drawn, no frame buffer (antic.c patch) */
#define A8_FUJINET 1                /* the FujiNet's devices $70-$78 answer through src/a8fuji.c (sio.c, pokey.c) */
#define A8_SOUND_HOOK 1             /* writes to POKEY's sound registers and the speaker go to src/a8pcm.c (pokey.c, gtia.c) */
#define A8_HELP 0                   /* no -help text: the -help branches (atari.c and 7 modules) are dead code */
#define A8_NO_ARTIF 1               /* no artifacting (it's never turned on): its drawing functions are dead code (antic.c) */
#define A8_NO_CART_NAMES 1          /* the cartridge types' names are left out (cartridge_info.c) */
#define A8_ROM_POOL 1               /* the built-in ROMs start in MEMORY_mem, src/a8roms.c (sysrom.c, memory.c) */
#define A8_SPARE_RAM 1              /* ROM images, RAM hidden under ROM, POKEY's poly17, artifacting tables in the PSRAM (memory.c, pokey.c, antic.c) */

/* --- C library ---------------------------------------------------------- */
#define HAVE_STDINT_H 1
#define HAVE_ERRNO_H 1
#define HAVE_STRNCPY 1
#define HAVE_STRCASECMP 1
#define HAVE_STRSTR 1
#define HAVE_STRERROR 1
#define HAVE_VSNPRINTF 1
#define HAVE_REWIND 1
#define HAVE_FFLUSH 1
#define HAVE_ROUND 1
#define HAVE_STRINGS_H 1

/* --- Path buffers --------------------------------------------------------
 * The core sizes every path buffer by FILENAME_MAX (newlib's is 1 KB, about
 * 45 KB of static buffers and more on the stack). The plugin's paths are
 * short names it makes itself ("/GAME", "/OSXL"), so 64 is plenty. Every
 * file that uses FILENAME_MAX includes this header first. */
#include <stdio.h>
#undef FILENAME_MAX
#define FILENAME_MAX 64

/* --- files ---------------------------------------------------------------
 * The core reads ROMs, games and disks with stdio. The plugin has loaded
 * each file into memory already, and a8_fopen() gives a stream over it,
 * read only (src/a8files.c). */
FILE *a8_fopen(const char *path, const char *mode);
int a8_fclose(FILE *f);
#define fopen(p, m) a8_fopen((p), (m))
#define fclose(f) a8_fclose(f)

/* --- sound ---------------------------------------------------------------
 * A write to one of POKEY's sound registers (AUDF1 to AUDCTL, STIMER and
 * SKCTL, by its offset) or to CONSOL's speaker bit, as it's made
 * (src/a8pcm.c, which works out when from ANTIC_CPU_CLOCK). */
#define A8_SOUND_SPEAKER 0x1f
void A8_SoundWrite(int reg, int byte);

/* Code that runs every scanline. The plugin runs from RAM, so this is
 * empty; it's kept from Pico2Atari8, where it mattered. */
#define A8_RAM

#endif /* CONFIG_H_ */
