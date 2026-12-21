// cvappkey.h -- FujiNet app keys on the card, the same files the cart's
// ColecoVision games plugin (1.3.0) answers the Fuji device's app key
// commands ($DB-$DE) from. A plugin that sets a key here (a lobby writing
// the player's name or the room a game is to join), or one that answers a
// FujiNet game's own app key commands (an emulator), reads and writes the
// same files, so all of them see the same settings.
//
// A key is a file: /FujiNet/Settings/CCCCAAKK.key, creator (16 bits), app
// and key (8 bits each) in lower-case hex, the way a FujiNet keeps them in
// /FujiNet on its own card. The file holds the key's bytes and nothing
// else (no length, no end mark), 64 at most. A key that isn't there reads
// as no bytes, which is what a FujiNet answers too.
//
// The keys every FujiNet lobby shares (creator 1, app 1):
//   key 0           the player's name: 2-8 characters, A-Z and 0-9
//   key N           for the game of type N (FujiBlast 16, M.U.L.E. 17,
//                   FujiBarrage 19, ...), the server URL of the room picked
//                   in the lobby, e.g. "tcp://fujinet.online:9910/?table=blast1"
// Games keep their own settings under other creators.
//
// The card: fs is fsro's (../sdplayer/fsro.h), mounted with writes for
// cvak_write (cvsd_open_launched(..., true, ...), or fs_mount and
// fs_set_writer); sec is 512 bytes of the caller's. Both calls use fs's
// open file (fs_open), so not while something else has a file open on fs
// (cvnet_get_file, say). Header only: include it in one C file or several.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../sdplayer/fsro.h"

#define CVAK_DIR      "/FujiNet/Settings"
#define CVAK_MAX      64                   // a key's bytes, at most
#define CVAK_LOBBY_CREATOR 0x0001u         // the lobby's shared keys: creator 1, app 1
#define CVAK_LOBBY_APP     0x01u
#define CVAK_KEY_NAME      0x00u           // ...key 0: the player's name

// the key's file name, "CCCCAAKK.key" (ext "key"; the write uses "new" for its own)
static inline void cvak_name(char out[16], uint16_t creator, uint8_t app, uint8_t key, const char *ext) {
    snprintf(out, 16, "%04x%02x%02x.%s", creator, app, key, ext);
}

static inline int cvak_u16(uint16_t *u, const char *s) {
    int n = 0;
    while (s[n]) { u[n] = (uint8_t)s[n]; n++; }
    return n;
}

// Read a key into buf (max bytes at most). Returns its length (0-64; the
// file's first max bytes if it is longer), FS_ENOFILE if it isn't there
// (nor /FujiNet/Settings), or another FS_* error from the card.
static inline int cvak_read(fs_t *fs, uint8_t *sec, uint16_t creator, uint8_t app, uint8_t key, uint8_t *buf, int max) {
    char name[16], path[48];
    cvak_name(name, creator, app, key, "key");
    snprintf(path, sizeof path, CVAK_DIR "/%s", name);
    fs_file_t e;
    int r = fs_find(fs, path, &e);
    if (r == FS_ENOTDIR) return FS_ENOFILE;
    if (r != FS_OK) return r;
    if (e.is_dir) return FS_ENOFILE;
    if (max > CVAK_MAX) max = CVAK_MAX;
    const int n = e.size < (uint64_t)max ? (int)e.size : max;
    if (n <= 0) return 0;
    uint32_t lba;
    if ((r = fs_open(fs, &e)) != FS_OK) return r;
    if (!(lba = fs_lba(fs, 0)) || !fs->read(lba, sec)) return FS_EIO;
    memcpy(buf, sec, (size_t)n);
    return n;
}

// Write a key: n bytes (0-64; 0 leaves an empty file, which reads as no
// bytes). /FujiNet and /FujiNet/Settings are made if they aren't there.
// A key of the same length keeps its file (its sector written again);
// otherwise the new one is made as CCCCAAKK.new, written, the old deleted
// and the new renamed (fsro never changes a file's size), so a write cut
// short by the power leaves the old key or the new one, never half of one.
// Returns FS_OK or an FS_* error (FS_ENOWRITE: fs has no writer; FS_ENAME:
// n out of range).
static inline int cvak_write(fs_t *fs, uint8_t *sec, uint16_t creator, uint8_t app, uint8_t key, const uint8_t *buf, int n) {
    uint16_t u[24], to[16];
    fs_file_t d, e;
    bool made;
    int r;
    if (n < 0 || n > CVAK_MAX) return FS_ENAME;
    if (!fs->write) return FS_ENOWRITE;
    if ((r = fs_mkdir(fs, "/", u, cvak_u16(u, "FujiNet"), &d, &made)) != FS_OK ||
        (r = fs_mkdir(fs, "/FujiNet", u, cvak_u16(u, "Settings"), &d, &made)) != FS_OK) return r;
    char name[16], tmp[16], path[48];
    cvak_name(name, creator, app, key, "key");
    cvak_name(tmp, creator, app, key, "new");
    snprintf(path, sizeof path, CVAK_DIR "/%s", name);
    const bool had = fs_find(fs, path, &e) == FS_OK && !e.is_dir;
    memset(sec, 0, 512);
    if (n) memcpy(sec, buf, (size_t)n);
    if (had && e.size == (uint64_t)n) {    // the same length: its sector rewritten
        if (n == 0) return FS_OK;
        if ((r = fs_open(fs, &e)) != FS_OK) return r;
        return fs_write_sec(fs, 0, sec);
    }
    r = fs_delete(fs, CVAK_DIR, u, cvak_u16(u, tmp));   // (one a cut write left)
    if (r != FS_OK && r != FS_ENOFILE) return r;
    if (n == 0) r = fs_create_empty(fs, CVAK_DIR, u, cvak_u16(u, tmp), &e, &made);
    else r = fs_create(fs, CVAK_DIR, u, cvak_u16(u, tmp), (uint32_t)n, &e, &made);
    if (r != FS_OK) return r;
    if (n && ((r = fs_open(fs, &e)) != FS_OK || (r = fs_write_sec(fs, 0, sec)) != FS_OK)) return r;
    if (had && (r = fs_delete(fs, CVAK_DIR, u, cvak_u16(u, name))) != FS_OK) return r;
    return fs_rename(fs, CVAK_DIR, u, cvak_u16(u, tmp), to, cvak_u16(to, name));
}
