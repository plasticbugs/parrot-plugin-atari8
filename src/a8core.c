// SPDX-License-Identifier: GPL-3.0-only
// a8core.c: small stand-ins for four of atari800's files, which the
// plugin doesn't build, to fit the cart's RAM (VENDORED.md):
//
// - colours.c (and colours_ntsc.c, colours_pal.c, colours_external.c):
//   the palette is worked out once, on a computer, by tools/a8palette
//   (atari800's NTSC palette, its "vibrant" preset, as Pico2Atari8 uses),
//   so the cart needs none of that code or its double-precision maths.
// - cfg.c: there is no configuration file to read or write.
// - rtime.c: no R-Time 8 clock cartridge (it would need the date).
#include "config.h"
#include <string.h>
#include <strings.h>
#include "atari.h"
#include "cfg.h"
#include "colours.h"
#include "rtime.h"
#include "a8palette.h"

// ---- colours.c ------------------------------------------------------------------
int Colours_table[256];
void Colours_PreInitialise(void) { memcpy(Colours_table, a8_ntsc_palette, sizeof Colours_table); }
int Colours_Initialise(int *argc, char *argv[]) {
    (void)argc;
    (void)argv;
    Colours_PreInitialise();
    return TRUE;
}
void Colours_SetVideoSystem(int mode) {
    (void)mode;
    Colours_PreInitialise();
}

// ---- cfg.c ----------------------------------------------------------------------
int CFG_save_on_exit = FALSE;
char CFG_data_dir[FILENAME_MAX];
int CFG_LoadConfig(const char *alternate_config_filename) {
    (void)alternate_config_filename;
    return TRUE;                // as if read: atari800 then doesn't try to write one
}
int CFG_WriteConfig(void) { return FALSE; }
int CFG_MatchTextParameter(char const *param, char const *const cfg_strings[], int cfg_strings_size) {
    for (int i = 0; i < cfg_strings_size; i++)
        if (strcasecmp(param, cfg_strings[i]) == 0) return i;
    return -1;
}

// ---- rtime.c --------------------------------------------------------------------
int RTIME_enabled = 0;
int RTIME_Initialise(int *argc, char *argv[]) {
    (void)argc;
    (void)argv;
    return TRUE;
}
UBYTE RTIME_GetByte(void) { return 0xff; }
void RTIME_PutByte(UBYTE byte) { (void)byte; }
