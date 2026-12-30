// SPDX-License-Identifier: GPL-3.0-only
// a8set.c: each game's choices (a8set.h), in /ATARI8/SETTINGS.SAV.
//
// The file is the Commodore 64 plugin's PALNTSC.SAV with other bits (its
// palntsc.c): 8 pairs of sectors. A game's pair is picked by its path, and
// each sector of a pair is a whole table of up to 62 games, the newest
// first, with a count and a sum. A save writes the new table over the
// pair's older sector, one sector and nothing else. So a write cut short
// spoils only that one, and the other still has every choice but the new
// one. A full table loses its oldest game. The file is 8 KB, made with the
// first choice saved, and never grows.
#include "a8set.h"

#include <string.h>

#define FOLDER  "ATARI8"
#define NAME    "SETTINGS.SAV"
#define PAIRS   8
#define SECTORS (2 * PAIRS)
#define GAMES   62
#define BITS    7u                      // a key's low bits: the choices
typedef struct {
    char magic[8];
    uint32_t count;                     // one more each time the pair is written
    uint32_t sum;                       // table_sum()
    uint64_t game[GAMES];               // game_key() | the choices; 0 for none
} table_t;
_Static_assert(sizeof(table_t) == 512 && 2 * sizeof(table_t) == A8SET_ROOM, "a table is a sector");
static const char MAGIC[8] = {'A', '8', 'S', 'E', 'T', 'S', '0', '1'};

// 64-bit FNV-1a
static uint64_t fnv(const void *p, uint32_t n, uint64_t h) {
    const uint8_t *b = p;
    while (n--) h = (h ^ *b++) * 0x100000001B3u;
    return h;
}
#define FNV_START 0xCBF29CE484222325u

// a game: its path in capitals and its size. Never 0, its low bits clear.
static uint64_t game_key(const char *path, uint32_t size) {
    uint64_t h = fnv(&size, sizeof size, FNV_START);
    for (; *path; path++) {
        const char c = *path >= 'a' && *path <= 'z' ? (char)(*path - 32) : *path;
        h = fnv(&c, 1, h);
    }
    return (h & ~(uint64_t)BITS) | 8;
}
static uint32_t pair_of(uint64_t key) { return (uint32_t)(key >> 61); }

static uint32_t table_sum(const table_t *t, uint32_t pair) {    // of all but the sum
    uint64_t h = fnv(&pair, sizeof pair, FNV_START);
    h = fnv(t->magic, sizeof t->magic, h);
    h = fnv(&t->count, sizeof t->count, h);
    h = fnv(t->game, sizeof t->game, h);
    return (uint32_t)(h ^ h >> 32);
}

// The pair into tab: the newer good one's index, -1 if neither is good, -2
// if the card didn't read
static int pair_read(fs_t *fs, table_t *tab, uint32_t pair) {
    bool ok[2];
    for (uint32_t i = 0; i < 2; i++) {
        const uint32_t lba = fs_lba(fs, 2 * pair + i);
        if (!lba || !fs->read(lba, (uint8_t *)&tab[i])) return -2;
        ok[i] = !memcmp(tab[i].magic, MAGIC, 8) && tab[i].sum == table_sum(&tab[i], pair);
    }
    if (ok[0] && ok[1]) return (int32_t)(tab[1].count - tab[0].count) > 0;
    return ok[0] ? 0 : ok[1] ? 1 : -1;
}

unsigned a8set_load(fs_t *fs, void *room, const char *path, uint32_t size) {
    fs_file_t f;
    if (fs_find(fs, "/" FOLDER "/" NAME, &f) != FS_OK || f.is_dir || f.size != SECTORS * 512 || fs_open(fs, &f) != FS_OK)
        return 0;
    const uint64_t key = game_key(path, size);
    const table_t *tab = room;
    const int now = pair_read(fs, room, pair_of(key));
    if (now < 0) return 0;
    for (int i = 0; i < GAMES; i++)
        if ((tab[now].game[i] & ~(uint64_t)BITS) == key) return (unsigned)(tab[now].game[i] & BITS);
    return 0;
}

// the file found, or made (with its folder) and emptied, and opened
static bool file_open(fs_t *fs, void *room) {
    uint16_t name[16];
    fs_file_t dir, f;
    bool made;
    int n = 0;
    for (; FOLDER[n]; n++) name[n] = (uint8_t)FOLDER[n];
    if (fs_mkdir(fs, "/", name, n, &dir, &made) != FS_OK || (dir.attr & FS_A_RDONLY)) return false;
    for (n = 0; NAME[n]; n++) name[n] = (uint8_t)NAME[n];
    if (fs_create(fs, "/" FOLDER, name, n, SECTORS * 512, &f, &made) != FS_OK) return false;
    if (f.is_dir || f.size != SECTORS * 512 || (f.attr & FS_A_RDONLY) || fs_open(fs, &f) != FS_OK) return false;
    if (made) {                         // (it has what the card had there)
        memset(room, 0, 512);
        for (uint32_t i = 0; i < SECTORS; i++)
            if (fs_write_sec(fs, i, room) != FS_OK) return false;
    }
    return true;
}

bool a8set_save(fs_t *fs, void *room, const char *path, uint32_t size, unsigned set) {
    const uint64_t key = game_key(path, size);
    const uint32_t pair = pair_of(key);
    table_t *const tab = room;
    if (!file_open(fs, room)) return false;
    const int now = pair_read(fs, tab, pair);
    if (now == -2) return false;
    const int to = now == 0;            // the older of the two (the first, with neither good)
    table_t *const t = &tab[to];
    if (now < 0) memset(t, 0, sizeof *t);
    else memcpy(t, &tab[now], sizeof *t);
    if (t->game[0] == (key | set)) return true;         // as it is
    int i = 0;
    while (i < GAMES - 1 && (t->game[i] & ~(uint64_t)BITS) != key) i++;     // its old place, or the oldest's
    memmove(&t->game[1], &t->game[0], (size_t)i * sizeof t->game[0]);
    t->game[0] = key | set;
    memcpy(t->magic, MAGIC, 8);
    t->count++;
    t->sum = table_sum(t, pair);
    return fs_write_sec(fs, 2 * pair + (uint32_t)to, (const uint8_t *)t) == FS_OK;
}
