// SPDX-License-Identifier: GPL-3.0-only
// a8files.c: fopen() for the atari800 core, over files in memory.
//
// The core opens its ROMs, cartridges, executables and disk images with
// stdio. The plugin has read each one from the card already (main.c), so
// a8_fopen() gives a read-only stream over it (fmemopen). Any write fails,
// so the core treats disks as write-protected and never saves its config.
// Cartridges aren't copied: the core's image points at the file
// (A8_MapFile, the cartridge.c patch Pico2Atari8 made for its flash).
// After Pico2Atari8's a8_files.cpp (alijani1/Pico2Atari8, GPL-3.0).
// fmemopen() is POSIX 2008, which glibc declares only when asked. The
// console's model and the simulator build this file on Linux too.
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "a8files.h"
#include <string.h>

typedef struct {
    char name[16];
    const uint8_t *data;
    uint32_t size;
} a8_file_t;

#define FILES 16        // the game, the Atari's ROMs, the FujiNet's D1 to D8 (a8fuji.c)
static a8_file_t files[FILES];

void a8_files_clear(void) { memset(files, 0, sizeof files); }

static a8_file_t *find(const char *name) {
    for (int i = 0; i < FILES; i++)
        if (files[i].data && strcmp(files[i].name, name) == 0) return &files[i];
    return NULL;
}

bool a8_files_add(const char *name, const uint8_t *data, uint32_t size) {
    a8_file_t *f = find(name);
    for (int i = 0; !f && i < FILES; i++)
        if (!files[i].data) f = &files[i];
    if (!f || strlen(name) >= sizeof f->name) return false;
    strcpy(f->name, name);
    f->data = data;
    f->size = size;
    return true;
}

bool a8_files_have(const char *name) { return find(name) != NULL; }

bool a8_files_get(const char *name, const uint8_t **data, uint32_t *size) {
    const a8_file_t *f = find(name);
    if (!f) return false;
    *data = f->data;
    *size = f->size;
    return true;
}

static FILE *buffered;          // the stream with the buffer: the first one open
static char buffer[64];

FILE *a8_fopen(const char *path, const char *mode) {
    if (!path || !mode || strchr(mode, 'w') || strchr(mode, 'a') || strchr(mode, '+')) return NULL;
    const a8_file_t *f = find(path);
    if (!f || !f->size) return NULL;
    FILE *fp = fmemopen((void *)f->data, f->size, "rb");
    // unbuffered: the bytes are in memory already, and a buffer would be 1 KB
    // of the heap for each open file (the FujiNet's drives have up to 8)
    // but the first one open (the game) has a small one: the core reads an
    // executable a byte at a time, and each unbuffered byte makes newlib go
    // through every stream, which took 40 ms of some frames
    if (fp && !buffered) {
        buffered = fp;
        setvbuf(fp, buffer, _IOFBF, sizeof buffer);
    } else if (fp) {
        setvbuf(fp, NULL, _IONBF, 0);
    }
    return fp;
}

int a8_fclose(FILE *f) {
    if (!f) return 0;
    const int r = fclose(f);
    if (f == buffered) buffered = NULL;
    return r;
}

// cartridge.c (A8_MAPPED_CARTS): the file's bytes where they are
const unsigned char *A8_MapFile(const char *filename, int *len) {
    const a8_file_t *f = find(filename);
    if (!f) return NULL;
    *len = (int)f->size;
    return f->data;
}

int A8_IsMapped(const void *p) {
    const uint8_t *q = p;
    for (int i = 0; i < FILES; i++)
        if (files[i].data && q >= files[i].data && q < files[i].data + files[i].size) return 1;
    return 0;
}
