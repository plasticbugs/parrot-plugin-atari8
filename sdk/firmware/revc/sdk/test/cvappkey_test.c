// cvappkey_test IMAGE -- cvappkey.h (FujiNet app keys on the card) on a FAT
// or exFAT image that test/run.sh made with hdiutil, with fsro.c as the
// menu and plugins build it (and with FSRO_WSCRATCH, as the ColecoVision
// games plugin does). The image is written back, and run.sh checks it with
// fsck and the Mac's own reading of the files: KEYS lists them.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cvappkey.h"

static int checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("  FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint8_t *disk;
static size_t disk_len;
static bool disk_read(uint32_t lba, uint8_t *buf) {
    if ((uint64_t)(lba + 1) * 512 > disk_len) return false;
    memcpy(buf, disk + (size_t)lba * 512, 512);
    return true;
}
static bool disk_write(uint32_t lba, const uint8_t *buf) {
    if ((uint64_t)(lba + 1) * 512 > disk_len) return false;
    memcpy(disk + (size_t)lba * 512, buf, 512);
    return true;
}

static fs_t fs;
static uint8_t sec[512];

static bool exists(const char *path) {
    fs_file_t e;
    return fs_find(&fs, path, &e) == FS_OK;
}
static int key_read(uint16_t c, uint8_t a, uint8_t k, char *out, int max) {
    const int n = cvak_read(&fs, sec, c, a, k, (uint8_t *)out, max);
    if (n >= 0) out[n] = 0;
    return n;
}
static int key_write(uint16_t c, uint8_t a, uint8_t k, const char *s) {
    return cvak_write(&fs, sec, c, a, k, (const uint8_t *)s, (int)strlen(s));
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "cvappkey_test image.cdr\n"); return 2; }
    FILE *fi = fopen(argv[1], "rb");
    if (!fi) { perror(argv[1]); return 2; }
    fseek(fi, 0, SEEK_END);
    disk_len = (size_t)ftell(fi);
    fseek(fi, 0, SEEK_SET);
    disk = malloc(disk_len);
    if (!disk || fread(disk, 1, disk_len, fi) != disk_len) return 2;
    fclose(fi);
    CHECK(fs_mount(&fs, disk_read) == FS_OK, "mount");
#ifdef FSRO_WSCRATCH
    static uint32_t wscratch[FS_WSCRATCH / 4];
    fs_set_scratch(wscratch);
#endif
    char b[CVAK_MAX + 8], name[16];

    // the names: CCCCAAKK, lower-case hex
    cvak_name(name, CVAK_LOBBY_CREATOR, CVAK_LOBBY_APP, CVAK_KEY_NAME, "key");
    CHECK(!strcmp(name, "00010100.key"), "the player's name: %s", name);
    cvak_name(name, 0xABCD, 0x12, 0xEF, "key");
    CHECK(!strcmp(name, "abcd12ef.key"), "lower case: %s", name);

    // nothing yet: no folder, no key; no writer: refused, nothing made
    CHECK(key_read(1, 1, 0, b, CVAK_MAX) == FS_ENOFILE, "no /FujiNet: no key");
    CHECK(key_write(1, 1, 0, "PARROT") == FS_ENOWRITE, "no writer: refused");
    CHECK(!exists("/FujiNet"), "no writer: no folder made");
    fs_set_writer(&fs, disk_write);

    // the first write makes the folders
    CHECK(key_write(1, 1, 0, "PARROT") == FS_OK, "write the name");
    CHECK(exists("/FujiNet/Settings/00010100.key"), "its file");
    CHECK(key_read(1, 1, 0, b, CVAK_MAX) == 6 && !strcmp(b, "PARROT"), "read back: %s", b);
    CHECK(key_read(1, 1, 1, b, CVAK_MAX) == FS_ENOFILE, "another key: not there");

    // the same length: the same file, rewritten
    fs_file_t e1, e2;
    fs_find(&fs, "/FujiNet/Settings/00010100.key", &e1);
    CHECK(key_write(1, 1, 0, "PLAYER") == FS_OK, "the same length");
    fs_find(&fs, "/FujiNet/Settings/00010100.key", &e2);
    CHECK(e1.first_clus == e2.first_clus, "the same file (cluster %u, %u)", (unsigned)e1.first_clus, (unsigned)e2.first_clus);
    CHECK(key_read(1, 1, 0, b, CVAK_MAX) == 6 && !strcmp(b, "PLAYER"), "read back: %s", b);

    // another length: made new, no .new left
    CHECK(key_write(1, 1, 0, "PARROTTE") == FS_OK, "longer");
    CHECK(key_read(1, 1, 0, b, CVAK_MAX) == 8 && !strcmp(b, "PARROTTE"), "read back: %s", b);
    CHECK(!exists("/FujiNet/Settings/00010100.new"), "no .new left");
    CHECK(key_read(1, 1, 0, b, 3) == 3 && !strcmp(b, "PAR"), "max 3: %s", b);

    // a room for FujiBlast (game type 16)
    const char *room = "tcp://fujinet.online:9910/?table=blast1";
    CHECK(key_write(CVAK_LOBBY_CREATOR, CVAK_LOBBY_APP, 16, room) == FS_OK, "a room");
    CHECK(key_read(1, 1, 16, b, CVAK_MAX) == (int)strlen(room) && !strcmp(b, room), "read back: %s", b);
    CHECK(exists("/FujiNet/Settings/00010110.key"), "key 16's file: 00010110.key");

    // 64 bytes: kept; 65: refused; empty: reads as no bytes
    char k64[CVAK_MAX + 2];
    for (int i = 0; i < CVAK_MAX + 1; i++) k64[i] = (char)('A' + i % 26);
    k64[CVAK_MAX + 1] = 0;
    CHECK(cvak_write(&fs, sec, 0x1234, 5, 6, (const uint8_t *)k64, CVAK_MAX + 1) == FS_ENAME, "65 bytes: refused");
    k64[CVAK_MAX] = 0;
    CHECK(key_write(0x1234, 5, 6, k64) == FS_OK, "64 bytes");
    CHECK(key_read(0x1234, 5, 6, b, 200) == CVAK_MAX && !memcmp(b, k64, CVAK_MAX), "64 back (max 200 asked)");
    CHECK(key_write(0x1234, 5, 7, "") == FS_OK && key_read(0x1234, 5, 7, b, CVAK_MAX) == 0, "empty");
    CHECK(key_write(0x1234, 5, 7, "x") == FS_OK && key_read(0x1234, 5, 7, b, CVAK_MAX) == 1, "empty, then a byte");

    // a write the power cut short left a .new: the next write goes on
    {
        uint16_t u[16];
        fs_file_t e;
        bool made;
        CHECK(fs_create(&fs, CVAK_DIR, u, cvak_u16(u, "00010100.new"), 3, &e, &made) == FS_OK, "a left .new");
        CHECK(key_write(1, 1, 0, "PARROT") == FS_OK, "write over it");
        CHECK(!exists("/FujiNet/Settings/00010100.new"), "no .new left");
        CHECK(key_read(1, 1, 0, b, CVAK_MAX) == 6 && !strcmp(b, "PARROT"), "read back: %s", b);
    }

    FILE *fo = fopen(argv[1], "r+b");
    if (!fo || fwrite(disk, 1, disk_len, fo) != disk_len) { perror(argv[1]); return 2; }
    fclose(fo);
    printf("cvappkey_test %s: %d checks, %d failed\n", fs_type_name(&fs), checks, fails);
    return fails ? 1 : 0;
}
