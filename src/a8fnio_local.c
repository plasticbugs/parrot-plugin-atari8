// SPDX-License-Identifier: GPL-3.0-only
// a8fnio_local.c: stand-ins behind a8fnio.h, for a build without the
// cart's Wi-Fi adapter (NET).
//
// A host is the card's folder /FujiNet/Hosts/<host name>/: a disk there is
// "downloaded" from it as it would be from the server. A network unit is an
// echo: what N: is sent (W) comes back (R), with its count in the status
// (S), until it's closed (C) or opened again (O). Any other command gets
// FujiNet's "not implemented" (146). There's no netstream. A build with
// NET has a8fnio_net.c in this file's place.
#include "cvusb.h"
#if !CVUSB_NET
#include <stdio.h>
#include <string.h>

#include "cvsd.h"             // (and fsro.h)
#include "a8fnio.h"
#include "a8fuji.h"

#define ECHO 512

typedef struct {
    fs_dir_t dir;                   // the folder fnio_dir() is going through
    char at[300];                   // its path, and the entry it's on
    uint32_t next;
    bool open_dir;
    char path[300];
    bool getting;                   // fnio_get()'s file, and how far
    char get_path[300];
    fs_file_t get_file;
    uint8_t *get_to;
    uint32_t get_size, get_at;
    struct unit_s {
        bool open;
        uint16_t n;
        uint8_t d[ECHO];
    } unit[8];
} local_t;
static local_t *L;

void fnio_init(void *mem) {
    L = mem;
    memset(L, 0, sizeof *L);
}
uint32_t fnio_size(void) { return sizeof(local_t); }

// "/FujiNet/Hosts/<host><path>", or NULL if it won't fit
static const char *where(const char *host, const char *path) {
    const int n = snprintf(L->path, sizeof L->path, "/FujiNet/Hosts/%s%s%s", host, path[0] == '/' ? "" : "/", path);
    if (n <= 0 || n >= (int)sizeof L->path) return NULL;
    size_t k = strlen(L->path);
    if (k > 1 && L->path[k - 1] == '/') L->path[k - 1] = 0;
    return L->path;
}

int fnio_host(const char *host) {
    fs_t *fs = a8fuji_fs();
    if (!fs) return FNIO_OFFLINE;
    fs_file_t e;
    const char *p = where(host, "/");
    return p && fs_find(fs, p, &e) == FS_OK && e.is_dir ? FNIO_OK : FNIO_NONE;
}

int fnio_stat(const char *host, const char *path, fnio_stat_t *st) {
    fs_t *fs = a8fuji_fs();
    if (!fs) return FNIO_OFFLINE;
    fs_file_t e;
    if (fnio_host(host) != FNIO_OK) return FNIO_OFFLINE;       // (no folder: the server is out of reach)
    const char *p = where(host, path);
    if (!p || fs_find(fs, p, &e) != FS_OK) return FNIO_NONE;
    st->size = e.is_dir ? 0 : (uint32_t)e.size;
    st->mtime = 0;                  // (the card's times aren't read: a copy is checked by its size)
    st->dir = e.is_dir;
    return FNIO_OK;
}

// A "download": 16 sectors a call, as the adapter's would come a piece at a time
int fnio_get(const char *host, const char *path, uint8_t *to, uint32_t max, uint32_t *got) {
    fs_t *fs = a8fuji_fs();
    if (!fs) return FNIO_OFFLINE;
    const char *p = where(host, path);
    if (!p) return FNIO_NONE;
    if (!L->getting || L->get_to != to || strcmp(L->get_path, p) != 0) {     // a new one
        fs_file_t e;
        L->getting = false;
        if (fs_find(fs, p, &e) != FS_OK || e.is_dir) return FNIO_NONE;
        if (e.size > max) return FNIO_ERR;
        snprintf(L->get_path, sizeof L->get_path, "%s", p);
        L->get_file = e;
        L->get_to = to;
        L->get_size = (uint32_t)e.size;
        L->get_at = 0;
        L->getting = true;
    }
    if (fs_open(fs, &L->get_file) != FS_OK) {       // (each call: the FujiNet uses the card between them)
        L->getting = false;
        return FNIO_ERR;
    }
    uint8_t *sec = a8fuji_sector();
    for (int k = 0; k < 16 && L->get_at < L->get_size; k++) {
        const uint32_t lba = fs_lba(fs, L->get_at / 512);
        if (!lba || !a8fuji_read(lba, sec)) {
            L->getting = false;
            return FNIO_ERR;
        }
        const uint32_t n = L->get_size - L->get_at < 512 ? L->get_size - L->get_at : 512;
        memcpy(to + L->get_at, sec, n);
        L->get_at += n;
    }
    if (L->get_at < L->get_size) return FNIO_BUSY;
    L->getting = false;
    *got = L->get_size;
    return FNIO_OK;
}

int fnio_dir(const char *host, const char *path, uint32_t k, fnio_ent_t *e) {
    fs_t *fs = a8fuji_fs();
    if (!fs) return FNIO_OFFLINE;
    const char *p = where(host, path);
    if (!p) return FNIO_NONE;
    if (!L->open_dir || k != L->next || strcmp(p, L->at) != 0) {      // from the top
        if (fs_dir_open_path(fs, &L->dir, p) != FS_OK) {
            L->open_dir = false;
            return FNIO_NONE;
        }
        strcpy(L->at, p);
        L->open_dir = true;
        L->next = 0;
    }
    for (;;) {
        fs_file_t f;
        const int r = fs_dir_next(fs, &L->dir, &f);
        if (r <= 0) {
            L->open_dir = false;
            return r == 0 ? FNIO_NONE : FNIO_ERR;
        }
        if (L->next++ < k) continue;
        snprintf(e->name, sizeof e->name, "%.127s", L->dir.lname);
        e->size = f.is_dir ? 0 : (uint32_t)f.size;
        e->mtime = 0;
        e->dir = f.is_dir;
        return FNIO_OK;
    }
}

int fnio_net(uint8_t unit, uint8_t cmd, uint8_t aux1, uint8_t aux2, const uint8_t *data, uint16_t len,
             uint8_t *reply, uint16_t want, uint16_t *got, bool *ack, uint8_t *status) {
    *got = 0;
    *ack = unit >= 0x71 && unit <= 0x78;
    *status = 1;
    if (!*ack) return FNIO_OK;
    struct unit_s *u = &L->unit[unit - 0x71];
    const uint16_t n = (uint16_t)(aux1 | aux2 << 8);
    switch (cmd) {
    case 'O':                       // open: the devicespec ("N:ECHO://"): anything goes
        u->open = true;
        u->n = 0;
        break;
    case 'C':
        u->open = false;
        u->n = 0;
        break;
    case 'W':                       // what's written comes back
        if (!u->open || n > len || u->n + n > ECHO) {
            *status = 144;
            break;
        }
        memcpy(u->d + u->n, data, n);
        u->n += n;
        break;
    case 'R': {
        if (!u->open || n > want || n > u->n) {
            *status = 144;
            break;
        }
        memcpy(reply, u->d, n);
        memmove(u->d, u->d + n, u->n - n);
        u->n -= n;
        *got = n;
        break;
    }
    case 'S':                       // waiting bytes, connected, the last error (1: none)
        if (want < 4) {
            *status = 144;
            break;
        }
        reply[0] = (uint8_t)u->n;
        reply[1] = (uint8_t)(u->n >> 8);
        reply[2] = u->open;
        reply[3] = 1;
        *got = 4;
        break;
    default:
        *status = 146;
        break;
    }
    return FNIO_OK;
}

// The netstream: no network to stream to
int fnio_stream_open(uint8_t unit, const char *spec, bool reg) {
    (void)unit, (void)spec, (void)reg;
    return FNIO_OFFLINE;
}
int fnio_stream_pump(const uint8_t *out, uint16_t n, uint16_t *took, uint8_t *in, uint16_t room, uint16_t *gave) {
    (void)out, (void)in, (void)room;
    *took = n;
    *gave = 0;
    return FNIO_ERR;
}
void fnio_stream_close(void) {}

// No adapter: nothing known
int fnio_wifi(fnio_wifi_t *w) {
    memset(w, 0, sizeof *w);
    return FNIO_OK;
}

void fnio_cancel(void) { L->open_dir = L->getting = false; }

void fnio_reset(void) {
    fnio_cancel();
    for (int i = 0; i < 8; i++) L->unit[i].open = false, L->unit[i].n = 0;
}
#endif
