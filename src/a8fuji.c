// SPDX-License-Identifier: GPL-3.0-only
// a8fuji.c: a FujiNet on the Atari's serial port.
//
// What FujiNet's CONFIG, its lobby and network games ask a FujiNet for,
// after FujiNet's own firmware (fujinet-firmware, GPL-3.0:
// lib/device/fujiDevice/, lib/device/sio/sioFuji.cpp): device $70, the
// FujiNet, and $71 to $78, its network units N1: to N8:. atari800 hands
// each of their commands over (sio.c, A8_FUJINET), whether it came through
// the OS's SIO patch or a program's own serial routine. A command that
// needs the card or the network waits for the main loop (a8fuji_poll); the
// 6502 waits for it, as for a real FujiNet, and the console keeps getting
// its pictures, sound and controllers meanwhile.
//
// The FujiNet's disks are atari800's own drives: an image is read whole
// into the PSRAM and mounted with the core's ATR code, and an .xex in D1
// boots with the core's loader. Its settings (the hosts, the disk slots,
// the boot mode) and the app keys are files in /FujiNet/Settings/. A host
// is the cart's card ("SD") or a server, read through a8fnio.h. A disk
// from a server is kept whole in "/FujiNet/Atari 800/<host><path>",
// checked against the server each time it is mounted, and used as it is
// when the server can't be reached. A server is a TNFS server through the
// cart's Wi-Fi adapter, and N1: to N8: are the adapter's (a8fnio_net.c).
//
// FujiNet's netstream (FUJI $F0, lib/device/sio/netstream.cpp) is here
// too: a connection that the Atari's serial port talks through, raw, while
// it holds the motor line on (atari800's POKEY and PIA hand the bytes and
// the line over: pokey.c, pia.c, A8_FUJINET). Games that keep a link open
// to their server use it: FujiBlast, for one.
//
// The commands it doesn't do get a NAK, as FujiNet's firmware gives any
// command it doesn't know.
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE             // strnlen, with the computer's compiler
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stddef.h>

#include "pico/stdlib.h"

#include "cvsd.h"
#include "cvusb.h"
#if CVUSB_NET
#include "cvnet.h"
#endif

#include "config.h"
#include "atari.h"
#include "binload.h"
#include "memory.h"
#include "pia.h"
#include "sio.h"

#include "a8clock.h"
#include "a8files.h"
#include "a8fnio.h"
#include "a8fuji.h"
#include "a8video.h"

#define HOSTS    8
#define DISKS    8
#define PATHMAX  256                // FujiNet's MAX_FILENAME_LEN
#define IO_MAX   1024               // the longest data frame either way
#define INI_SIZE 4096               // fnconfig.ini, always this size (the card's files keep theirs)
#define DIRMAX   2048               // a folder's entries
#define DIRNAMES (160 * 1024)
#define NO_HOST  0xFF               // FujiNet's INVALID_HOST_SLOT
#define MODE_READ 1
#define MODE_WRITE 2
#define MODE_MOUNTED 0x40
#define NS_RX    1024               // the netstream's bytes for the Atari, and from it (powers of 2)
#define NS_TX    512

// A disk into a drive, by the main loop (disk_step)
typedef struct {
    int d;
    bool config;                    // a boot disk
    int slot;                       // the slot it's for (-1 a boot disk)
    const char *host;               // NULL or "SD": the card
    char path[PATHMAX];
    char copy[PATHMAX * 2];         // a server's disk: its copy on the card
    uint8_t step;
    uint32_t size, mtime, at;
    uint8_t *dst;
    bool have_copy;
    uint32_t copy_size;
} disk_job_t;

// All of the FujiNet's own memory, in the PSRAM: the RAM has no room for it
typedef struct {
    fs_t fs;                        // the card's (main.c's too): first
    char host[HOSTS][32];           // the host slots, as READ_HOST_SLOTS sends them
    uint8_t shost[DISKS], smode[DISKS];
    char path[DISKS][PATHMAX];      // each disk slot's file, its full path on its host
    uint32_t msize[DISKS], mtime[DISKS];    // the server's file the slot's copy on the card is
    char prefix[HOSTS][PATHMAX];
    uint8_t io[IO_MAX + 16];        // the command's data frame, either way
    uint8_t sec[512];
    char ini[INI_SIZE];
    char pa[PATHMAX * 2], pb[PATHMAX * 2], pc[PATHMAX * 2];  // paths being made
    uint16_t u16[FNIO_NAME];        // a name as fsro takes it
    char part[FNIO_NAME];
    disk_job_t dj;
    fnio_ent_t de;                  // a server's folder entry
    char filter[64];                // OPEN_DIRECTORY's ("*.atr")
    char kept_host[32], kept_pa[PATHMAX], kept_filter[64];  // the server's folder listed last
    char tz[64], alt_tz[64];        // the clock's time zones: the settings', and one a program set
    char sntp[64];                  // the time server
    fs_dir_t dir;                   // an SD folder being listed
    struct {
        uint32_t name, size;
        uint8_t dir;
    } ent[DIRMAX];
    uint16_t ord[DIRMAX];
    char names[DIRNAMES];
    char ns_spec[96];               // the netstream's device spec ("N:TCP://host:port/")
    uint8_t ns_rx[NS_RX], ns_tx[NS_TX];
    uint8_t local[];                // a8fnio_net.c's or a8fnio_local.c's (fnio_size())
} fn_t;

// A8_FUJILOG=1, on the Mac: each command and its answer, on stderr, after
// the console's time in ms
#if !(defined(PICO_ON_DEVICE) && PICO_ON_DEVICE)
#define TRACE(...) do { if (getenv("A8_FUJILOG")) { fprintf(stderr, "%6u ", (unsigned)(time_us_32() / 1000)); fprintf(stderr, __VA_ARGS__); } } while (0)
#else
#define TRACE(...) ((void)0)
#endif

static fn_t *F;
static bool card_ok;
static void (*yield)(void);
static uint32_t deadline;           // a8fuji_poll()'s

static bool time_up(void) { return (int32_t)(time_us_32() - deadline) >= 0; }

// ---- the drives -------------------------------------------------------------------
// atari800's D1 to D8 as the FujiNet has them: an image in the PSRAM, an
// .xex (D1 only boots one), or nothing. config: a boot disk (CONFIG,
// mount-and-boot, the lobby), not a slot's.
enum { DK_NONE, DK_ATR, DK_XEX };
static struct {
    const uint8_t *data;
    uint32_t size;
    uint8_t kind;
    bool config;
} drv[DISKS];
static uint8_t *img_lo, *img_hi, *img_top;
static bool boot_config;
static uint8_t boot_mode;

static const char *const DRIVE[DISKS] = {"/D1", "/D2", "/D3", "/D4", "/D5", "/D6", "/D7", "/D8"};

static void drive_off(int d) {
    if (drv[d].kind == DK_ATR) SIO_Dismount(d + 1);
    if (d == 0 && drv[0].kind == DK_XEX) BINLOAD_start_binloading = FALSE;   // (armed for this one: arm_xex)
    SIO_DisableDrive(d + 1);
    drv[d].data = NULL;
    drv[d].size = 0;
    drv[d].kind = DK_NONE;
    drv[d].config = false;
}

static bool drive_on(int d, const uint8_t *data, uint32_t size, bool config) {
    drive_off(d);
    if (!a8_files_add(DRIVE[d], data, size)) return false;
    if (size >= 2 && data[0] == 0xFF && data[1] == 0xFF) {
        drv[d].kind = DK_XEX;               // (served by the loader at the boot: arm_xex)
    } else {
        if (!SIO_Mount(d + 1, DRIVE[d], TRUE)) return false;
        drv[d].kind = DK_ATR;
    }
    drv[d].data = data;
    drv[d].size = size;
    drv[d].config = config;
    return true;
}

// An .xex in D1: the next boot loads it, as FujiNet's own loader would
static void arm_xex(void) {
    if (drv[0].kind != DK_XEX) return;
    if (BINLOAD_bin_file) fclose(BINLOAD_bin_file);
    BINLOAD_bin_file = fopen(DRIVE[0], "rb");
    if (!BINLOAD_bin_file) return;
    uint8_t h[2];
    if (fread(h, 1, 2, BINLOAD_bin_file) != 2 || h[0] != 0xFF || h[1] != 0xFF) {
        fclose(BINLOAD_bin_file);
        BINLOAD_bin_file = NULL;
        return;
    }
    BINLOAD_loading_basic = 0;
    BINLOAD_start_binloading = TRUE;
}

// Room for an image: from the top, after moving the drives' images down
// together if the top is full
static uint8_t *img_alloc(uint32_t size) {
    size = (size + 15) & ~15u;
    if (size > (uint32_t)(img_hi - img_lo)) return NULL;
    if (img_top + size > img_hi) {
        uint8_t *at = img_lo;
        for (;;) {                          // the lowest image above at, moved down to it
            int low = -1;
            for (int d = 0; d < DISKS; d++)
                if (drv[d].data >= at && drv[d].data < img_hi && (low < 0 || drv[d].data < drv[low].data)) low = d;
            if (low < 0) break;
            const uint32_t n = (drv[low].size + 15) & ~15u;
            if (drv[low].data != at) {
                memmove(at, drv[low].data, drv[low].size);
                const bool config = drv[low].config;
                drive_on(low, at, drv[low].size, config);   // (atari800's file is over the old place)
            }
            at += n;
        }
        img_top = at;
        if (img_top + size > img_hi) return NULL;
    }
    uint8_t *p = img_top;
    img_top += size;
    return p;
}

// ---- the card -----------------------------------------------------------------------
fs_t *a8fuji_fs(void) { return card_ok ? &F->fs : NULL; }
uint8_t *a8fuji_sector(void) { return F->sec; }

bool a8fuji_read(uint32_t lba, uint8_t *buf) {
    if (yield) yield();
    return cvsd_read(lba, buf);
}

static bool card(void) {
    if (card_ok) return true;
    if (!cvsd_card_in() || !cvsd_init() || fs_mount(&F->fs, cvsd_read) != FS_OK) return false;
    fs_set_writer(&F->fs, cvsd_write);
    card_ok = true;
    return true;
}

// a name as fsro takes it for making and deleting
static int name16(const char *s, uint16_t *u, int max) {
    int n = 0;
    while (*s && n < max) u[n++] = (uint8_t)*s++;
    return *s ? -1 : n;
}

// path -> F->pb: its folder, and *name: the last part
static bool split(const char *path, const char **name) {
    const char *slash = strrchr(path, '/');
    if (!slash || !slash[1] || slash - path >= (int)sizeof F->pb) return false;
    memcpy(F->pb, path, (size_t)(slash - path));
    F->pb[slash - path] = 0;
    if (!F->pb[0]) strcpy(F->pb, "/");
    *name = slash + 1;
    return true;
}

// each folder of dir made, if it isn't there
static bool mkdirs(const char *dir) {
    uint16_t *u = F->u16;
    char *parent = F->pc, *part = F->part;
    const size_t room = sizeof F->pc;
    strcpy(parent, "/");
    const char *p = dir;
    while (*p == '/') p++;
    while (*p) {
        const char *end = strchr(p, '/');
        const int n = end ? (int)(end - p) : (int)strlen(p);
        if (n >= FNIO_NAME) return false;
        memcpy(part, p, (size_t)n);
        part[n] = 0;
        fs_file_t out;
        bool made;
        const int k = name16(part, u, FNIO_NAME);
        if (k <= 0 || fs_mkdir(&F->fs, parent, u, k, &out, &made) != FS_OK) return false;
        if (strlen(parent) + n + 2 >= room) return false;
        const size_t at = strlen(parent);
        snprintf(parent + at, room - at, "%s%s", parent[1] ? "/" : "", part);
        p += n;
        while (*p == '/') p++;
    }
    return true;
}

// A file of the plugin's made or written over with data, all of it, now
// (small ones: settings, app keys, the FujiNet entry). size 0: empty.
static struct {
    uint32_t k, n, size;
    const uint8_t *src;
} put;

static bool put_begin(const char *path, const uint8_t *src, uint32_t size) {
    uint16_t *u = F->u16;
    const char *name;
    if (!card() || !split(path, &name) || !mkdirs(F->pb)) return false;
    const int n = name16(name, u, FNIO_NAME);
    if (n <= 0) return false;
    fs_file_t e;
    bool made;
    if (fs_find(&F->fs, path, &e) == FS_OK) {
        if (e.is_dir) return false;
        if (e.size != size && fs_delete(&F->fs, F->pb, u, n) != FS_OK) return false;
    }
    if (size == 0) return fs_create_empty(&F->fs, F->pb, u, n, &e, &made) == FS_OK;
    if (fs_create(&F->fs, F->pb, u, n, size, &e, &made) != FS_OK || e.size != size || fs_open(&F->fs, &e) != FS_OK)
        return false;
    put.k = 0;
    put.n = (size + 511) / 512;
    put.size = size;
    put.src = src;
    return true;
}

// 1 written, 0 more to do (time's up), -1 failed
static int put_step(bool timed) {
    while (put.k < put.n) {
        if (timed && time_up()) return 0;
#if !(defined(PICO_ON_DEVICE) && PICO_ON_DEVICE)
        if (timed && put.k == 8 && getenv("A8_SAVE_STALL")) return 0;  // (the Mac's tests: the card stops part of the way)
#endif
        const uint32_t at = put.k * 512, n = put.size - at < 512 ? put.size - at : 512;
        memcpy(F->sec, put.src + at, n);
        memset(F->sec + n, 0, 512 - n);
        if (yield) yield();
        if (fs_write_sec(&F->fs, put.k, F->sec) != FS_OK) return -1;
        put.k++;
    }
    return 1;
}

static bool put_file(const char *path, const void *src, uint32_t size) {
    return put_begin(path, src, size) && (size == 0 || put_step(false) == 1);
}

// A file on the card into memory, a sector at a time
static struct {
    uint32_t k, size;
    uint8_t *dst;
} get;

static bool get_begin(const char *path, uint32_t *size) {
    fs_file_t e;
    if (!card() || fs_find(&F->fs, path, &e) != FS_OK || e.is_dir || e.size > 0xFFFFFFF0u) return false;
    if (e.size && fs_open(&F->fs, &e) != FS_OK) return false;
    get.k = 0;
    get.size = (uint32_t)e.size;
    *size = get.size;
    return true;
}

static int get_step(bool timed) {
    for (; get.k * 512 < get.size; get.k++) {
        if (timed && time_up()) return 0;
        const uint32_t lba = fs_lba(&F->fs, get.k);
        if (!lba || !a8fuji_read(lba, F->sec)) return -1;
        const uint32_t at = get.k * 512, n = get.size - at < 512 ? get.size - at : 512;
        memcpy(get.dst + at, F->sec, n);
    }
    return 1;
}

// ---- the settings: /FujiNet/Settings/fnconfig.ini -------------------------------------
// FujiNet's own fnconfig.ini, the parts this FujiNet has:
//   [Host1] name=SD        the host slots, 1 to 8
//   [Mount1] hostslot=1 mode=1 path=/ATARI8/Jumpman.atr size=... mtime=...
//   [General] boot_mode=0 timezone=PST8PDT,M3.2.0,M11.1.0
//   [Network] sntpserver=pool.ntp.org
#define INI A8FN_SETTINGS "/fnconfig.ini"

static void defaults(void) {
    memset(F->host, 0, sizeof F->host);
    strcpy(F->host[0], "SD");
    strcpy(F->host[1], "fujinet.online");
    strcpy(F->host[2], "apps.irata.online");
    for (int i = 0; i < DISKS; i++) {
        F->shost[i] = NO_HOST;
        F->smode[i] = MODE_READ;
        F->path[i][0] = 0;
        F->msize[i] = F->mtime[i] = 0;
    }
    memset(F->prefix, 0, sizeof F->prefix);
    boot_mode = 0;
    F->tz[0] = F->alt_tz[0] = 0;
    strcpy(F->sntp, "pool.ntp.org");
}

static uint32_t num(const char *s) {           // a number, as the settings write them
    uint32_t v = 0;
    while (*s >= '0' && *s <= '9') v = v * 10 + (uint32_t)(*s++ - '0');
    return v;
}

// "[Host3]" with what "[Host": 3; else 0
static int ini_section(const char *line, const char *what) {
    const size_t n = strlen(what);
    if (strncmp(line, what, n) != 0 || line[n] < '1' || line[n] > '9' || line[n + 1] != ']') return 0;
    return line[n] - '0';
}

static void parse(void) {
    int sect = 0, k = 0;    // 1 a host, 2 a mount, 3 general, 4 network; k: its number from 0
    char *p = F->ini, *end = F->ini + INI_SIZE - 1;
    *end = 0;
    while (p < end && *p) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = 0;
        char *cr = strchr(p, '\r');
        if (cr) *cr = 0;
        int n;
        if ((n = ini_section(p, "[Host")) && n <= HOSTS) sect = 1, k = n - 1;
        else if ((n = ini_section(p, "[Mount")) && n <= DISKS) sect = 2, k = n - 1;
        else if (!strcmp(p, "[General]")) sect = 3;
        else if (!strcmp(p, "[Network]")) sect = 4;
        else if (p[0] == '[') sect = 0;
        else {
            char *eq = strchr(p, '=');
            if (eq) {
                *eq = 0;
                const char *v = eq + 1;
                if (sect == 1 && !strcmp(p, "name")) snprintf(F->host[k], sizeof F->host[k], "%.31s", v);
                const uint32_t x = num(v);
                if (sect == 2 && !strcmp(p, "hostslot")) F->shost[k] = x >= 1 && x <= HOSTS ? (uint8_t)(x - 1) : NO_HOST;
                else if (sect == 2 && !strcmp(p, "mode")) F->smode[k] = (uint8_t)x & 0x0F;
                else if (sect == 2 && !strcmp(p, "path")) snprintf(F->path[k], PATHMAX, "%.255s", v);
                else if (sect == 2 && !strcmp(p, "size")) F->msize[k] = x;
                else if (sect == 2 && !strcmp(p, "mtime")) F->mtime[k] = x;
                else if (sect == 3 && !strcmp(p, "boot_mode")) boot_mode = (uint8_t)x;
                else if (sect == 3 && !strcmp(p, "timezone")) snprintf(F->tz, sizeof F->tz, "%.63s", v);
                else if (sect == 4 && !strcmp(p, "sntpserver") && v[0]) snprintf(F->sntp, sizeof F->sntp, "%.63s", v);
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
}

static void load_settings(void) {
    defaults();
    uint32_t size;
    if (!get_begin(INI, &size) || !size || size > INI_SIZE) return;     // (one edited on a computer: any size)
    memset(F->ini, 0, INI_SIZE);
    get.dst = (uint8_t *)F->ini;
    if (get_step(false) == 1) parse();
}

static bool save_settings(void) {
    char *p = F->ini, *end = F->ini + INI_SIZE;
    p += snprintf(p, end - p, "; FujiNet in Parrot Cart's Atari 8-bit plugin: its hosts and disks\n");
    for (int i = 0; i < HOSTS; i++) p += snprintf(p, end - p, "[Host%d]\nname=%.31s\n", i + 1, F->host[i]);
    for (int i = 0; i < DISKS && p < end; i++)
        p += snprintf(p, end - p, "[Mount%d]\nhostslot=%d\nmode=%d\npath=%s\nsize=%lu\nmtime=%lu\n", i + 1,
                      F->shost[i] == NO_HOST ? 0 : F->shost[i] + 1, F->smode[i], F->path[i],
                      (unsigned long)F->msize[i], (unsigned long)F->mtime[i]);
    if (p < end)
        p += snprintf(p, end - p, "[General]\nboot_mode=%d\ntimezone=%s\n[Network]\nsntpserver=%s\n", boot_mode, F->tz,
                      F->sntp);
    if (p >= end) return false;
    memset(p, '\n', (size_t)(end - p));     // the file's size stays INI_SIZE
    return put_file(INI, F->ini, INI_SIZE);
}

// ---- the adapter --------------------------------------------------------------------
typedef struct {
    bool online;
    uint8_t ip[4];
    int8_t rssi;
    char ssid[33];
    char version[16];
} adapter_t;

static void adapter(adapter_t *a) {
    memset(a, 0, sizeof *a);
    strcpy(a->version, "Parrot Cart");
#if CVUSB_NET
    cvnet_wifi_t w;
    if (cvnet_wifi(&w)) {
        a->online = w.state == CVNET_WIFI_ONLINE;
        memcpy(a->ip, w.ip, 4);
        a->rssi = w.rssi;
        snprintf(a->ssid, sizeof a->ssid, "%.32s", w.ssid);
        snprintf(a->version, sizeof a->version, "Parrot %.8s", cvnet_adapter_version());
    }
#endif
}

static void ip_text(char *o, const uint8_t *ip) { snprintf(o, 16, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]); }
static void mac_text(char *o, const uint8_t *m) {
    snprintf(o, 18, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
}

// (w: the Wi-Fi's details, fnio_wifi(): 0 where the adapter doesn't say)
static void adapter_config(uint8_t *o, bool extended, const fnio_wifi_t *w) {
    adapter_t a;
    adapter(&a);
    // ssid[33] hostname[64] localIP[4] gateway[4] netmask[4] dnsIP[4] mac[6] bssid[6] fn_version[15]
    snprintf((char *)o, 33, "%s", a.online ? a.ssid : "NOT CONNECTED");
    snprintf((char *)o + 33, 64, "parrotcart");
    memcpy(o + 97, a.ip, 4);
    memcpy(o + 101, w->gateway, 4);
    memcpy(o + 105, w->netmask, 4);
    memcpy(o + 109, w->dns, 4);
    memcpy(o + 113, w->mac, 6);
    memcpy(o + 119, w->bssid, 6);
    snprintf((char *)o + 125, 15, "%.14s", a.version);
    if (extended) {   // sLocalIP[16] sGateway[16] sNetmask[16] sDnsIP[16] sMacAddress[18] sBssid[18]
        ip_text((char *)o + 140, a.ip);
        ip_text((char *)o + 156, w->gateway);
        ip_text((char *)o + 172, w->netmask);
        ip_text((char *)o + 188, w->dns);
        mac_text((char *)o + 204, w->mac);
        mac_text((char *)o + 222, w->bssid);
    }
}

// ---- the commands ------------------------------------------------------------------
#define AUX  0xFFFF                 // the data frame: aux1 + 256 * aux2 bytes
#define AUX1 0xFFFE                 // aux1 bytes
#define TZLEN 0xFFFD                // the time zone's length and its 0
enum { QUICK, SLOW };               // at once, in the 6502's frame; or by the main loop
typedef struct {
    uint8_t cmd, dir;
    uint16_t len;
    uint8_t slow;
} cmd_t;

static const cmd_t FUJI[] = {       // $70 (fujiCommandID.h); the rest are NAKed
    {0xFF, 0x00, 0, QUICK},         // RESET
    {0xFE, 0x40, 97, QUICK},        // GET_SSID
    {0xFD, 0x40, 4, QUICK},         // SCAN_NETWORKS
    {0xFC, 0x40, 34, QUICK},        // GET_SCAN_RESULT
    {0xFB, 0x80, 97, QUICK},        // SET_SSID
    {0xFA, 0x40, 1, QUICK},         // GET_WIFISTATUS
    {0xF9, 0x00, 0, SLOW},          // MOUNT_HOST
    {0xF8, 0x00, 0, SLOW},          // MOUNT_IMAGE
    {0xF7, 0x80, 256, SLOW},        // OPEN_DIRECTORY
    {0xF6, 0x40, AUX1, QUICK},      // READ_DIR_ENTRY
    {0xF5, 0x00, 0, QUICK},         // CLOSE_DIRECTORY
    {0xF4, 0x40, 256, QUICK},       // READ_HOST_SLOTS
    {0xF3, 0x80, 256, SLOW},        // WRITE_HOST_SLOTS
    {0xF2, 0x40, 304, QUICK},       // READ_DEVICE_SLOTS
    {0xF1, 0x80, 304, SLOW},        // WRITE_DEVICE_SLOTS
    {0xF0, 0x80, 64, SLOW},         // ENABLE_UDPSTREAM: the netstream
    {0xEA, 0x40, 1, SLOW},          // GET_WIFI_ENABLED
    {0xE9, 0x00, 0, SLOW},          // UNMOUNT_IMAGE
    {0xE8, 0x40, 140, SLOW},        // GET_ADAPTERCONFIG
    {0xE6, 0x00, 0, QUICK},         // UNMOUNT_HOST
    {0xE5, 0x40, 2, QUICK},         // GET_DIRECTORY_POSITION
    {0xE4, 0x00, 0, QUICK},         // SET_DIRECTORY_POSITION
    {0xE3, 0x00, 0, QUICK},         // SET_HSIO_INDEX
    {0xE2, 0x80, 256, SLOW},        // SET_DEVICE_FULLPATH
    {0xE1, 0x80, 256, QUICK},       // SET_HOST_PREFIX
    {0xE0, 0x40, 256, QUICK},       // GET_HOST_PREFIX
    {0xDE, 0x80, 64, SLOW},         // WRITE_APPKEY
    {0xDD, 0x40, 66, SLOW},         // READ_APPKEY
    {0xDC, 0x80, 6, QUICK},         // OPEN_APPKEY
    {0xDB, 0x00, 0, QUICK},         // CLOSE_APPKEY
    {0xDA, 0x40, 256, QUICK},       // GET_DEVICE_FULLPATH
    {0xD9, 0x00, 0, QUICK},         // CONFIG_BOOT
    {0xD7, 0x00, 0, SLOW},          // MOUNT_ALL
    {0xD6, 0x00, 0, SLOW},          // SET_BOOT_MODE
    {0xD3, 0x40, 4, QUICK},         // RANDOM_NUMBER
    {0xC4, 0x40, 240, SLOW},        // GET_ADAPTERCONFIG_EXTENDED
    {0xBB, 0x40, 37, QUICK},        // GENERATE_GUID
    {0x53, 0x40, 4, QUICK},         // STATUS
    {0x3F, 0x40, 1, QUICK},         // HSIO_INDEX
};

// N1: to N8: on the serial port, which carries no length: each command's
// data frame (sioNetwork.cpp's get_dstats_for_command). Through the SIO
// patch, a command not here goes to the unit as its DCB says.
static const cmd_t NET[] = {
    {'O', 0x80, 256, SLOW}, {'C', 0x00, 0, SLOW}, {'R', 0x40, AUX, SLOW}, {'W', 0x80, AUX, SLOW},
    {'S', 0x40, 4, SLOW}, {'P', 0x00, 0, SLOW}, {'Q', 0x80, 256, SLOW}, {',', 0x80, 256, SLOW},
    {'0', 0x40, 256, SLOW}, {'!', 0x80, 256, SLOW}, {0x20, 0x80, 256, SLOW}, {'#', 0x80, 256, SLOW},
    {'$', 0x80, 256, SLOW}, {'*', 0x80, 256, SLOW}, {'+', 0x80, 256, SLOW}, {'%', 0x80, 3, SLOW},
    {'&', 0x40, 3, SLOW}, {'D', 0x80, 256, SLOW}, {'T', 0x00, 0, SLOW}, {'Z', 0x00, 0, SLOW},
    {'M', 0x00, 0, SLOW}, {'A', 0x00, 0, SLOW}, {'c', 0x00, 0, SLOW}, {'r', 0x00, 0, SLOW},
    {0xFC, 0x00, 0, SLOW}, {0xFB, 0x00, 0, SLOW}, {0xFD, 0x80, 256, SLOW}, {0xFE, 0x80, 256, SLOW},
    {0xFF, 0x40, 1, QUICK},         // NET_GET_DSTATS_VALUE: the direction of command aux1
    {'?', 0x40, 1, QUICK},          // NET_HSIO_INDEX
};

// $45, the clock (fujiClock.cpp, as the Atari has it: aux1 1 asks for the
// time in the zone a program set)
static const cmd_t CLOCK[] = {
    {0x93, 0x40, 6, SLOW},          // GETTIME: APETIME's 6 bytes
    {0x9A, 0x40, 6, SLOW},          // GETTZTIME: the same, in the zone a program set
    {'T', 0x40, 7, SLOW},           // the simple 7 bytes
    {'M', 0x40, 8, SLOW},           // ... and hundredths
    {'P', 0x40, 4, SLOW},           // ProDOS
    {'S', 0x40, 19, SLOW},          // Apple III SOS
    {'I', 0x40, 25, SLOW},          // ISO 8601, local
    {'Z', 0x40, 25, SLOW},          // ISO 8601, UTC
    {'L', 0x40, 1, QUICK},          // the time zone's length
    {'G', 0x40, TZLEN, QUICK},      // the time zone
    {0x99, 0x80, AUX, QUICK},       // SETTZ: a program's zone, until the Atari restarts
    {'t', 0x80, AUX, SLOW},         // the settings' zone
};

static const cmd_t *find(const cmd_t *t, int n, int cmd) {
    for (int i = 0; i < n; i++)
        if (t[i].cmd == cmd) return &t[i];
    return NULL;
}

enum { R_IDLE, R_RUN, R_DONE };
static struct {
    uint8_t state, dev, cmd, aux1, aux2, dir, result, slow;
    uint16_t len;
    uint8_t step;
    uint32_t k;                     // a slow command's place
    int dead;                       // Atari800_nframes: answered by then, whatever happens (overdue)
} rq;

// The answer for READ_DEVICE_SLOTS: {hostSlot, mode, file[36]} for each
static void device_slots(uint8_t *o) {
    for (int i = 0; i < DISKS; i++, o += 38) {
        o[0] = F->shost[i];
        o[1] = F->smode[i] | (drv[i].data && !drv[i].config ? MODE_MOUNTED : 0);
        const char *slash = strrchr(F->path[i], '/');
        strncpy((char *)o + 2, slash ? slash + 1 : F->path[i], 35);
    }
}

// ---- folders --------------------------------------------------------------------------
static int dir_n, dir_pos, dir_first;     // dir_first: entries before it (a note) stay first
static bool dir_open;
static uint32_t names_at;
// CONFIG opens a folder again at each move of its cursor. The server's
// folder listed last is listed again only when it wasn't asked for in
// the last KEEP_US (kept_at 0: nothing kept, or the listing had a note).
#define KEEP_US 30000000u
static uint32_t kept_at;
#define filter (F->filter)

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static bool glob(const char *p, const char *s) {        // * and ?, in any case
    for (; *p; p++, s++) {
        if (*p == '*') {
            for (; *s; s++)
                if (glob(p + 1, s)) return true;
            return glob(p + 1, s);
        }
        if (!*s || (*p != '?' && lower((unsigned char)*p) != lower((unsigned char)*s))) return false;
    }
    return !*s;
}

static void dir_add(const char *name, uint32_t size, bool is_dir) {
    if (dir_n >= DIRMAX || (dir_n >= dir_first && name[0] == '.')) return;
    if (!is_dir && dir_n >= dir_first && filter[0] && !glob(filter, name)) return;
    const size_t n = strlen(name) + 1;
    if (names_at + n > DIRNAMES) return;
    memcpy(F->names + names_at, name, n);
    F->ent[dir_n].name = names_at;
    F->ent[dir_n].size = size;
    F->ent[dir_n].dir = is_dir;
    F->ord[dir_n] = (uint16_t)dir_n;
    dir_n++;
    names_at += (uint32_t)n;
}

// A line before the entries, for CONFIG to show: why the folder is what it is
static void dir_note(const char *text) {
    dir_first = DIRMAX;                     // (not filtered)
    dir_add(text, 0, false);
    dir_first = dir_n;
}

static int dir_cmp(int x, int y) {                      // folders first, then by name in any case
    if (F->ent[x].dir != F->ent[y].dir) return F->ent[x].dir ? -1 : 1;
    return strcasecmp(F->names + F->ent[x].name, F->names + F->ent[y].name);
}

static void dir_sort(void) {                            // a Shell sort (qsort is 1.6 KB of RAM)
    for (int gap = (dir_n - dir_first) / 2; gap > 0; gap = gap == 2 ? 1 : gap * 5 / 11) {
        for (int i = dir_first + gap; i < dir_n; i++) {
            const uint16_t v = F->ord[i];
            int j = i;
            for (; j >= dir_first + gap && dir_cmp(F->ord[j - gap], v) > 0; j -= gap) F->ord[j] = F->ord[j - gap];
            F->ord[j] = v;
        }
    }
}

static int media_type(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot) return 0;
    if (!strcasecmp(dot, ".atr")) return 1;
    if (!strcasecmp(dot, ".atx")) return 2;
    if (!strcasecmp(dot, ".xex") || !strcasecmp(dot, ".com") || !strcasecmp(dot, ".exe")) return 3;
    if (!strcasecmp(dot, ".cas")) return 4;
    if (!strcasecmp(dot, ".wav")) return 5;
    return 0;
}

static void dir_entry(uint8_t *o, int maxlen, uint8_t flags) {
    if (dir_pos >= dir_n) {
        o[0] = o[1] = 0x7F;                 // the end
        return;
    }
    const int i = F->ord[dir_pos++];
    const char *name = F->names + F->ent[i].name;
    int at = 0;
    bool trunc = false;
    if (flags & 0x80) {                     // with the details: when (1970: the card doesn't say), size, kind
        if (maxlen < 16) return;
        o[1] = 1;
        o[2] = 1;
        const uint32_t size = F->ent[i].size;
        o[6] = (uint8_t)size, o[7] = (uint8_t)(size >> 8), o[8] = (uint8_t)(size >> 16), o[9] = (uint8_t)(size >> 24);
        o[10] = F->ent[i].dir;
        o[12] = (uint8_t)media_type(name);
        at = 13;
    }
    const int room = maxlen - at, n = (int)strlen(name);
    char *s = (char *)o + at;
    if (n >= room) {                        // too long: its start, "...", its end
        trunc = true;
        const int tail = room > 16 ? 6 : 0, head = room - 1 - tail - 3;
        memcpy(s, name, (size_t)head);
        memcpy(s + head, "...", 3);
        memcpy(s + head + 3, name + n - tail, (size_t)tail);
        s[room - 1] = 0;
    } else {
        memcpy(s, name, (size_t)n);
        if (F->ent[i].dir && n < room - 2) s[n] = '/';
    }
    if (flags & 0x80) o[11] = trunc;
}

// ---- disks -----------------------------------------------------------------------------
// A disk into drive d: from the card (host "SD", or a boot disk's path),
// or a server's, by way of its copy in /FujiNet/Atari 800/
#define dj (F->dj)

enum { DJ_START, DJ_CARD, DJ_DOWNLOAD, DJ_SAVE, DJ_MOUNT };

static bool is_sd(const char *host) { return !host || !strcasecmp(host, "SD"); }

// Where a server's file (or folder) is kept on the card: its folder is the
// host's name, with what a card's names can't have, such as the colon
// before a port, as _
static void copy_of(char *out, size_t size, const char *host, const char *path) {
    snprintf(out, size, A8FN_DISKS "/%.31s%s%.255s", host, path[0] == '/' ? "" : "/", path);
    for (char *c = out + sizeof A8FN_DISKS; *c && *c != '/'; c++)
        if (strchr("\"*:<>?\\|", *c) || (unsigned char)*c < ' ') *c = '_';
}

static void disk_begin(int d, int slot, const char *host, const char *path, bool config) {
    memset(&dj, 0, sizeof dj);
    dj.d = d;
    dj.slot = slot;
    dj.host = host;
    dj.config = config;
    snprintf(dj.path, sizeof dj.path, "%.255s", path);
    dj.step = DJ_START;
}

// A copy whose saving stopped part of the way (the card's error, the
// Atari's time up, RESET): deleted, as it would be part old and part new,
// and the same size as the server's file. It's fetched again next time.
static void drop_copy(void) {
    const char *name;
    if (split(dj.copy, &name)) {
        const int n = name16(name, F->u16, FNIO_NAME);
        if (n > 0) fs_delete(&F->fs, F->pb, F->u16, n);
    }
}

// 0 still working; 'C' mounted; 'E' not
static int disk_step(void) {
    switch (dj.step) {
    case DJ_START: {
        if (!dj.path[0]) return 'E';
        if (is_sd(dj.host)) {
            if (!get_begin(dj.path, &dj.size) || !(dj.dst = img_alloc(dj.size))) return 'E';
            get.dst = dj.dst;
            dj.step = DJ_CARD;
            return 0;
        }
        // a server's: is the copy on the card the file the server has now?
        copy_of(dj.copy, sizeof dj.copy, dj.host, dj.path);
        fs_file_t e;
        dj.have_copy = card() && fs_find(&F->fs, dj.copy, &e) == FS_OK && !e.is_dir;
        dj.copy_size = dj.have_copy ? (uint32_t)e.size : 0;
        fnio_stat_t st;
        const int r = fnio_stat(dj.host, dj.path, &st);
        if (r == FNIO_BUSY) return 0;
        const bool same = r == FNIO_OK && dj.have_copy && dj.copy_size == st.size && dj.slot >= 0 &&
                          F->msize[dj.slot] == st.size && F->mtime[dj.slot] == st.mtime;
        const bool same_boot = r == FNIO_OK && dj.have_copy && dj.copy_size == st.size && dj.slot < 0;
        const bool away = r == FNIO_OFFLINE || r == FNIO_ERR;
        if ((away && dj.have_copy) || same || same_boot) {      // the copy: the same, or the server's out of reach
            if (!get_begin(dj.copy, &dj.size) || !(dj.dst = img_alloc(dj.size))) return 'E';
            get.dst = dj.dst;
            dj.step = DJ_CARD;
            return 0;
        }
        if (r != FNIO_OK || st.dir || !st.size || !(dj.dst = img_alloc(st.size))) return 'E';
        dj.size = st.size;
        dj.mtime = st.mtime;
        dj.at = 0;
        dj.step = DJ_DOWNLOAD;
        return 0;
    }
    case DJ_CARD: {
        const int r = get_step(true);
        if (r < 0) return 'E';
        if (r == 0) return 0;
        dj.step = DJ_MOUNT;
        return 0;
    }
    case DJ_DOWNLOAD: {
        uint32_t got = 0;
        const int r = fnio_get(dj.host, dj.path, dj.dst, dj.size, &got);
        if (r == FNIO_BUSY) return 0;       // (the body comes in by cvnet_poll(), in the loop)
        if (r != FNIO_OK || got != dj.size) return 'E';
        // kept on the card: written over if it's the same size, made again if
        // not (deleted if the saving stops part of the way: drop_copy)
        if (!put_begin(dj.copy, dj.dst, dj.size)) {
            dj.step = DJ_MOUNT;             // (no room on the card: it's mounted all the same)
            return 0;
        }
        dj.step = DJ_SAVE;
        return 0;
    }
    case DJ_SAVE: {
        const int r = put_step(true);
        if (r == 0) return 0;
        if (r < 0) drop_copy();
        else if (dj.slot >= 0) {
            F->msize[dj.slot] = dj.size;
            F->mtime[dj.slot] = dj.mtime;
            save_settings();
        }
        dj.step = DJ_MOUNT;
        return 0;
    }
    case DJ_MOUNT:
        if (!drive_on(dj.d, dj.dst, dj.size, dj.config)) {
            drive_off(dj.d);
            return 'E';
        }
        if (!dj.config) boot_config = false;
        return 'C';
    }
    return 'E';
}

// The boot disk for a boot mode, as FujiNet has them: 0 CONFIG, 1
// mount-and-boot, 2 the lobby (from FujiNet's server), 3 the high speed one
static void boot_disk(int mode) {
    static const char *const CARD[] = {A8FN_CONFIG, A8FN_DISKS "/mount-and-boot.atr", NULL,
                                       A8FN_DISKS "/hisioboot-fujinet.atr"};
    if (mode == 2) disk_begin(0, -1, "tnfs.fujinet.online", "/ATARI/_lobby.xex", true);
    else disk_begin(0, -1, NULL, CARD[mode >= 0 && mode <= 3 ? mode : 0], true);
}

// ---- app keys -------------------------------------------------------------------------
static struct {
    uint16_t creator;
    uint8_t app, key;
    int8_t mode;                    // -1 none, 0 read, 1 write, 2 read 256
} ak = {0, 0, 0, -1};

static const char *key_path(void) {
    snprintf(F->pa, sizeof F->pa, A8FN_SETTINGS "/%04x%02x%02x.key", ak.creator, ak.app, ak.key);
    return F->pa;
}

// ---- running a command -----------------------------------------------------------------
static uint32_t seed = 0x2545F491u;
static uint32_t rnd(void) {
    seed ^= time_us_32();
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}

static uint8_t units_open;          // the N: units the Atari has open ($71: bit 0)

// ---- the netstream -----------------------------------------------------------------
// FujiNet's netstream (netstream.cpp, sioFuji.cpp's sio_enable_netstream):
// $70 $F0 names the host (aux1 and aux2 the port, high byte first) in a
// 64-byte frame: the host, 0, flags (bit 0 TCP, else UDP; bit 1 send
// "REGISTER"), AUDF3. "STOP" turns it off. Then, while the Atari holds the
// motor line on, the bytes it sends out of the serial port go to the
// connection, and what comes back goes into SERIN at the speed AUDF3 sets,
// a byte at a time as the Atari takes them (none is lost). With the motor
// off the serial port is SIO's, and the connection's bytes wait. A command
// frame while the motor is on ends the stream, as on a FujiNet. A FujiNet
// answers $F0 at once and connects after; this one answers once it's
// connected, or with an error when it can't, so a game can say so at once.
// The connection is a network unit of the adapter's that the Atari isn't
// using, N8: first.
enum { NS_OFF, NS_OPENING, NS_ON };
static struct {
    uint8_t state, unit;
    bool motor;
    uint16_t rx_in, rx_out, tx_in, tx_out;      // the rings in F (free-running)
    uint32_t sent, got, dropped;                // bytes, for the trace
} ns;
int A8_FujiStreamOn;                // (sio.h) the serial port is the stream's: on, and the motor too

static void stream_flag(void) { A8_FujiStreamOn = ns.state == NS_ON && ns.motor; }

static void stream_off(void) {
    if (ns.state != NS_OFF) {
        TRACE("stream off: %u sent, %u got, %u dropped\n", (unsigned)ns.sent, (unsigned)ns.got, (unsigned)ns.dropped);
        fnio_stream_close();
    }
    ns.state = NS_OFF;
    ns.rx_in = ns.rx_out = ns.tx_in = ns.tx_out = 0;
    stream_flag();
}

// A unit the Atari isn't using, for the clock's time server and the
// netstream (N8: first; not the stream's)
static uint8_t free_unit(void) {
    for (int u = 7; u >= 0; u--)
        if (!(units_open & 1u << u) && !(ns.state != NS_OFF && ns.unit == 0x71 + u)) return (uint8_t)(0x71 + u);
    return 0;
}

static int stream_enable(void) {
    const uint8_t *io = F->io;
    char host[64];
    const size_t n = strnlen((const char *)io, 63);
    memcpy(host, io, n);
    host[n] = 0;
    const uint8_t flags = io[n + 1];
    if (rq.step == 0) {
        stream_off();
        if (!strcmp(host, "STOP")) return 'C';
        const unsigned port = (unsigned)(rq.aux1 << 8 | rq.aux2);
        ns.unit = free_unit();
        if (!host[0] || !ns.unit) return 'E';
        snprintf(F->ns_spec, sizeof F->ns_spec, "N:%s://%s:%u/", flags & 1 ? "TCP" : "UDP", host, port ? port : 5004);
        ns.state = NS_OPENING;
        ns.sent = ns.got = ns.dropped = 0;
        rq.step = 1;
    }
    const int r = fnio_stream_open(ns.unit, F->ns_spec, (flags & 2) != 0);
    if (r == FNIO_BUSY) return 0;
    if (r != FNIO_OK) {
        TRACE("stream %s: can't (%d)\n", F->ns_spec, r);
        ns.state = NS_OFF;
        return 'E';
    }
    TRACE("stream on: %s, N%u:, AUDF3 %u\n", F->ns_spec, ns.unit - 0x70u, io[n + 2]);
    ns.state = NS_ON;
    stream_flag();
    return 'C';
}

// Each pass of the main loop: bytes between the rings and the connection
static void stream_pump(void) {
    const uint16_t tx = (uint16_t)(ns.tx_in - ns.tx_out), rx = (uint16_t)(NS_RX - (uint16_t)(ns.rx_in - ns.rx_out));
    const uint16_t tx_at = ns.tx_out & (NS_TX - 1), rx_at = ns.rx_in & (NS_RX - 1);
    const uint16_t n = ns.state == NS_ON ? (tx < NS_TX - tx_at ? tx : (uint16_t)(NS_TX - tx_at)) : 0;
    const uint16_t room = ns.state == NS_ON ? (rx < NS_RX - rx_at ? rx : (uint16_t)(NS_RX - rx_at)) : 0;
    uint16_t took, gave;
    fnio_stream_pump(F->ns_tx + tx_at, n, &took, F->ns_rx + rx_at, room, &gave);
    ns.tx_out = (uint16_t)(ns.tx_out + took);
    ns.rx_in = (uint16_t)(ns.rx_in + gave);
    ns.sent += took;
    ns.got += gave;
}

// atari800's side (sio.h): the motor line, a command frame, SEROUT, SERIN
void A8_FujiMotor(int on) {
    ns.motor = on != 0;
    stream_flag();
}
void A8_FujiCommandFrame(void) {
    if (A8_FujiStreamOn) {
        TRACE("stream: a command frame with the motor on\n");
        stream_off();
    }
}
void A8_FujiStreamOut(UBYTE b) {
    if ((uint16_t)(ns.tx_in - ns.tx_out) >= NS_TX) {
        ns.dropped++;
        return;
    }
    F->ns_tx[ns.tx_in++ & (NS_TX - 1)] = b;
}
int A8_FujiStreamWaiting(void) { return ns.rx_in != ns.rx_out; }
int A8_FujiStreamIn(void) {
    if (!A8_FujiStreamOn || ns.rx_in == ns.rx_out) return -1;
    return F->ns_rx[ns.rx_out++ & (NS_RX - 1)];
}

static int clock_run(void) {
    uint8_t *io = F->io;
    switch (rq.cmd) {
    case 0x99:
    case 't': {
        char *tz = rq.cmd == 't' ? F->tz : F->alt_tz;
        const size_t n = rq.len < 63 ? rq.len : 63;
        memcpy(tz, io, n);
        tz[n] = 0;
        for (char *c = tz; *c; c++)
            if (*c < 0x20 || *c > 0x7E) *c = 0;
        return rq.cmd == 't' && !save_settings() ? 'E' : 'C';
    }
    case 'L': io[0] = (uint8_t)(strlen(F->tz[0] ? F->tz : "UTC") + 1); return 'C';
    case 'G': snprintf((char *)io, rq.len, "%s", F->tz[0] ? F->tz : "UTC"); return 'C';
    }
    const int r = a8clock_sync(free_unit(), F->sntp, rq.step == 0);
    rq.step = 1;
    if (r == 0) return 0;
    if (r < 0) return 'E';
    const char *tz = (rq.cmd == 0x9A || rq.aux1 == 1) && F->alt_tz[0] ? F->alt_tz : F->tz;
    return a8clock_format(rq.cmd, tz, io, rq.len) ? 'C' : 'E';
}

// When the plugin started, when its USB port became a host, and when the
// adapter came (0: not yet, or it isn't there), by time_us_32()
// (a8fuji_task keeps host_at and adapter_at)
static uint32_t started_at;
#if CVUSB_NET
static uint32_t host_at, adapter_at;
#endif

// GET_WIFI_ENABLED. CONFIG asks once, as it starts, and after a 0 it never
// opens a server's folder (input.c: Return on a host that isn't SD does
// nothing) until the Wi-Fi is connected from its adapter page (C, then C).
// A FujiNet says 1, its setting, even while it's still joining its
// network; CONFIG then waits for it on its connecting screen. Here the
// adapter comes a few seconds after the plugin starts (the USB port's
// host, then its HELLO), and joins its network after that, so the answer
// waits, as a FujiNet that's starting would:
//   - no adapter yet, while one may be coming: the port not a host yet, a
//     serial device on it asked who it is, or nothing on it until ENUM_WAIT
//     after it became a host (a device, through a hub, takes a moment);
//     until ADAPTER_WAIT after the plugin started at most
//   - an adapter that's just come (its Wi-Fi state not in yet), or joining:
//     until JOIN_WAIT after it came
// and never past HOLD_MAX from the command (CONFIG's timeout is 15 s).
// Then 1 with a FujiNet adapter that's online or joining (CONFIG waits on
// its connecting screen for one still joining); else 0 (no adapter, no
// network saved on it, a join that failed: the hosts at once, the card's
// SD host works, and the cart's own Wi-Fi setup is the one to use: CONFIG's
// scan and password screens can't set the adapter up).
#define ADAPTER_WAIT 8000000u
#define ENUM_WAIT    4000000u
#define KNOWN_AFTER  600000u        // the adapter's status, in after its HELLO
#define JOIN_WAIT    10000000u
#define HOLD_MAX     12000000u
static int wifi_enabled(void) {
    F->io[0] = 0;
#if CVUSB_NET
    const uint32_t t = time_us_32();
    if (rq.step == 0) {
        rq.k = t;
        rq.step = 1;
    }
    const bool hold_ok = t - rq.k < HOLD_MAX;
    cvnet_wifi_t w;
    if (!cvnet_adapter() || !cvnet_wifi(&w)) {
        cvnet_link_t l;
        cvnet_link(&l);
        const cvusb_mode_t m = cvusb_mode();
        const bool coming = m == CVUSB_NONE || m == CVUSB_WAITING ? true
                            : m != CVUSB_HOST                     ? false     // (a computer has the port)
                            : l.port                              ? l.state == 1
                                                                  : !host_at || t - host_at < ENUM_WAIT;
        if (hold_ok && coming && t - started_at < ADAPTER_WAIT) return 0;
        TRACE("wifi enabled: 0, no adapter (after %u ms)\n", (unsigned)((t - rq.k) / 1000));
        return 'C';
    }
    const uint32_t since = adapter_at ? t - adapter_at : 0;
    if (hold_ok && (since < KNOWN_AFTER || (w.state == CVNET_WIFI_JOINING && since < JOIN_WAIT))) return 0;
    F->io[0] = (cvnet_adapter_features() & CVNET_FEAT_FUJI) &&
               (w.state == CVNET_WIFI_ONLINE || w.state == CVNET_WIFI_JOINING);
    TRACE("wifi enabled: %u (Wi-Fi state %u, after %u ms)\n", F->io[0], w.state, (unsigned)((t - rq.k) / 1000));
#endif
    return 'C';
}

static const char *host_of(int hs) { return hs >= 0 && hs < HOSTS && F->host[hs][0] ? F->host[hs] : NULL; }

// The command in rq, with its data frame in F->io: 0 not done yet, else
// 'C' or 'E'. The answer of a read goes in F->io, rq.len bytes.
static int run(void) {
    uint8_t *io = F->io;
    const int a1 = rq.aux1, a2 = rq.aux2;
    if (rq.dev == 0x45) return clock_run();
    if (rq.dev != 0x70) {                                   // N1: to N8:
        if (rq.cmd == 0xFF) {
            const cmd_t *c = find(NET, sizeof NET / sizeof NET[0], a1);
            io[0] = c ? c->dir : 0xFF;
            return 'C';
        }
        if (rq.cmd == '?') {
            io[0] = 40;
            return 'C';
        }
        uint16_t got;
        bool ack;
        uint8_t status;
        const int r = fnio_net(rq.dev, rq.cmd, rq.aux1, rq.aux2, io, rq.dir == 0x80 ? rq.len : 0, io,
                               rq.dir == 0x40 ? rq.len : 0, &got, &ack, &status);
        if (r == FNIO_BUSY) return 0;
        const uint8_t bit = (uint8_t)(1u << ((rq.dev - 0x71) & 7));
        if (rq.cmd == 'O') units_open = r == FNIO_OK && ack && status == 1 ? units_open | bit : units_open & ~bit;
        if (rq.cmd == 'C') units_open &= (uint8_t)~bit;
        if (rq.dir == 0x40 && got < rq.len) memset(io + got, 0, rq.len - got);
        if (rq.cmd == 'S') return r == FNIO_OK && ack ? 'C' : 'E';       // (its error is in the status's 4th byte)
        return r == FNIO_OK && ack && status == 1 ? 'C' : 'E';
    }
    switch (rq.cmd) {
    case 0xFF:                                              // RESET: as if it had just started
        stream_off();
        fnio_reset();
        units_open = 0;
        dir_open = false;
        kept_at = 0;
        ak.creator = 0;
        ak.mode = -1;
        return 'C';
    case 0xFE: {                                            // GET_SSID
        adapter_t a;
        adapter(&a);
        memcpy(io, a.ssid, 33);
        return 'C';
    }
    case 0xFD: {                                            // SCAN_NETWORKS: the one the adapter's on
        adapter_t a;
        adapter(&a);
        io[0] = a.online;
        return 'C';
    }
    case 0xFC: {                                            // GET_SCAN_RESULT
        adapter_t a;
        adapter(&a);
        if (a1 == 0 && a.online) {
            memcpy(io, a.ssid, 33);
            io[33] = (uint8_t)a.rssi;
        }
        return 'C';
    }
    case 0xFB: return 'C';                                  // SET_SSID: the cart's menu sets up Wi-Fi
    case 0xFA: {                                            // GET_WIFISTATUS: 3 connected, 4 a join
        io[0] = 6;                                          // failed, 6 not (yet)
#if CVUSB_NET
        cvnet_wifi_t w;                                     // (4: CONFIG's connecting screen stops)
        if (cvnet_wifi(&w)) io[0] = w.state == CVNET_WIFI_ONLINE ? 3 : w.state == CVNET_WIFI_OFFLINE ? 4 : 6;
#endif
        return 'C';
    }
    case 0xEA: return wifi_enabled();                       // GET_WIFI_ENABLED
    case 0xF0: return stream_enable();                      // the netstream
    case 0xE8:                                              // GET_ADAPTERCONFIG
    case 0xC4: {                                            // GET_ADAPTERCONFIG_EXTENDED
        fnio_wifi_t w;                                      // (the adapter asked: Parrot Wi-Fi 0.2.2)
        if (fnio_wifi(&w) == FNIO_BUSY) return 0;
        adapter_config(io, rq.cmd == 0xC4, &w);
        return 'C';
    }
    case 0xF4: memcpy(io, F->host, 256); return 'C';        // READ_HOST_SLOTS
    case 0xF3:                                              // WRITE_HOST_SLOTS
        memcpy(F->host, io, 256);
        for (int i = 0; i < HOSTS; i++) F->host[i][31] = 0;
        return save_settings() ? 'C' : 'E';
    case 0xF2: device_slots(io); return 'C';                // READ_DEVICE_SLOTS
    case 0xF1:                                              // WRITE_DEVICE_SLOTS: hosts and modes (not names)
        for (int i = 0; i < DISKS; i++) {
            F->shost[i] = io[i * 38];
            F->smode[i] = io[i * 38 + 1] & ~MODE_MOUNTED;
        }
        return save_settings() ? 'C' : 'E';
    case 0xE2: {                                            // SET_DEVICE_FULLPATH: aux2 host << 4 | mode
        const int hs = a2 >> 4;
        if (a1 >= DISKS || hs >= HOSTS) return 'E';
        io[PATHMAX - 1] = 0;
        if (!io[0]) F->shost[a1] = NO_HOST;
        else {
            snprintf(F->path[a1], PATHMAX, "%.255s", (const char *)io);
            F->shost[a1] = (uint8_t)hs;
        }
        F->smode[a1] = a2 & 0x0F;
        return save_settings() ? 'C' : 'E';
    }
    case 0xDA:                                              // GET_DEVICE_FULLPATH
        if (a1 >= DISKS) return 'E';
        strncpy((char *)io, F->path[a1], PATHMAX);
        return 'C';
    case 0xE1:                                              // SET_HOST_PREFIX
        if (a1 >= HOSTS) return 'E';
        io[PATHMAX - 1] = 0;
        snprintf(F->prefix[a1], PATHMAX, "%.255s", (const char *)io);
        return 'C';
    case 0xE0:                                              // GET_HOST_PREFIX
        if (a1 >= HOSTS) return 'E';
        strncpy((char *)io, F->prefix[a1], PATHMAX);
        return 'C';
    case 0xF9: {                                            // MOUNT_HOST
        const char *h = host_of(a1);
        if (!h) return 'E';
        if (is_sd(h)) return card() ? 'C' : 'E';
        const int r = fnio_host(h);
        return r == FNIO_BUSY ? 0 : r == FNIO_OK ? 'C' : 'E';
    }
    case 0xE6: return a1 < HOSTS ? 'C' : 'E';               // UNMOUNT_HOST
    case 0xF7: {                                            // OPEN_DIRECTORY: path, 0, a filter ("*.atr")
        const char *h = host_of(a1);
        if (!h) return 'E';
        if (rq.step == 0) {
            io[255] = 0;
            const char *path = (const char *)io;
            const size_t n = strlen(path);
            filter[0] = 0;
            if (n + 2 < 256) snprintf(filter, sizeof filter, "%.63s", path + n + 1);
            snprintf(F->pa, sizeof F->pa, "%.255s", path[0] ? path : "/");
            const size_t k = strlen(F->pa);
            if (k > 1 && F->pa[k - 1] == '/') F->pa[k - 1] = 0;
            if (kept_at && !is_sd(h) && time_us_32() - kept_at < KEEP_US && !strcmp(F->kept_host, h) &&
                !strcmp(F->kept_pa, F->pa) && !strcmp(F->kept_filter, filter)) {
                kept_at = time_us_32() | 1;
                dir_pos = 0;
                dir_open = true;
                return 'C';
            }
            kept_at = 0;
            dir_open = false;
            dir_n = dir_pos = dir_first = 0;
            names_at = 0;
            rq.k = 0;
            if (is_sd(h) && (!card() || fs_dir_open_path(&F->fs, &F->dir, F->pa) != FS_OK)) return 'E';
            rq.step = is_sd(h) ? 3 : 1;
        }
        if (rq.step == 1) {                                 // a server's folder: is it there?
            fnio_stat_t st;
            const int r = fnio_stat(h, F->pa, &st);
            if (r == FNIO_BUSY) return 0;
            if (r == FNIO_OFFLINE || r == FNIO_ERR) {
                rq.step = 4;                                // out of reach: the disks kept from it
                dir_note("(server out of reach)");
            } else {
                if (r != FNIO_OK || !st.dir) return 'E';
                rq.step = 2;
            }
        }
        if (rq.step == 2) {                                 // its entries
            for (;; rq.k++) {
                if ((rq.k & 15) == 15 && time_up()) return 0;
                const int r = fnio_dir(h, F->pa, rq.k, &F->de);
                if (r == FNIO_BUSY) return 0;
                if (r == FNIO_NONE) break;
                if (r == FNIO_NOLIST && rq.k == 0) {        // can't be listed: the disks kept from it
                    rq.step = 4;
                    dir_note("(update Parrot Wi-Fi to list)");
                    break;
                }
                if (r != FNIO_OK) return 'E';
                dir_add(F->de.name, F->de.size, F->de.dir);
            }
        }
        if (rq.step == 4) {
            copy_of(F->pb, sizeof F->pb, h, F->pa);
            const size_t k = strlen(F->pb);
            if (F->pb[k - 1] == '/') F->pb[k - 1] = 0;
            rq.step = card() && fs_dir_open_path(&F->fs, &F->dir, F->pb) == FS_OK ? 3 : 5;
        }
        if (rq.step == 3) {                                 // a folder on the card
            for (;; rq.k++) {
                if ((rq.k & 15) == 15 && time_up()) return 0;
                fs_file_t e;
                const int r = fs_dir_next(&F->fs, &F->dir, &e);
                if (r < 0) return 'E';
                if (r == 0) break;
                if (!(e.attr & (FS_A_HIDDEN | FS_A_SYSTEM))) dir_add(F->dir.lname, (uint32_t)e.size, e.is_dir);
            }
        }
        dir_sort();
        dir_open = true;
        const size_t n = strlen(F->pa) + 1;
        if (!is_sd(h) && dir_first == 0 && n <= PATHMAX) {    // (not a note's: it may be online soon)
            snprintf(F->kept_host, sizeof F->kept_host, "%s", h);
            memcpy(F->kept_pa, F->pa, n);
            memcpy(F->kept_filter, filter, sizeof F->kept_filter);
            kept_at = time_us_32() | 1;
        }
        return 'C';
    }
    case 0xF6:                                              // READ_DIR_ENTRY: aux1 its length, aux2 flags
        if (!dir_open || (a2 & 0xC0) == 0xC0) return 'E';   // (block mode, $C0 and up: not done)
        dir_entry(io, a1, (uint8_t)a2);
        return 'C';
    case 0xF5: dir_open = false; return 'C';                // CLOSE_DIRECTORY
    case 0xE4: dir_pos = a1 | a2 << 8; return 'C';          // SET_DIRECTORY_POSITION
    case 0xE5:                                              // GET_DIRECTORY_POSITION
        io[0] = (uint8_t)dir_pos;
        io[1] = (uint8_t)(dir_pos >> 8);
        return 'C';
    case 0xF8: {                                            // MOUNT_IMAGE: aux1 the slot, aux2 the mode
        if (rq.step == 0) {
            if (a1 >= DISKS || !host_of(F->shost[a1])) return 'E';
            disk_begin(a1, a1, host_of(F->shost[a1]), F->path[a1], false);
            rq.step = 1;
        }
        return disk_step();
    }
    case 0xD7: {                                            // MOUNT_ALL
        if (rq.step == 0) {
            rq.k = 0;
            rq.step = 1;
        }
        while (rq.k < DISKS) {
            const int i = (int)rq.k;
            if (rq.step == 1) {
                if (!host_of(F->shost[i]) || !F->path[i][0]) {
                    rq.k++;
                    continue;
                }
                disk_begin(i, i, host_of(F->shost[i]), F->path[i], false);
                rq.step = 2;
            }
            const int r = disk_step();
            if (r == 0) return 0;
            if (r != 'C') return 'E';
            rq.step = 1;
            rq.k++;
        }
        boot_config = false;            // (each disk mounted says so; with none, FujiNet says so too)
        arm_xex();
        return 'C';
    }
    case 0xE9:                                              // UNMOUNT_IMAGE: the drive, and the slot
        if (a1 >= DISKS) return 'E';
        drive_off(a1);
        F->shost[a1] = NO_HOST;
        F->smode[a1] = MODE_READ;
        F->path[a1][0] = 0;
        return save_settings() ? 'C' : 'E';
    case 0xD9:                                              // CONFIG_BOOT: 0, CONFIG out of D1 unless slot 1 has a disk
        if (!a1 && F->shost[0] == NO_HOST && drv[0].config) drive_off(0);
        arm_xex();
        return 'C';
    case 0xD6: {                                            // SET_BOOT_MODE: the boot disk into D1
        if (rq.step == 0) {
            boot_mode = (uint8_t)a1;
            boot_disk(a1);
            rq.step = 1;
        }
        const int r = disk_step();
        if (r == 0) return 0;
        boot_config = true;
        arm_xex();
        return r;
    }
    case 0xDC:                                              // OPEN_APPKEY: creator, app, key, mode
        ak.creator = (uint16_t)(io[0] | io[1] << 8);
        ak.app = io[2];
        ak.key = io[3];
        ak.mode = (int8_t)io[4];
        if (!card_ok || !ak.creator || ak.mode < 0 || ak.mode > 2) {
            ak.creator = 0;
            ak.mode = -1;
            return 'E';
        }
        return 'C';
    case 0xDB: ak.creator = 0; ak.mode = -1; return 'C';    // CLOSE_APPKEY
    case 0xDD: {                                            // READ_APPKEY: its length, then 64 bytes
        uint32_t size;
        if (!ak.creator || ak.mode == 1 || !get_begin(key_path(), &size)) return 'C';   // none: length 0
        if (size > 64) size = 64;
        get.size = size;
        get.dst = io + 2;
        if (get_step(false) != 1) size = 0;
        memset(io + 2 + size, 0, 64 - size);
        io[0] = (uint8_t)size;
        io[1] = 0;
        return 'C';
    }
    case 0xDE: {                                            // WRITE_APPKEY: aux its length, 64 bytes
        uint32_t n = (uint32_t)(a1 | a2 << 8);
        if (!ak.creator || ak.mode != 1) return 'E';
        if (n > 64) n = 64;
        const char *path = key_path();
        ak.creator = 0;
        ak.mode = -1;
        return put_file(path, io, n) ? 'C' : 'E';
    }
    case 0xD3: {                                            // RANDOM_NUMBER
        const uint32_t r = rnd();
        memcpy(io, &r, 4);
        return 'C';
    }
    case 0xBB: {                                            // GENERATE_GUID: a version 4 UUID
        static const char HEX[] = "0123456789abcdef";
        for (int i = 0; i < 36; i++)
            io[i] = i == 8 || i == 13 || i == 18 || i == 23 ? '-' : i == 14 ? '4'
                  : i == 19 ? HEX[(rnd() & 3) | 8] : HEX[rnd() & 15];
        io[36] = 0;
        return 'C';
    }
    case 0x53: return 'C';                                  // STATUS: 4 zeros
    case 0x3F: io[0] = 40; return 'C';                      // HSIO_INDEX: the standard speed
    case 0xE3: return 'C';                                  // SET_HSIO_INDEX
    }
    return 'E';
}

static void finish(int r) {
    if (r) {
        TRACE("fuji %02X %02X %02X %02X: %c\n", rq.dev, rq.cmd, rq.aux1, rq.aux2, r);
        rq.result = (uint8_t)r;
        rq.state = R_DONE;
    }
}

// A slow command's time: up to half a second before the Atari's own
// timeout (its DCB's DTIM, 64 frames each; 255 for 0), and 30 seconds at
// most. Past it, the command ends with an error ('E', SIO's 144), what it
// had going cancelled, as a FujiNet whose mount failed answers. The Atari
// waits no longer than this, however slow the network, the server or the
// card, and however busy the plugin.
#define EARLY 30
#define LONGEST (30 * 60)
static void deadline_set(void) {
    const int t = MEMORY_dGetByte(0x306);
    int f = (t ? t : 255) * 64;
    if (f > LONGEST) f = LONGEST;
    rq.dead = Atari800_nframes + (f > 2 * EARLY ? f - EARLY : f / 2);
}
// What a slow command had going, stopped: its request to the adapter, and
// a disk copy it was saving
static void stop(void) {
    if (rq.state != R_RUN) return;
    if (rq.dev == 0x70 && rq.cmd == 0xF0) stream_off();
    fnio_cancel();
    if (dj.step == DJ_SAVE) drop_copy();
    dj.step = DJ_START;
}
static void overdue(void) {
    if (rq.state != R_RUN || Atari800_nframes - rq.dead < 0) return;
    TRACE("fuji %02X %02X: out of time\n", rq.dev, rq.cmd);
    stop();
    finish('E');
}

// The Atari asking D1 for its status or first sector. In a cold start's
// boot (BOOT? $09 still 0, COLDST $244 not), an .xex in D1 boots, as
// FujiNet's own loader has it: a game the lobby mounted, or after a failed
// mount the lobby again (the boot disk, while boot_config). Never while a
// program runs, as the loader then answers every drive's reads.
void A8_FujiBoot(void) {
    if (!MEMORY_dGetByte(0x09) && MEMORY_dGetByte(0x244)) a8v_new_program();    // (another disk or game boots)
    if (F && drv[0].kind == DK_XEX && (boot_config || !drv[0].config) && !BINLOAD_start_binloading &&
        !MEMORY_dGetByte(0x09) && MEMORY_dGetByte(0x244))
        arm_xex();
}

// ---- atari800's side (sio.h) -------------------------------------------------------
int A8_FujiAccept(int dev, int cmd, int aux1, int aux2, int *dir, int *len) {
    const cmd_t *c = dev == 0x70   ? find(FUJI, sizeof FUJI / sizeof FUJI[0], cmd)
                     : dev == 0x45 ? find(CLOCK, sizeof CLOCK / sizeof CLOCK[0], cmd)
                                   : find(NET, sizeof NET / sizeof NET[0], cmd);
    stop();
    rq.state = R_IDLE;
    if (!c || !F) {
        TRACE("fuji %02X %02X %02X %02X: NAK\n", dev, cmd, aux1, aux2);
        return 'N';
    }
    int n = c->len == AUX ? aux1 | aux2 << 8 : c->len == AUX1 ? aux1 : c->len;
    if (c->len == TZLEN) n = (int)strlen(F->tz[0] ? F->tz : "UTC") + 1;
    if (n > IO_MAX || (c->len == AUX1 && n == 0)) return 'N';
    rq.dev = (uint8_t)dev;
    rq.cmd = (uint8_t)cmd;
    rq.aux1 = (uint8_t)aux1;
    rq.aux2 = (uint8_t)aux2;
    rq.dir = c->dir;
    rq.len = (uint16_t)n;
    rq.slow = c->slow;
    *dir = c->dir;
    *len = n;
    return 'A';
}

void A8_FujiStart(UBYTE const *data, int len) {
    if (rq.dir == 0x40 || rq.dir == 0x00) memset(F->io, 0, rq.len);
    else if (data != F->io) {
        memset(F->io, 0, rq.len);
        memcpy(F->io, data, (size_t)(len < rq.len ? len : rq.len));
    }
    rq.state = R_RUN;
    rq.step = 0;
    rq.k = 0;
    deadline_set();
    if (!rq.slow) finish(run());
}

int A8_FujiResult(UBYTE *data, int max, int *len) {
    overdue();
    if (rq.state == R_RUN) return 0;
    *len = 0;
    if (rq.state != R_DONE) return 'E';
    rq.state = R_IDLE;
    if (rq.result == 'C' && rq.dir == 0x40) {
        *len = rq.len < max ? rq.len : max;
        if (data) memcpy(data, F->io, (size_t)*len);
    }
    return rq.result;
}

// The SIO patch's call: the DCB at $300, the 6502 at $E459 until the answer
static struct {
    bool busy;
    uint8_t dev, cmd;
    uint16_t buf, dbyt;
    int until;                      // Atari800_nframes: the DCB's timeout
} sv;

int A8_FujiSIOV(int dev, int cmd) {
    if (!sv.busy || sv.dev != dev || sv.cmd != cmd) {
        const int dstats = MEMORY_dGetByte(0x303), aux1 = MEMORY_dGetByte(0x30a), aux2 = MEMORY_dGetByte(0x30b);
        const int tmo = MEMORY_dGetByte(0x306);
        sv.buf = (uint16_t)MEMORY_dGetWord(0x304);
        sv.dbyt = (uint16_t)MEMORY_dGetWord(0x308);
        int dir, len;
        if (A8_FujiAccept(dev, cmd, aux1, aux2, &dir, &len) != 'A') {
            // N: commands this table doesn't know go to the unit as the DCB has them
            if (dev == 0x70 || dev == 0x45 || !F || !(dstats & 0xC0) || (dstats & 0xC0) == 0xC0 || sv.dbyt > IO_MAX) return 'N';
            rq.dev = (uint8_t)dev, rq.cmd = (uint8_t)cmd, rq.aux1 = (uint8_t)aux1, rq.aux2 = (uint8_t)aux2;
            rq.dir = (uint8_t)(dstats & 0xC0);
            rq.len = sv.dbyt;
            rq.slow = SLOW;
        }
        if (rq.dir == 0x80) MEMORY_CopyFromMem(sv.buf, F->io, rq.len);
        sv.busy = true;
        sv.dev = (uint8_t)dev;
        sv.cmd = (uint8_t)cmd;
        sv.until = Atari800_nframes + (tmo ? tmo : 255) * 64;
        MEMORY_dPutByte(0x42, 1);           // CRITIC, as the OS's SIO has it
        A8_FujiStart(F->io, rq.len);
    }
    overdue();
    if (rq.state == R_RUN) {
        if (Atari800_nframes - sv.until < 0) return -1;
        TRACE("fuji %02X %02X: the Atari's own timeout\n", dev, cmd);
        stop();                             // too long: a timeout, as the OS would have it
        rq.state = R_IDLE;
        sv.busy = false;
        return 0;
    }
    sv.busy = false;
    const int r = rq.state == R_DONE ? rq.result : 'E';
    rq.state = R_IDLE;
    if (r == 'C' && rq.dir == 0x40 && sv.dbyt) MEMORY_CopyToMem(F->io, sv.buf, sv.dbyt < rq.len ? sv.dbyt : rq.len);
    return r;
}

// ---- the plugin's side ----------------------------------------------------------------
uint32_t a8fuji_size(void) { return sizeof(fn_t) + fnio_size(); }

void a8fuji_init(void *state, bool mounted, uint8_t *lo, uint8_t *hi, void (*y)(void)) {
    F = state;
    memset(F->host, 0, offsetof(fn_t, dir) - offsetof(fn_t, host));       // (the card's fs_t is main.c's, mounted)
    fnio_init(F->local);
    yield = y;
    img_lo = img_top = lo;
    img_hi = hi;
    memset(drv, 0, sizeof drv);
    card_ok = false;
    if (mounted) {
        fs_set_writer(&F->fs, cvsd_write);
        card_ok = true;
    }
    if (card_ok) load_settings();
    else defaults();
    boot_config = false;
    started_at = time_us_32();
    memset(&ns, 0, sizeof ns);
    ns.motor = PIA_CA2 == 0;
    stream_flag();
}

void a8fuji_power_on(void) {
    const uint8_t *data;
    uint32_t size;
    if (!F || !a8_files_get("/GAME", &data, &size)) return;
    a8_files_add(DRIVE[0], data, size);
    drv[0].data = data;                     // (atari800 has it in D1 already, as /GAME)
    drv[0].size = size;
    drv[0].kind = DK_ATR;
    drv[0].config = true;
    boot_config = true;
}

void a8fuji_entry(const char *home) {
    static const char TEXT[] = "FujiNet: this starts FujiNet's CONFIG from " A8FN_CONFIG "\r\n";
    fs_file_t e;
    if (!F || !card_ok || fs_find(&F->fs, A8FN_CONFIG, &e) != FS_OK || e.is_dir) return;
    snprintf(F->pa, sizeof F->pa, "%s/%s", home, A8FN_ENTRY);
    if (fs_find(&F->fs, home, &e) != FS_OK || !e.is_dir || fs_find(&F->fs, F->pa, &e) == FS_OK) return;
    memcpy(F->io, TEXT, sizeof TEXT - 1);
    put_file(F->pa, F->io, sizeof TEXT - 1);
}

void a8fuji_poll(uint32_t end) {
    if (!F || rq.state != R_RUN || !rq.slow) return;
    deadline = end;
    finish(run());
}

bool a8fuji_busy(void) { return F && rq.state == R_RUN; }

void a8fuji_task(void) {
    if (!F) return;
#if CVUSB_NET
    if (!host_at && cvusb_mode() == CVUSB_HOST) host_at = time_us_32() | 1;
    if (!cvnet_adapter()) adapter_at = 0;
    else if (!adapter_at) adapter_at = time_us_32() | 1;
#endif
    stream_pump();
}

void a8fuji_reset(bool cold) {
    if (!F) return;
    stop();
    stream_off();
    if (cold) {
        fnio_reset();
        units_open = 0;
        kept_at = 0;
        F->alt_tz[0] = 0;
    }
    rq.state = R_IDLE;
    sv.busy = false;
}
