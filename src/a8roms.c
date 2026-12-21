// SPDX-License-Identifier: GPL-3.0-only
// a8roms.c: AltirraOS (800 and XL), Altirra BASIC and the 5200's OS, built
// in at no cost in RAM.
//
// atari800 only ever copies a ROM image into the Atari's memory, so the
// images can live in the PSRAM. They reach it inside the plugin's own image:
// as the first 36 KB of MEMORY_mem, the Atari's 64 KB, which the image
// holds anyway (A8_ROM_POOL: memory.c leaves MEMORY_mem to this file).
// a8_roms_place() copies them to the PSRAM and clears those 36 KB, as they
// were before, and only then does the Atari start. Before, the images were
// 36 KB of the RAM's constants on top of the 64 KB.
//
// The images are Avery Lee's (vendor/atari800/src/roms/*.inc, under the
// notice at the top of each).
#include <string.h>
#include "atari.h"
#include "memory.h"
#include "sysrom.h"
#include "a8plat.h"

#define XL_AT    0x0000     // 16 KB
#define OS800_AT 0x4000     // 10 KB
#define BASIC_AT 0x6800     // 8 KB
#define OS5200_AT 0x8800    // 2 KB
_Static_assert(OS5200_AT + 0x800 == A8_ROMS_SIZE, "the four images, end to end");

UBYTE MEMORY_mem[65536 + 2] __attribute__((aligned(4))) = {
#include "roms/altirraos_xl.inc"
    ,
#include "roms/altirraos_800.inc"
    ,
#include "roms/altirra_basic.inc"
    ,
#include "roms/altirra_5200_os.inc"
};

static const uint8_t *placed;

const uint8_t *a8_roms_place(uint8_t *to) {
    if (placed) return placed;          // once: after it, MEMORY_mem is the Atari's
    memcpy(to, MEMORY_mem, A8_ROMS_SIZE);
    memset(MEMORY_mem, 0, A8_ROMS_SIZE);
    SYSROM_A8_BuiltIn(to + OS800_AT, to + XL_AT, to + OS5200_AT, to + BASIC_AT);
    placed = to;
    return placed;
}
