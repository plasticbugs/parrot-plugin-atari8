// SPDX-License-Identifier: GPL-3.0-only
// stubs.c: the rest of atari800 that its colours code calls, for mkpalette.c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "config.h"
#undef fopen
#undef fclose

void Atari800_ErrExit(void) { exit(1); }
double PLATFORM_Time(void) { return 0; }
void PLATFORM_Sleep(double s) { (void)s; }
FILE *a8_fopen(const char *path, const char *mode) { return fopen(path, mode); }
int a8_fclose(FILE *f) { return fclose(f); }
// cfg.c's
int CFG_MatchTextParameter(char const *param, char const * const cfg_strings[], int cfg_strings_size) {
    for (int i = 0; i < cfg_strings_size; i++)
        if (strcasecmp(param, cfg_strings[i]) == 0) return i;
    return -1;
}
