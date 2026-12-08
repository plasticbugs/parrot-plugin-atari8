// SPDX-License-Identifier: GPL-3.0-only
// mkpalette.c: atari800's NTSC palette, the "vibrant" preset Pico2Atari8
// uses, worked out on this computer by atari800's own colours code and
// written as src/a8palette.h. The plugin then needs none of that code,
// or the double-precision maths it takes, on the cart. (build.sh runs it.)
#include <stdio.h>
#include "config.h"
#include "atari.h"
#include "colours.h"

// what colours.c needs from the rest of atari800
int Atari800_tv_mode = Atari800_TV_NTSC;
void Log_print(const char *format, ...) { (void)format; }

int main(void) {
    static char arg0[] = "mkpalette", preset[] = "-colors-preset", vibrant[] = "vibrant";
    char *argv[] = {arg0, preset, vibrant, NULL};
    int argc = 3;
    Colours_PreInitialise();
    if (!Colours_Initialise(&argc, argv)) return 1;
    Colours_SetVideoSystem(Atari800_TV_NTSC);
    printf("// a8palette.h: atari800's NTSC palette (its \"vibrant\" preset), 0xRRGGBB,\n"
           "// as tools/a8palette/build.sh makes it. Don't edit: run that.\n"
           "#pragma once\n\nstatic const int a8_ntsc_palette[256] = {\n");
    for (int i = 0; i < 256; i++)
        printf("%s0x%06X,%s", i % 8 ? " " : "    ", Colours_table[i] & 0xFFFFFF, i % 8 == 7 ? "\n" : "");
    printf("};\n");
    return 0;
}
