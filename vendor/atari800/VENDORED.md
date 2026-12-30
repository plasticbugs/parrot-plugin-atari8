# Where this came from

`src/` and `COPYING` are atari800's core, as Pico2Atari8 vendored it in its
`lib/atari800` (<https://github.com/alijani1/Pico2Atari8>, commit
8bd8b0bfdbaaf389925ee28a744834643a63e28e). Pico2Atari8 took it from
atari800 (<https://github.com/atari800/atari800>) at the commit in
`UPSTREAM_COMMIT`. Pico2Atari8's `library.json` was left out.

atari800 is GPL-2.0-or-later (`COPYING`). AltirraOS and Altirra BASIC, in
`src/roms/`, are by Avery Lee, under the notice at the top of each file.

## Pico2Atari8's changes to atari800

Pico2Atari8 took `src/` from atari800 (see `UPSTREAM_COMMIT`) and changed
these files. Its `config.h` was its own (upstream generates it with
autoconf).

| File | Change |
|---|---|
| `sysrom.c` | `SYSROM_FindInDir`: returns FALSE without `HAVE_DIRENT_H` (no directories to scan) |
| `sio.c` | `DataBuffer`: 1 KB instead of 64 KB unless `NETSIO` (the 64 KB is for FujiNet; disk sectors are at most 512 bytes) |
| `log.c` | not built: `Log_print` / `Log_flushlog` are in `src/a8_platform.c` (upstream's keeps an 8 KB buffer on the stack and prints with printf; ours sends lines to the serial monitor) |
| `cartridge.c` | with `A8_MAPPED_CARTS`, cartridge images point straight at the file when the platform can map it (`A8_MapFile`; the ROM drive is memory-mapped flash) instead of a malloc copy, and such images are never freed (`A8_IsMapped`) |
| `input.c`, `input.h` | with `A8_POT_INPUT`, the 5200's analog sticks come from the platform's `Atari_POT()` (upstream does this only for `DREAMCAST`); a stick at the centre still falls back to the digital directions |
| `pokeysnd.c` | with `A8_SKIP_HIGH_TONES` (classic engine): a pure tone faster than the sample rate is held at its average, half its volume, instead of every edge being emulated (games park silent channels at AUDF 0, ~32 kHz: thousands of events a frame, and a 9.9 kHz alias whine). Channels in a high-pass filter pair (1/3, 2/4 with the filter on) are never parked, since the filter latches their flip-flop; a parked channel resumes with its flip-flop at 1; and `catch_up()` at each register write moves every counter on together, so a channel started after all four were parked doesn't work off the parked time an event at a time (up to 338,000 events in one frame) |
| `pokeysnd.c` | with `A8_FIXED_SYNC`: `Generate_sync_rf`, run on every POKEY write, keeps its sample position in 16.16 fixed point instead of doubles and `modf` (the RP2350 has no double-precision FPU; games that write POKEY ~1240 times a frame took the Pico past its frame time) |

## This plugin's changes

| File | Change |
|---|---|
| `config.h` | rewritten for the cart: no `SOUND` (POKEY's registers become the console's sound instead), our own `fopen` (`a8_fopen`, files from memory), `A8_LINE_HOOK` and `A8_SPARE_RAM` below |
| `antic.c` | with `A8_LINE_HOOK`, each line ANTIC finishes goes to `A8_LineDone()` (the plugin's `src/a8video.c`) instead of moving down a 384 x 240 screen, so the screen is one line long. It says 2, not 1, for a playfield line of ANTIC's mode F with GTIA's modes off (320-pixel graphics) |
| `antic.c`, `config.h` | with `A8_NO_ARTIF`, the artifacting code is left out (it was never on) |
| `pokey.c`, `gtia.c`, `config.h` | with `A8_SOUND_HOOK`, each write to POKEY's sound registers, and to the console speaker, goes to `A8_SoundWrite()` (the plugin's `src/a8pcm.c`) |
| `cartridge_info.c`, `config.h` | with `A8_NO_CART_NAMES`, the cartridge types' names are left out (nothing shows them) |
| `antic.c` | with `A8_SPARE_RAM`, the artifacting tables (6 KB) are in memory the plugin gives (`ANTIC_A8_spare`, in the PSRAM) |
| `memory.c`, `memory.h` | with `A8_SPARE_RAM`, the OS, BASIC and XEGS ROM images, the RAM under them, the self-test's and the XE's extra RAM are in memory the plugin gives (`MEMORY_A8_Place()`, in the PSRAM) instead of arrays and `malloc` |
| `cpu.c` | Pico2Atari8's `section` attributes through `A8_SECTION()`, which leaves them out on a Mac (Mach-O section names need a segment; the Mac builds are the console models and the simulator) |
| `atari.c` | `memset(MEMORY_os, 0, 16384)`: `MEMORY_os` can be a pointer now |
| `roms/` | AltirraOS (800, XL), Altirra BASIC and the 5200 OS are byte lists, `*.inc`, with each file's notice, instead of `*.c` and `*.h` arrays: `src/a8roms.c` puts them at the start of `MEMORY_mem` (`A8_ROM_POOL`). The bytes are the same (CRC-32: XL 5890ae8e, 800 01554788, BASIC 3a961990, 5200 fdb1fe1f) |
| `sysrom.c`, `sysrom.h` | with `A8_ROM_POOL`, the built-in ROMs' data is set by `SYSROM_A8_BuiltIn()` (the platform's copies, in the PSRAM) |
| `memory.c` | with `A8_ROM_POOL`, `MEMORY_mem` is the platform's (`src/a8roms.c`) and `MEMORY_GetCharset` reads the 5200 OS through `SYSROM_roms` |
| `pokey.c`, `pokey.h` | with `A8_SPARE_RAM`, the 17-bit noise table (16 KB) is in memory the plugin gives (`POKEY_poly17_lookup`) |
| `memory.c`, `memory.h` | with `A8_SPARE_RAM`, the XL's MapRAM (2 KB) is in memory the plugin gives (`MEMORY_A8_PlaceMapRAM()`, in the PSRAM) instead of `malloc`, and isn't freed |
| `sio.c`, `sio.h` | with `A8_FUJINET`, devices `$70` to `$78` (the FujiNet) and `$45` (its clock) go to the plugin's `src/a8fuji.c`: through the SIO patch (`A8_FujiSIOV()`: the 6502 stays at `$E459`, one call a line, until the answer is in) and through the serial port's own path (`Fuji_Command_Frame()`, the data frame both ways, and `SIO_A8_Hold()` while the answer isn't ready). Both paths call `A8_FujiBoot()` when D1's status or first sector is asked for (a boot), so the FujiNet's boot disk can boot again |
| `pokey.c` | with `A8_FUJINET`, a byte for the serial port waits a line while `SIO_A8_Hold()` says the FujiNet's answer isn't ready |
| `pokey.c` | with `A8_FUJINET`, the FujiNet's netstream: while `A8_FujiStreamOn`, a byte written to SEROUT goes to `A8_FujiStreamOut()`, its output-ready and transmit-done IRQs timed by AUDF3 (`POKEY_serial_byte_delay()`, upstream's `NETSIO` formula, now built for `A8_FUJINET` too), and the stream's bytes come into SERIN at that speed, each once the Atari has taken the last one (its serial input IRQ enabled and none pending), from `A8_FujiStreamWaiting()` and `A8_FujiStreamIn()` |
| `pia.c` | with `A8_FUJINET`, the motor line (CA2) turning on or off goes to `A8_FujiMotor()` |
| `sio.c`, `sio.h` | with `A8_FUJINET`, each command frame (the command line going on, and each call through the SIO patch) goes to `A8_FujiCommandFrame()`, which ends the netstream if the motor is on, as on a FujiNet; and the netstream's hooks are declared in `sio.h` |
| `config.h` | `A8_FUJINET` and `A8_HELP` (0) |
| `atari.c`, `antic.c`, `artifact.c`, `cartridge.c`, `cassette.c`, `input.c`, `screen.c`, `sysrom.c` | each `-help` branch is `if (A8_HELP && ...)`, so with `A8_HELP` 0 its text is left out (about 4.7 KB of RAM: the plugin has no command line to ask for it) |

Not built: `pokeysnd.c`, `mzpokeysnd.c` (sound), `colours*.c` (the palette is
`src/a8palette.h`, made by `tools/a8palette` from these files), `cfg.c` and
`rtime.c` (stand-ins in `src/a8core.c`).
