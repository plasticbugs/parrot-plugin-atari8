// SPDX-License-Identifier: GPL-3.0-only
// a8fnio.h: the FujiNet's way out (a8fuji.c): its hosts, the servers it
// reads disks from, and its network units, N1: to N8:.
//
// Two files answer these calls, one or the other:
//   a8fnio_net.c    the cart's Wi-Fi adapter (built with NET, as the plugin
//                   is): a host is a TNFS server, fnio_stat cvnet_stat() of
//                   a tnfs:// URL, fnio_get cvnet_get() of one and fnio_dir
//                   the adapter's listing of a folder (FNIO_NOLIST from an
//                   adapter older than Parrot Wi-Fi 0.2.2), and a network
//                   unit is the adapter's (cvnet_fuji()).
//   a8fnio_local.c  stand-ins, for a build without NET: a host is a folder
//                   on the card, /FujiNet/Hosts/<host name>/, and a network
//                   unit echoes what it is sent.
//
// Every call may answer FNIO_BUSY: the caller calls it again, with the same
// arguments, on a later pass of the main loop, until it doesn't. A call is
// never left half done for another one, but a caller may give up on one
// (fnio_cancel) and start another.
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum {
    FNIO_OK = 0,
    FNIO_BUSY = 1,
    FNIO_ERR = -1,          // the host said no, or the request failed
    FNIO_NONE = -2,         // no such file or folder (or past a folder's last entry)
    FNIO_OFFLINE = -3,      // the host can't be reached: no adapter, no Wi-Fi, no answer
    FNIO_NOLIST = -4,       // fnio_dir: this way to the host can't list a folder
};

// ---- hosts (TNFS servers) ---------------------------------------------------------
#define FNIO_NAME 128       // a folder entry's name, with its 0

typedef struct {
    uint32_t size, mtime;   // mtime: seconds since 1970, 0 if the host doesn't say
    bool dir;
} fnio_stat_t;

typedef struct {
    char name[FNIO_NAME];
    uint32_t size, mtime;
    bool dir;
} fnio_ent_t;

// The host answers (TNFS: a mount): FNIO_OK, or FNIO_OFFLINE / FNIO_NONE.
int fnio_host(const char *host);
// A file's or folder's size and time. path: "/ATARI/Games/Jumpman.atr"
int fnio_stat(const char *host, const char *path, fnio_stat_t *st);
// The whole file into to, max bytes at most: FNIO_OK with *got its size
int fnio_get(const char *host, const char *path, uint8_t *to, uint32_t max, uint32_t *got);
// Entry k (from 0) of a folder, in the host's own order: FNIO_NONE past the last.
// Asking for k + 1 after k is the quick way through. FNIO_NOLIST: the host
// is there but can't be listed this way (the FujiNet then lists the disks
// from it that it has kept on the card).
int fnio_dir(const char *host, const char *path, uint32_t k, fnio_ent_t *e);

// ---- the Wi-Fi ----------------------------------------------------------------------
typedef struct {
    bool known;             // the network's details below (else 0): online, and an adapter that says
    uint8_t ip[4], netmask[4], gateway[4], dns[4], bssid[6];
    uint8_t mac[6];         // the adapter's own, whenever it says (0 if not)
} fnio_wifi_t;

// The Wi-Fi's details, for CONFIG's page about the adapter: FNIO_OK with *w
// filled, its unknown parts 0
int fnio_wifi(fnio_wifi_t *w);

// ---- network units (N1: to N8:) ----------------------------------------------------
// One command to a unit, as the adapter's FUJI transaction takes it: the
// unit ($71 to $78), the SIO command, aux1 and aux2, and the data frame from
// the Atari (len bytes, or none). Its answer: *ack false for a NAK; else
// *status (1, or one of FujiNet's error numbers: 144 and up) and up to want
// bytes of data in reply, *got of them.
int fnio_net(uint8_t unit, uint8_t cmd, uint8_t aux1, uint8_t aux2, const uint8_t *data, uint16_t len,
             uint8_t *reply, uint16_t want, uint16_t *got, bool *ack, uint8_t *status);

// ---- the netstream (FUJI $F0, a8fuji.c) ------------------------------------------
// One TCP or UDP connection, on a network unit the Atari isn't using, that
// the Atari's serial port talks through. The stream's transactions and the
// Atari's network commands share the adapter: one waits for the other, and
// neither cancels the other.
//
// fnio_stream_open: the unit and its device spec ("N:TCP://host:port/"),
// and reg to send "REGISTER" once connected: FNIO_BUSY until it is, then
// FNIO_OK, or why not (as the other calls). fnio_stream_pump: on each pass
// of the main loop, the bytes to send (out, n: *took of them taken) and
// room for what came (in, room: *gave bytes). FNIO_OK; FNIO_BUSY while it
// connects; FNIO_ERR while the connection is down (what is sent then is
// dropped, and the next bytes connect it again, as a FujiNet does).
// fnio_stream_close: the unit closed, in the background.
int fnio_stream_open(uint8_t unit, const char *spec, bool reg);
int fnio_stream_pump(const uint8_t *out, uint16_t n, uint16_t *took, uint8_t *in, uint16_t room, uint16_t *gave);
void fnio_stream_close(void);

// Give up on the call running, if one is (not the stream's)
void fnio_cancel(void);
// The Atari restarted, or the FujiNet was reset: every unit closed, the
// stream's too
void fnio_reset(void);

// The calls' own state, size bytes at mem (the FujiNet's, in PSRAM)
uint32_t fnio_size(void);
void fnio_init(void *mem);
