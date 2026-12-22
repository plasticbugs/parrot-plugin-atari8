// SPDX-License-Identifier: GPL-3.0-only
// a8fnio_net.c: a8fnio.h through the cart's Wi-Fi adapter (the kit's
// cvnet.h, Parrot Wi-Fi 0.2.1 or later): a host is a TNFS server
// (tnfs://host[:port]/path, CVNET_FEAT_TNFS), and N1: to N8: are the
// adapter's network units (cvnet_fuji(), CVNET_FEAT_FUJI).
//
// Built with NET (cvcart_features). Without it, a8fnio_local.c's stand-ins
// take this file's place.
//
// The adapter does one request at a time (cvnet_stat, cvnet_get) and one
// FUJI transaction at a time beside it. The FujiNet asks for one thing at a
// time too, so a call here starts its request, answers FNIO_BUSY while it
// runs, and gives the result when asked again with the same arguments. A
// different call in the meantime cancels the one running.
//
// The adapter's limits: a FUJI payload is 320 bytes at most and an answer
// 1,022, so a longer WRITE or READ goes as several transactions. The
// netstream has a unit of its own, and its transactions take turns with
// the Atari's: a call here waits while the stream's is out, and the stream
// starts none while an Atari command runs. A server's
// folder is listed with Parrot Wi-Fi 0.2.2 or later (CVNET_FEAT_TNFS_DIR):
// with an older adapter fnio_dir answers FNIO_NOLIST.
#include "cvusb.h"
#if CVUSB_NET
#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"

#include "cvnet.h"
#include "a8fnio.h"

enum { K_NONE, K_STAT, K_GET, K_NET, K_INFO };

typedef struct {
    // the request running: what it is, its URL (STAT and GET), where a GET goes
    uint8_t kind;
    char url[300];
    uint8_t *to;
    uint32_t max, got;
    bool too_big;
    // the FUJI transaction (or transactions) running
    bool net_out;                   // one is out: its answer is coming
    uint8_t unit, cmd, aux1, aux2;
    const uint8_t *data;
    uint16_t len, sent;             // a WRITE's bytes, and how many went
    uint8_t *reply;
    uint16_t want, rgot;            // a READ's bytes, and how many came
    uint16_t chunk;
    bool reset_done;                // FUJI RESET sent since the adapter came, or the Atari restarted
    // the folder being listed: its URL, where it is, and the entries read
    uint8_t dir;                    // D_NONE, D_OPENING, D_READING, D_OPEN
    bool dir_have, dir_end;         // entries in dir_buf still to take, and they're the folder's last
    uint32_t dir_k;                 // the entry cvnet_dir_next() gives next
    char dir_url[300];
    uint8_t dir_buf[CVNET_DIR_BUF_MAX];
    cvnet_wifi_info_t info;         // cvnet_wifi_info()'s answer
    // the netstream: its unit and state, the transaction it has out
    uint8_t s_state;                // S_OFF, S_OPEN (to be sent), S_OPENING, S_REG, S_ON, S_DOWN, S_CLOSE
    uint8_t s_unit, s_cmd;          // s_cmd: the transaction out ('O' 'W' 'S' 'R' 'C'), 0 none
    bool s_reg, s_first;            // "REGISTER" to send; connecting the first time
    int8_t s_why;                   // that failed: how (FNIO_ERR, FNIO_OFFLINE), for fnio_stream_open
    uint16_t s_waiting;             // bytes waiting at the adapter (its last STATUS)
    uint16_t s_have, s_at;          // a READ's bytes in s_buf, from s_at, not given yet
    uint32_t s_polled, s_tried;     // time_us_32(): the last STATUS, the last OPEN
    char s_spec[128];
    uint8_t s_buf[512];             // a READ's bytes (cvnet_fuji() puts them here)
} net_t;
enum { D_NONE, D_OPENING, D_READING, D_OPEN };
enum { S_OFF, S_OPEN, S_OPENING, S_REG, S_ON, S_DOWN, S_CLOSE };
static net_t *N;
static bool stream_idle(void);

void fnio_init(void *mem) {
    N = mem;
    memset(N, 0, sizeof *N);
}
uint32_t fnio_size(void) { return sizeof(net_t); }

// The adapter there, with the feature, and online: FNIO_OK, FNIO_OFFLINE,
// or FNIO_BUSY while it joins its network (just plugged in, or the cart
// just started: the Atari waits, as for a FujiNet that's starting)
static int can(uint16_t feature) {
    if (!cvnet_adapter() || !(cvnet_adapter_features() & feature)) return FNIO_OFFLINE;
    cvnet_wifi_t w;
    if (!cvnet_wifi(&w)) return FNIO_OFFLINE;
    return w.state == CVNET_WIFI_ONLINE ? FNIO_OK : w.state == CVNET_WIFI_JOINING ? FNIO_BUSY : FNIO_OFFLINE;
}

// (a path from the server's top, with its / or without, as FujiNet's lobby
// gives them: "fujiblast/atari/fujiblst.atr")
static bool url_of(const char *host, const char *path, char *out, size_t size) {
    const int n = snprintf(out, size, "tnfs://%s%s%s", host, path[0] == '/' ? "" : "/", path);
    return n > 0 && n < (int)size;
}

// How a request that ended badly reads to the FujiNet
static int failed(int r, const cvnet_job_t *j) {
    switch (r) {
    case CVNET_E_ADAPTER:
        if (j->why == CVNET_GET_TNFS) return j->http == 2 ? FNIO_NONE : FNIO_ERR;     // TNFS 2: no such file
        if (j->why == CVNET_GET_NO_WIFI || j->why == CVNET_GET_DNS || j->why == CVNET_GET_CONNECT ||
            j->why == CVNET_GET_TIMEOUT || j->why == CVNET_GET_HOST || j->why == CVNET_GET_CUT)
            return FNIO_OFFLINE;
        return FNIO_ERR;
    case CVNET_E_NO_ADAPTER:
    case CVNET_E_LOST:
    case CVNET_E_TIMEOUT:
    case CVNET_E_OLD:
    case CVNET_E_NO_RADIO:
        return FNIO_OFFLINE;
    default:
        return FNIO_ERR;
    }
}

// A request of this kind and URL: started if it isn't running (FNIO_BUSY),
// or how it went. start() starts it, as cvnet_stat() or cvnet_get() do.
static int request(uint8_t kind, const char *url, int (*start)(void)) {
    if (N->kind != kind || strcmp(N->url, url) != 0) {
        if (N->kind == K_STAT || N->kind == K_GET || N->kind == K_INFO || N->dir == D_OPENING || N->dir == D_READING)
            cvnet_cancel();
        N->kind = K_NONE;
        N->dir = D_NONE;
        if (cvnet_job(NULL) == CVNET_BUSY) return FNIO_BUSY;       // (another's request: wait for it)
        snprintf(N->url, sizeof N->url, "%s", url);
        const int r = start();
        if (r == CVNET_E_BUSY) return FNIO_BUSY;
        if (r != CVNET_BUSY) return failed(r, &(cvnet_job_t){0});
        N->kind = kind;
        return FNIO_BUSY;
    }
    cvnet_job_t j;
    const int r = cvnet_job(&j);
    if (r == CVNET_BUSY) return FNIO_BUSY;
    N->kind = K_NONE;
    N->url[0] = 0;
    return r == CVNET_OK ? FNIO_OK : failed(r, &j);
}

int fnio_host(const char *host) {
    (void)host;                     // (TNFS has no call to see a server: a stat of its "/" would wait for it)
    return can(CVNET_FEAT_TNFS);
}

static int start_stat(void) { return cvnet_stat(N->url); }

int fnio_stat(const char *host, const char *path, fnio_stat_t *st) {
    char url[300];
    if (!url_of(host, path, url, sizeof url)) return FNIO_ERR;
    if (N->kind != K_STAT || strcmp(N->url, url) != 0) {
        const int c = can(CVNET_FEAT_TNFS);
        if (c != FNIO_OK) return c;
    }
    const int r = request(K_STAT, url, start_stat);
    if (r != FNIO_OK) return r;
    cvnet_stat_t s;
    if (!cvnet_stat_result(&s)) return FNIO_ERR;
    st->size = s.size;
    st->mtime = s.modified;
    st->dir = (s.mode & 0xF000u) == 0x4000u;
    return FNIO_OK;
}

static bool sink(void *ctx, const uint8_t *data, uint32_t n) {
    (void)ctx;
    if (N->got + n > N->max) {
        N->too_big = true;
        return false;
    }
    memcpy(N->to + N->got, data, n);
    N->got += n;
    return true;
}
static int start_get(void) {
    N->got = 0;
    N->too_big = false;
    return cvnet_get(N->url, sink, NULL, N->max);
}

int fnio_get(const char *host, const char *path, uint8_t *to, uint32_t max, uint32_t *got) {
    char url[300];
    if (!url_of(host, path, url, sizeof url)) return FNIO_ERR;
    if (N->kind != K_GET || strcmp(N->url, url) != 0) {
        const int c = can(CVNET_FEAT_TNFS);
        if (c != FNIO_OK) return c;
        N->to = to;
        N->max = max;
    }
    const int r = request(K_GET, url, start_get);
    if (r != FNIO_OK) return r;
    if (N->too_big) return FNIO_ERR;
    *got = N->got;
    return FNIO_OK;
}

// A folder through the adapter's listing (cvnet_dir_open), a batch of
// entries at a time into dir_buf. Entry k after entry k - 1 takes the next
// from the batch; an entry before the last one given starts again.
static int dir_failed(int r, const cvnet_job_t *j) {
    N->dir = D_NONE;
    if (r == CVNET_E_OLD) return FNIO_NOLIST;
    r = failed(r, j);
    return r == FNIO_NONE ? FNIO_ERR : r;       // (the folder went away since its STAT)
}

int fnio_dir(const char *host, const char *path, uint32_t k, fnio_ent_t *e) {
    char url[300];
    if (!url_of(host, path, url, sizeof url)) return FNIO_ERR;
    if (N->dir == D_NONE || k < N->dir_k || strcmp(N->dir_url, url) != 0) {
        const int c = can(CVNET_FEAT_TNFS);
        if (c != FNIO_OK) return c;
        if (!(cvnet_adapter_features() & CVNET_FEAT_TNFS_DIR)) return FNIO_NOLIST;     // (Parrot Wi-Fi 0.2.1)
        if (N->kind == K_STAT || N->kind == K_GET || N->kind == K_INFO || N->dir == D_OPENING || N->dir == D_READING)
            cvnet_cancel();
        N->kind = K_NONE;
        N->url[0] = 0;
        N->dir = D_NONE;
        if (cvnet_job(NULL) == CVNET_BUSY) return FNIO_BUSY;
        const int r = cvnet_dir_open(url);      // (it closes the folder listed before)
        if (r == CVNET_E_BUSY) return FNIO_BUSY;
        if (r != CVNET_BUSY) return dir_failed(r, &(cvnet_job_t){0});
        snprintf(N->dir_url, sizeof N->dir_url, "%s", url);
        N->dir = D_OPENING;
        N->dir_k = 0;
        N->dir_have = N->dir_end = false;
    }
    for (;;) {
        if (N->dir == D_OPENING || N->dir == D_READING) {
            cvnet_job_t j;
            const int r = cvnet_job(&j);
            if (r == CVNET_BUSY) return FNIO_BUSY;
            if (r != CVNET_OK) return dir_failed(r, &j);
            if (N->dir == D_READING) {
                N->dir_have = true;
                N->dir_end = cvnet_dir_end();
            }
            N->dir = D_OPEN;
        }
        cvnet_dirent_t d;
        while (N->dir_have && cvnet_dir_next(&d)) {
            const size_t n = strlen(d.name);
            if (n >= FNIO_NAME) continue;       // too long to open by: left out, and not counted
            if (N->dir_k++ < k) continue;
            memcpy(e->name, d.name, n + 1);
            e->size = d.size;
            e->mtime = d.modified;
            e->dir = (d.flags & CVNET_DIR_FOLDER) != 0;
            return FNIO_OK;
        }
        N->dir_have = false;
        if (N->dir_end) {                       // past the last: the listing closed
            if (cvnet_dir_close() != CVNET_E_BUSY) N->dir = D_NONE;
            return FNIO_NONE;
        }
        const int r = cvnet_dir_read(N->dir_buf, sizeof N->dir_buf, 0);
        if (r == CVNET_E_BUSY) return FNIO_BUSY;
        if (r != CVNET_BUSY) return dir_failed(r, &(cvnet_job_t){0});
        N->dir = D_READING;
    }
}

// ---- the Wi-Fi ----------------------------------------------------------------------
static int start_info(void) { return cvnet_wifi_info(&N->info); }

int fnio_wifi(fnio_wifi_t *w) {
    memset(w, 0, sizeof *w);
    if (!cvnet_adapter() || !(cvnet_adapter_features() & CVNET_FEAT_WIFI_INFO)) return FNIO_OK;
    const int r = request(K_INFO, "", start_info);
    if (r == FNIO_BUSY) return FNIO_BUSY;
    if (r != FNIO_OK) return FNIO_OK;           // (not known)
    const cvnet_wifi_info_t *i = &N->info;
    memcpy(w->mac, i->mac, 6);
    if (!i->known) return FNIO_OK;
    w->known = true;
    memcpy(w->ip, i->ip, 4);
    memcpy(w->netmask, i->netmask, 4);
    memcpy(w->gateway, i->gateway, 4);
    memcpy(w->dns, i->dns, 4);
    memcpy(w->bssid, i->bssid, 6);
    return FNIO_OK;
}

// ---- N1: to N8: -------------------------------------------------------------------
// The units closed, as a FujiNet's are when it starts, once since the
// adapter came or the Atari restarted. With events: the adapter says when
// data comes to a unit (the netstream's).
static int fuji_ready(void) {
    if (N->reset_done) return FNIO_OK;
    const int r = cvnet_fuji_reset(true);
    if (r == CVNET_E_BUSY) return FNIO_BUSY;
    if (r != CVNET_OK) return failed(r, &(cvnet_job_t){0});
    N->reset_done = true;
    return FNIO_OK;
}

static void net_done(void) {
    N->net_out = false;
    if (N->kind == K_NET) N->kind = K_NONE;
}

// The next transaction of the command: a READ or WRITE in pieces the adapter
// takes, any other command as it is (aux1 and aux2 its two parameters)
static int net_send(void) {
    cvnet_fuji_t t = {.unit = N->unit, .cmd = N->cmd};
    uint8_t *to = N->reply;
    uint16_t max = N->want;
    if (N->cmd == 'R') {
        const uint16_t left = (uint16_t)(N->want - N->rgot);
        N->chunk = left < CVNET_FUJI_DATA ? left : CVNET_FUJI_DATA;
        t.nparam = 1, t.psize[0] = 2, t.pval[0] = N->chunk;
        to = N->reply + N->rgot;
        max = N->chunk;
    } else if (N->cmd == 'W') {
        const uint16_t left = (uint16_t)(N->len - N->sent);
        N->chunk = left < CVNET_FUJI_PAYLOAD ? left : CVNET_FUJI_PAYLOAD;
        t.nparam = 1, t.psize[0] = 2, t.pval[0] = N->chunk;
        t.payload = N->data + N->sent;
        t.plen = N->chunk;
    } else {
        t.nparam = 2, t.psize[0] = t.psize[1] = 1, t.pval[0] = N->aux1, t.pval[1] = N->aux2;
        if (N->len > CVNET_FUJI_PAYLOAD) return CVNET_E_ARG;
        t.payload = N->len ? N->data : NULL;
        t.plen = N->len;
    }
    return cvnet_fuji(&t, max ? to : NULL, max);
}

int fnio_net(uint8_t unit, uint8_t cmd, uint8_t aux1, uint8_t aux2, const uint8_t *data, uint16_t len,
             uint8_t *reply, uint16_t want, uint16_t *got, bool *ack, uint8_t *status) {
    *got = 0;
    *ack = true;
    *status = 1;
    if (!stream_idle()) return FNIO_BUSY;     // (the stream's transaction first: its answer is coming)
    const bool same = N->kind == K_NET && N->unit == unit && N->cmd == cmd && N->aux1 == aux1 && N->aux2 == aux2;
    if (!same) {
        if (N->net_out) cvnet_fuji_cancel();
        net_done();
        const int c = can(CVNET_FEAT_FUJI);
        if (c == FNIO_BUSY) return FNIO_BUSY;
        if (c != FNIO_OK && !(cvnet_adapter() && (cvnet_adapter_features() & CVNET_FEAT_FUJI))) {
            *ack = false;           // (no adapter for it: an adapter with no Wi-Fi says so itself)
            *status = 203;          // FujiNet's "network down"
            return FNIO_OK;
        }
        const int r = fuji_ready();
        if (r != FNIO_OK) return r;
        N->kind = K_NET;
        N->unit = unit, N->cmd = cmd, N->aux1 = aux1, N->aux2 = aux2;
        N->data = data, N->len = len, N->sent = 0;
        N->reply = reply, N->want = want, N->rgot = 0;
    }
    for (;;) {
        if (!N->net_out) {
            const int r = net_send();
            if (r == CVNET_E_BUSY) return FNIO_BUSY;        // (no room in the port this moment)
            if (r != CVNET_BUSY) {
                net_done();
                if (r == CVNET_E_ARG) {
                    *ack = false;
                    *status = 146;
                    return FNIO_OK;
                }
                return failed(r, &(cvnet_job_t){0});
            }
            N->net_out = true;
        }
        cvnet_fuji_answer_t a;
        const int r = cvnet_fuji_answer(&a);
        if (r == CVNET_BUSY) return FNIO_BUSY;
        N->net_out = false;
        if (r != CVNET_OK) {
            net_done();
            return failed(r, &(cvnet_job_t){0});
        }
        *status = a.status;
        if (a.answer != 0x06) {     // NAK
            net_done();
            *ack = false;
            *got = N->cmd == 'R' ? N->rgot : 0;
            return FNIO_OK;
        }
        if (N->cmd == 'R') {
            N->rgot = (uint16_t)(N->rgot + (a.len < N->chunk ? a.len : N->chunk));
            if (a.len >= N->chunk && N->rgot < N->want && a.status == 1) continue;
            *got = N->rgot;
        } else if (N->cmd == 'W') {
            N->sent = (uint16_t)(N->sent + N->chunk);
            if (N->sent < N->len && a.status == 1) continue;
        } else {
            *got = a.len < want ? a.len : want;
        }
        net_done();
        return FNIO_OK;
    }
}

void fnio_cancel(void) {
    if (N->kind == K_STAT || N->kind == K_GET || N->kind == K_INFO || N->dir == D_OPENING || N->dir == D_READING)
        cvnet_cancel();
    N->dir = D_NONE;
    if (N->net_out) cvnet_fuji_cancel();
    N->net_out = false;
    N->kind = K_NONE;
    N->url[0] = 0;
}

void fnio_reset(void) {
    fnio_cancel();
    if (N->s_cmd) cvnet_fuji_cancel();
    N->s_cmd = 0;
    N->s_state = S_OFF;             // (the reset closes its unit)
    N->reset_done = false;
}

// ---- the netstream ----------------------------------------------------------------
#define S_POLL_US  20000u           // a STATUS this often, besides the adapter's events
#define S_RETRY_US 2000000u         // a dropped connection, connected again no sooner

// A transaction of the stream's: CVNET_BUSY when it went
static int s_send(uint8_t cmd, const uint8_t *payload, uint16_t len, uint16_t want) {
    cvnet_fuji_t t = {.unit = N->s_unit, .cmd = cmd};
    if (cmd == 'O') {
        t.nparam = 2, t.psize[0] = t.psize[1] = 1, t.pval[0] = 12, t.pval[1] = 0;     // read and write, no translation
    } else if (cmd == 'W' || cmd == 'R') {
        t.nparam = 1, t.psize[0] = 2, t.pval[0] = cmd == 'W' ? len : want;
    } else {
        t.nparam = 2, t.psize[0] = t.psize[1] = 1;
    }
    t.payload = len ? payload : NULL;
    t.plen = len;
    const int r = cvnet_fuji(&t, want ? N->s_buf : NULL, want);
    if (r == CVNET_BUSY) N->s_cmd = cmd;
    return r;
}

// The connection is down (or, while it connects the first time, failed: why)
static void s_down(int why) {
    N->s_state = S_DOWN;
    N->s_waiting = 0;
    if (N->s_first && !N->s_why) N->s_why = (int8_t)why;
}

// The answer to the stream's transaction, if it's in. True: none is out now.
static bool stream_idle(void) {
    if (!N->s_cmd) return true;
    cvnet_fuji_answer_t a;
    const int r = cvnet_fuji_answer(&a);
    if (r == CVNET_BUSY) return false;
    const uint8_t cmd = N->s_cmd;
    N->s_cmd = 0;
    const bool ok = r == CVNET_OK && a.answer == 0x06;
    if (N->s_state == S_CLOSE) {    // (what it was for is over)
        if (cmd == 'C' || r != CVNET_OK) N->s_state = S_OFF;
        return true;
    }
    if (N->s_state == S_OFF || N->s_state == S_OPEN) return true;
    switch (cmd) {
    case 'O':
        if (!ok) {
            s_down(r == CVNET_OK ? (a.status == 203 ? FNIO_OFFLINE : FNIO_ERR) : failed(r, &(cvnet_job_t){0}));
            break;
        }
        N->s_state = N->s_reg ? S_REG : S_ON;
        if (!N->s_reg) N->s_first = false;
        N->s_polled = time_us_32() - S_POLL_US;
        break;
    case 'W':
        if (!ok) s_down(FNIO_ERR);
        else if (N->s_state == S_REG) N->s_state = S_ON, N->s_first = false;
        break;
    case 'S':
        if (!ok || a.len < 4) {
            s_down(FNIO_ERR);
            break;
        }
        N->s_waiting = (uint16_t)(N->s_buf[0] | N->s_buf[1] << 8);
        if (!N->s_buf[2] && !N->s_waiting) s_down(FNIO_ERR);       // closed, and all of it read
        break;
    case 'R':
        N->s_have = ok ? (a.len < sizeof N->s_buf ? a.len : (uint16_t)sizeof N->s_buf) : 0;
        N->s_at = 0;
        N->s_waiting = 0;           // (the next STATUS says what's left)
        N->s_polled = time_us_32() - S_POLL_US;
        break;
    }
    return true;
}

static int s_result(void) {
    return N->s_state == S_ON ? FNIO_OK : N->s_state == S_DOWN ? FNIO_ERR : FNIO_BUSY;
}

int fnio_stream_open(uint8_t unit, const char *spec, bool reg) {
    uint16_t took, gave;
    if (N->s_state != S_OFF && N->s_unit != unit) {     // another unit's stream: closed first
        fnio_stream_close();
        fnio_stream_pump(NULL, 0, &took, NULL, 0, &gave);
        if (N->s_state != S_OFF) return FNIO_BUSY;
    }
    if (N->s_state == S_OFF || N->s_state == S_CLOSE || (N->s_state == S_DOWN && !N->s_why) ||
        strcmp(N->s_spec, spec) != 0) {
        const int c = can(CVNET_FEAT_FUJI);
        if (c != FNIO_OK) return c;
        snprintf(N->s_spec, sizeof N->s_spec, "%s", spec);
        N->s_unit = unit;
        N->s_reg = reg;
        N->s_first = true;
        N->s_why = 0;
        N->s_have = N->s_waiting = 0;
        N->s_tried = time_us_32();
        N->s_state = S_OPEN;        // (an OPEN closes the unit first; a CLOSE out ends first)
    }
    fnio_stream_pump(NULL, 0, &took, NULL, 0, &gave);
    if (N->s_state == S_ON) return FNIO_OK;
    if (N->s_why) {
        const int w = N->s_why;
        N->s_state = S_OFF;
        N->s_why = 0;
        return w;
    }
    return FNIO_BUSY;
}

int fnio_stream_pump(const uint8_t *out, uint16_t n, uint16_t *took, uint8_t *in, uint16_t room, uint16_t *gave) {
    *took = *gave = 0;
    if (N->s_state == S_OFF) return FNIO_ERR;
    stream_idle();
    if (N->s_have && room) {        // what a READ brought
        const uint16_t k = N->s_have < room ? N->s_have : room;
        memcpy(in, N->s_buf + N->s_at, k);
        N->s_at = (uint16_t)(N->s_at + k);
        N->s_have = (uint16_t)(N->s_have - k);
        *gave = k;
    }
    const uint32_t t = time_us_32();
    if (N->s_state == S_DOWN && n) {
        *took = n;                  // dropped, as a FujiNet drops them; and connected again (not too often)
        if (!N->s_first && t - N->s_tried >= S_RETRY_US) {
            N->s_tried = t;
            N->s_state = S_OPEN;
        }
    }
    if (N->s_cmd || N->kind == K_NET) return s_result();       // (one out, or the Atari's command first)
    if (N->s_state == S_OPEN || N->s_state == S_REG || N->s_state == S_ON || N->s_state == S_CLOSE) {
        const int f = fuji_ready();
        if (f == FNIO_BUSY) return s_result();
        if (f != FNIO_OK) {
            if (N->s_state == S_CLOSE) N->s_state = S_OFF;
            else s_down(f);
            return s_result();
        }
    }
    int r = CVNET_BUSY;
    switch (N->s_state) {
    case S_OPEN:
        r = s_send('O', (const uint8_t *)N->s_spec, (uint16_t)strlen(N->s_spec), 0);
        if (r == CVNET_BUSY) N->s_state = S_OPENING;
        break;
    case S_REG: r = s_send('W', (const uint8_t *)"REGISTER", 8, 0); break;
    case S_CLOSE: r = s_send('C', NULL, 0, 0); break;
    case S_ON:
        if (N->s_waiting && !N->s_have) {
            r = s_send('R', NULL, 0, N->s_waiting < sizeof N->s_buf ? N->s_waiting : (uint16_t)sizeof N->s_buf);
        } else if (n) {
            const uint16_t k = n < CVNET_FUJI_PAYLOAD ? n : CVNET_FUJI_PAYLOAD;
            r = s_send('W', out, k, 0);
            if (r == CVNET_BUSY) *took = k;
        } else if (!N->s_have && ((cvnet_fuji_events() & 1u << (N->s_unit - 0x71)) || t - N->s_polled >= S_POLL_US)) {
            r = s_send('S', NULL, 0, 4);
            if (r == CVNET_BUSY) N->s_polled = t;
        }
        break;
    }
    if (r != CVNET_BUSY && r != CVNET_E_BUSY) {     // (the adapter went)
        if (N->s_state == S_CLOSE) N->s_state = S_OFF;
        else s_down(failed(r, &(cvnet_job_t){0}));
    }
    return s_result();
}

void fnio_stream_close(void) {
    if (N->s_state == S_OFF) return;
    N->s_state = N->s_state == S_DOWN ? S_OFF : S_CLOSE;
    N->s_have = N->s_waiting = 0;
    N->s_why = 0;
}
#endif
