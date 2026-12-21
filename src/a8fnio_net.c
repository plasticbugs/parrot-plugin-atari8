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
// 1,022, so a longer WRITE or READ goes as several transactions; TNFS is
// STAT and GET only, so a server's folder can't be listed (fnio_dir says
// so with FNIO_NOLIST, until the kit has a call for it).
#include "cvusb.h"
#if CVUSB_NET
#include <stdio.h>
#include <string.h>

#include "cvnet.h"
#include "a8fnio.h"

enum { K_NONE, K_STAT, K_GET, K_NET };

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
} net_t;
static net_t *N;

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
        if (N->kind == K_STAT || N->kind == K_GET) cvnet_cancel();
        N->kind = K_NONE;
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

// (When the kit's TNFS lists a folder, entry k comes from it here, and an
// adapter too old for it answers FNIO_NOLIST, as this does now.)
int fnio_dir(const char *host, const char *path, uint32_t k, fnio_ent_t *e) {
    (void)host, (void)path, (void)k, (void)e;
    return FNIO_NOLIST;
}

// ---- N1: to N8: -------------------------------------------------------------------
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
        if (!N->reset_done) {       // the units closed, as a FujiNet's are when it starts
            const int r = cvnet_fuji_reset(false);
            if (r == CVNET_E_BUSY) return FNIO_BUSY;
            if (r != CVNET_OK) return failed(r, &(cvnet_job_t){0});
            N->reset_done = true;
        }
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
    if (N->kind == K_STAT || N->kind == K_GET) cvnet_cancel();
    if (N->net_out) cvnet_fuji_cancel();
    N->net_out = false;
    N->kind = K_NONE;
    N->url[0] = 0;
}

void fnio_reset(void) {
    fnio_cancel();
    N->reset_done = false;
}
#endif
