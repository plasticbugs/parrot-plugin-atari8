// cvnet_test.c -- cvnet.c on the Mac (test/run.sh), against a small fake
// Parrot Wi-Fi adapter here that answers as PROTOCOL.md says: finding the
// adapter (HELLO, and a device that never answers), its status and events,
// a scan, joins that work and don't, a fetch whose body comes in pieces
// with the window and the ACKs kept to, a fetch that is cut, one that is
// too big, one the plugin stops, one with a 404, the adapter pulled out
// mid-fetch and plugged in again, frames with a bad CRC and garbage between
// frames, late replies to an old request, and an adapter that goes silent.
// Protocol 2: HELLO [2] to an old adapter (bad payload, then an empty HELLO)
// and to a new one (its features), setup's start, events and stop, no
// radio, and BOOTSEL with its magic; FujiNet transactions (FUJI) answered,
// cut short by the data buffer, refused, cancelled with a late answer
// dropped, timed out, lost with the adapter and beside a fetch; FUJI RESET
// and its events; TNFS STAT and a TNFS fetch; and an older adapter, which
// has none of them. Built twice by test/run.sh: as plugins have it, and
// with CVNET_EXT_MEM (the buffers in memory given).
// The card's side (cvnet_get_file) is tried in the kit's models, on card
// images, with the adapter's own model.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cvnet.h"
#include "cvnet_pvt.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

// ---- the clock ------------------------------------------------------------------------------
static uint32_t clock_us;
uint32_t time_us_32(void) { return clock_us += 10; }

// ---- the fake adapter -----------------------------------------------------------------------
static uint32_t port = 0;               // cvnet_port_id()
static uint8_t to_cart[1 << 16];
static uint32_t tc_head, tc_tail;
static uint8_t from_cart[4096];
static uint32_t fc_len;
static bool answers = true;             // a device that is an adapter
static bool garbage;                    // bytes between frames, and a frame with a bad CRC, before each reply
static int proto = 1;                   // the fake's protocol: 1 is Parrot Wi-Fi 0.1.0
static uint16_t features = 0x0003;      // protocol 2's HELLO features
static int hellos_with_payload, hellos_empty;
static int setups, setup_stops, bootsels;
static uint8_t bootsel_magic[8];

// what the fake does with a GET
static const uint8_t *body;
static uint32_t body_len, body_sent, credit, cut_at = 0xFFFFFFFF;
static uint16_t http = 200;
static bool getting, give_length = true;
static uint8_t get_tag;
static uint32_t acks;                   // ACKs seen
static int get_count, cancels;

static uint16_t crc16(const uint8_t *p, uint32_t len) {
    uint16_t c = 0xFFFF;
    while (len--) {
        c ^= (uint16_t)(*p++ << 8);
        for (int k = 0; k < 8; k++) c = (uint16_t)(c & 0x8000 ? (c << 1) ^ 0x1021 : c << 1);
    }
    return c;
}

static void put(const uint8_t *p, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) to_cart[tc_head++ % sizeof to_cart] = p[i];
}

static void reply(uint8_t type, uint8_t tag, const uint8_t *p, uint16_t len) {
    if (garbage) {
        static const uint8_t junk[] = {'h', 'i', '\r', '\n', 0xA5, 0x82, 1, 0x05, 0x00, 1, 2, 3, 4, 5, 0x00, 0x00, 0xA5, 0x99, 0x99};
        put(junk, sizeof junk);
    }
    uint8_t h[5] = {0xA5, type, tag, (uint8_t)len, (uint8_t)(len >> 8)};
    uint8_t f[1100];
    memcpy(f, h, 5);
    memcpy(f + 5, p, len);
    const uint16_t c = crc16(f + 1, 4u + len);
    f[5 + len] = (uint8_t)c;
    f[6 + len] = (uint8_t)(c >> 8);
    put(f, 7u + len);
}

static uint8_t st_state = 2, st_why = 0, st_saved = 1;
static const char *st_ssid = "ParrotNet";

static uint16_t status_block(uint8_t *p) {
    p[0] = st_state, p[1] = st_why, p[2] = (uint8_t)(st_state == 2 ? -45 : 0), p[3] = st_saved;
    p[4] = 192, p[5] = 168, p[6] = 1, p[7] = 20;
    p[8] = (uint8_t)strlen(st_ssid);
    memcpy(p + 9, st_ssid, p[8]);
    return (uint16_t)(9 + p[8]);
}

static void end(uint8_t tag, uint8_t result) {
    uint8_t p[11] = {result, (uint8_t)http, (uint8_t)(http >> 8)};
    p[3] = (uint8_t)body_sent, p[4] = (uint8_t)(body_sent >> 8), p[5] = (uint8_t)(body_sent >> 16), p[6] = (uint8_t)(body_sent >> 24);
    reply(0x88, tag, p, 11);
    getting = false;
}

// FujiNet transactions: unit, command, parameter count, (size, value) each, payload.
//   'E'  ACK, status 1, the request's payload as it came (unit, command, count, parameters, payload)
//   'R'  READ: ACK and the length asked for (1022 at most) of bytes i * 3
//   'S'  STATUS: ACK, status 1, 4 bytes
//   'D'  answered only after fuji_delay passes of the fake (or never: 'X')
//   'Q'  ERROR bad payload
//   unit outside $71-$78: NAK 146; parameters that don't add up: ERROR bad payload
static int fuji_resets, fuji_reset_flags, fuji_seen, stats, tnfs_gets;
static int fuji_delay, fuji_held_tag = -1;
static uint8_t fuji_last[400];
static uint16_t fuji_last_len;

static void fake_request(uint8_t type, uint8_t tag, const uint8_t *p, uint16_t len);
static void fake_fuji(uint8_t tag, const uint8_t *p, uint16_t len) {
    uint8_t r[1100];
    fuji_seen++;
    memcpy(fuji_last, p, len < sizeof fuji_last ? len : sizeof fuji_last);
    fuji_last_len = len;
    if (len < 3) { r[0] = 2, r[1] = 0x10; reply(0xFF, tag, r, 2); return; }
    uint16_t at = 3;
    uint32_t v0 = 0;
    for (int i = 0; i < p[2]; i++) {
        if (at >= len || (p[at] != 1 && p[at] != 2 && p[at] != 4) || at + 1 + p[at] > len) {
            r[0] = 2, r[1] = 0x10;
            reply(0xFF, tag, r, 2);
            return;
        }
        if (i == 0) for (int k = 0; k < p[at]; k++) v0 |= (uint32_t)p[at + 1 + k] << (8 * k);
        at = (uint16_t)(at + 1 + p[at]);
    }
    if (p[0] < 0x71 || p[0] > 0x78) { r[0] = 0x15, r[1] = 146; reply(0x90, tag, r, 2); return; }
    switch (p[1]) {
    case 'E':
        r[0] = 0x06, r[1] = 1;
        memcpy(r + 2, p, len);
        reply(0x90, tag, r, (uint16_t)(2 + len));
        return;
    case 'R': {
        uint32_t k = v0 > 1022 ? 1022 : v0;
        r[0] = 0x06, r[1] = 1;
        for (uint32_t i = 0; i < k; i++) r[2 + i] = (uint8_t)(i * 3);
        reply(0x90, tag, r, (uint16_t)(2 + k));
        return;
    }
    case 'S':
        r[0] = 0x06, r[1] = 1, r[2] = 5, r[3] = 0, r[4] = 1, r[5] = 1;
        reply(0x90, tag, r, 6);
        return;
    case 'D': case 'X':
        fuji_held_tag = p[1] == 'D' ? tag : -2;
        return;
    case 'Q':
        r[0] = 2, r[1] = 0x10;
        reply(0xFF, tag, r, 2);
        return;
    default:
        r[0] = 0x15, r[1] = 146;
        reply(0x90, tag, r, 2);
        return;
    }
}

// the fake's TNFS folder (0.2.2): a folder, a file, a file with the longest name
static char long_name[256];
static int dir_pos = -1, dir_closes, dir_bad_reply, power_calls, power_result;
static uint8_t power_now = 1;
static void fake_dir(uint8_t type, uint8_t tag, const uint8_t *p, uint16_t len) {
    uint8_t r[1024];
    memset(long_name, 'n', 255);
    const struct { const char *name; uint8_t flags; uint32_t size, mtime; } e[3] = {
        {"arcade", 1, 0, 0}, {"a.col", 0, 100, 1734000100}, {long_name, 0, 7, 9}};
    if (type == 0x14) {                                 // OPENDIR: url
        const bool there = len > 2 && memchr(p + 2, 'X', len - 2) == NULL;
        dir_pos = there ? 0 : -1;
        r[0] = there ? 0 : 14, r[1] = there ? 0 : 2, r[2] = there ? 1 : 0;
        r[3] = there ? 3 : 0xFF, r[4] = there ? 0 : 0xFF;
        return reply(0x94, tag, r, 5);
    }
    if (type == 0x16) {                                 // CLOSEDIR
        dir_closes++;
        dir_pos = -1;
        r[0] = 0;
        return reply(0x96, tag, r, 1);
    }
    // READDIR: want, room
    const uint8_t want = p[0];
    const uint16_t room = (uint16_t)(p[1] | p[2] << 8);
    if (dir_pos < 0) {
        r[0] = 14, r[1] = 6, r[2] = 0, r[3] = 1;
        return reply(0x95, tag, r, 4);
    }
    uint16_t at = 4;
    int c = 0;
    while (dir_pos < 3 && (!want || c < want)) {
        const uint8_t nl = (uint8_t)strlen(e[dir_pos].name);
        if (at + 10u + nl > room) break;
        r[at] = e[dir_pos].flags;
        for (int k = 0; k < 4; k++) r[at + 1 + k] = (uint8_t)(e[dir_pos].size >> (8 * k));
        for (int k = 0; k < 4; k++) r[at + 5 + k] = (uint8_t)(e[dir_pos].mtime >> (8 * k));
        r[at + 9] = nl;
        memcpy(r + at + 10, e[dir_pos].name, nl);
        at = (uint16_t)(at + 10u + nl);
        c++;
        dir_pos++;
    }
    r[0] = 0, r[1] = 0, r[2] = (uint8_t)(c + dir_bad_reply), r[3] = dir_pos >= 3;
    return reply(0x95, tag, r, at);
}

static void fake_request(uint8_t type, uint8_t tag, const uint8_t *p, uint16_t len) {
    uint8_t r[1024];
    switch (type) {
    case 0x0C: {                                    // WIFI_INFO (0.2.2)
        static const uint8_t info[35] = {2, 1, 0x02, 0x50, 0x57, 0, 0, 1, 10, 0, 0, 7, 255, 255, 255, 0,
                                         10, 0, 0, 1, 10, 0, 0, 1, 8, 8, 4, 4, 0x02, 0, 0, 0, 0, 0xAA, 1};
        memcpy(r, info, 35);
        r[34] = power_now;
        return reply(0x8C, tag, r, 35);
    }
    case 0x0D:                                      // POWER_SAVE (0.2.2)
        power_calls++;
        if (!power_result) power_now = p[0];
        r[0] = (uint8_t)power_result, r[1] = power_now;
        return reply(0x8D, tag, r, 2);
    case 0x14: case 0x15: case 0x16:
        return fake_dir(type, tag, p, len);
    case 1: {                                       // HELLO
        if (!answers) return;
        if (len) hellos_with_payload++;
        else hellos_empty++;
        if (proto == 1) {
            if (len) {                              // 0.1.0: bad payload
                r[0] = 2, r[1] = 1;
                return reply(0xFF, tag, r, 2);
            }
            const uint8_t h[] = {'P', 'W', 1, 0x00, 0x04, 5, '0', '.', '1', '.', '0', 4, 't', 'e', 's', 't'};
            return reply(0x81, tag, h, sizeof h);
        }
        const uint8_t pr = len ? (p[0] < 2 ? p[0] : 2) : 1;
        const uint8_t h[] = {'P', 'W', pr, 0x00, 0x04, 5, '0', '.', '2', '.', '0', 4, 't', 'e', 's', 't',
                             (uint8_t)features, (uint8_t)(features >> 8)};
        return reply(0x81, tag, h, sizeof h);
    }
    case 0x10: case 0x11: case 0x12: case 0x13:     // protocol 2's
        if (proto < 2) {
            r[0] = 1, r[1] = type;
            return reply(0xFF, tag, r, 2);
        }
        if (type == 0x10) return fake_fuji(tag, p, len);
        if (type == 0x11) {
            fuji_resets++;
            fuji_reset_flags = len ? p[0] : 0;
            r[0] = 0;
            return reply(0x91, tag, r, 1);
        }
        if (type == 0x13) {                         // TNFS STAT: url
            stats++;
            const bool there = len > 2 && memchr(p + 2, 'X', len - 2) == NULL;
            memset(r, 0, 16);
            r[0] = there ? 0 : 14, r[1] = there ? 0 : 2;
            r[2] = 0xA4, r[3] = 0x81;               // mode 0x81A4
            r[4] = 0x00, r[5] = 0xE0, r[6] = 0x00;  // 57,344 bytes
            r[8] = 0x10, r[9] = 0x20, r[10] = 0x30, r[11] = 0x40;
            r[12] = 1;
            return reply(0x93, tag, r, 16);
        }
        tnfs_gets++;
        return fake_request(6, tag, p, len);        // TNFS GET: as GET
    case 9: {                                       // SETUP
        if (proto == 1) { r[0] = 1, r[1] = type; return reply(0xFF, tag, r, 2); }
        setups++;
        if (features & 4) {
            r[0] = 1, r[1] = 0, r[2] = 0, r[3] = 0;
            return reply(0x89, tag, r, 4);
        }
        static const uint8_t ok[] = {0, 15, 'P', 'a', 'r', 'r', 'o', 't', 'C', 'a', 'r', 't', '-', 'A', 'B', '1', '2',
                                     8, 'k', 'q', '7', 'm', 'x', '2', 'p', 'a', 11, '1', '9', '2', '.', '1', '6', '8',
                                     '.', '4', '.', '1'};
        reply(0x89, tag, ok, sizeof ok);
        static const uint8_t ev[] = {1, 0, 0, 0};
        return reply(0xC3, 0, ev, sizeof ev);
    }
    case 10:                                        // SETUP_STOP
        setup_stops++;
        r[0] = 0;
        reply(0x8A, tag, r, 1);
        r[0] = 0, r[1] = 0, r[2] = 0, r[3] = 0;
        return reply(0xC3, 0, r, 4);
    case 11:                                        // BOOTSEL
        if (len != 8 || memcmp(p, "BOOTSEL!", 8)) { r[0] = 2, r[1] = type; return reply(0xFF, tag, r, 2); }
        bootsels++;
        memcpy(bootsel_magic, p, 8);
        r[0] = 0;
        return reply(0x8B, tag, r, 1);
    case 2:                                         // STATUS
        return reply(0x82, tag, r, status_block(r));
    case 3: {                                       // SCAN
        static const struct { int8_t rssi; uint8_t sec; const char *ssid; } nets[] = {
            {-40, 1, "ParrotNet"}, {-70, 0, "Cafe Free"}, {-82, 1, "Neighbour"}};
        uint16_t at = 1;
        r[0] = 3;
        for (int i = 0; i < 3; i++) {
            r[at++] = (uint8_t)nets[i].rssi, r[at++] = nets[i].sec, r[at++] = 6;
            r[at++] = (uint8_t)strlen(nets[i].ssid);
            memcpy(r + at, nets[i].ssid, strlen(nets[i].ssid));
            at += (uint16_t)strlen(nets[i].ssid);
        }
        return reply(0x83, tag, r, at);
    }
    case 4: {                                       // JOIN flags, ssid, password
        const char *ssid = (const char *)p + 2;
        const uint8_t ls = p[1], lp = p[2 + ls];
        const bool ok = ls == 9 && !memcmp(ssid, "ParrotNet", 9) && lp == 9 && !memcmp(p + 3 + ls, "parrot123", 9);
        st_state = ok ? 2 : 3;
        st_why = ok ? 0 : (ls == 9 && !memcmp(ssid, "ParrotNet", 9) ? 2 : 1);
        r[0] = st_why;
        return reply(0x84, tag, r, (uint16_t)(1 + status_block(r + 1)));
    }
    case 5:                                         // FORGET
        st_state = 0, st_saved = 0;
        r[0] = 0;
        return reply(0x85, tag, r, 1);
    case 6: {                                       // GET window, url
        get_count++;
        if (getting) {
            r[0] = 3, r[1] = 6;
            return reply(0xFF, tag, r, 2);
        }
        credit = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
        getting = true;
        get_tag = tag;
        body_sent = 0;
        const uint32_t l = give_length ? body_len : 0xFFFFFFFF;
        uint8_t h[7] = {(uint8_t)http, (uint8_t)(http >> 8), (uint8_t)l, (uint8_t)(l >> 8), (uint8_t)(l >> 16), (uint8_t)(l >> 24), 0};
        reply(0x86, tag, h, 7);
        if (http != 200) end(tag, 7);
        return;
    }
    case 7: {                                       // ACK
        const uint32_t a = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
        credit += a;
        acks++;
        return;
    }
    case 8:                                         // CANCEL
        cancels++;
        if (getting) end(get_tag, 12);
        return;
    }
    (void)len;
}

// the fake's turn: frames the cart sent, then the body as the credit allows
static void fake_task(void) {
    uint32_t at = 0;
    while (fc_len - at >= 7) {
        if (from_cart[at] != 0xA5) { at++; continue; }
        const uint16_t len = (uint16_t)(from_cart[at + 3] | from_cart[at + 4] << 8);
        if (fc_len - at < 7u + len) break;
        const uint16_t c = (uint16_t)(from_cart[at + 5 + len] | from_cart[at + 6 + len] << 8);
        if (c == crc16(from_cart + at + 1, 4u + len)) fake_request(from_cart[at + 1], from_cart[at + 2], from_cart + at + 5, len);
        at += 7u + len;
    }
    memmove(from_cart, from_cart + at, fc_len - at);
    fc_len -= at;
    if (fuji_held_tag >= 0 && fuji_delay && !--fuji_delay) {      // the delayed answer, late
        const uint8_t r[3] = {0x06, 1, 0xEE};
        reply(0x90, (uint8_t)fuji_held_tag, r, 3);
        fuji_held_tag = -1;
    }
    while (getting && credit && body_sent < body_len) {
        if (body_sent >= cut_at) { end(get_tag, 10); return; }
        uint32_t m = body_len - body_sent;
        if (m > 1024) m = 1024;
        if (m > credit) m = credit;
        if (body_sent + m > cut_at) m = cut_at - body_sent;
        reply(0x87, get_tag, body + body_sent, (uint16_t)m);
        body_sent += m;
        credit -= m;                            // (credit: the window less what's out unacknowledged)
    }
    if (getting && body_sent == body_len) end(get_tag, 0);
}

// cvnet_pvt.h, as the cart's cvusb_net.c gives it
uint32_t cvnet_port_id(void) { return port; }
int cvnet_port_read(uint8_t *buf, int max, bool waiting) {
    (void)waiting;
    int n = 0;
    while (n < max && tc_tail != tc_head) buf[n++] = to_cart[tc_tail++ % sizeof to_cart];
    return n;
}
uint32_t cvnet_port_room(void) { return port ? (uint32_t)(sizeof from_cart - fc_len) : 0; }
#if CVNET_EXT_MEM
static void *port_mem;
void cvnet_port_memory(void *mem) { port_mem = mem; }
#endif
bool cvnet_port_write(const uint8_t *buf, uint32_t n) {
    if (!port || fc_len + n > sizeof from_cart) return false;
    memcpy(from_cart + fc_len, buf, n);
    fc_len += n;
    return true;
}

// ---- driving it -----------------------------------------------------------------------------
static void plug(bool in) {
    static uint32_t id;
    port = in ? ++id : 0;
    tc_head = tc_tail = 0;
    fc_len = 0;
    getting = false;
}

static void run(int passes) {
    for (int i = 0; i < passes; i++) {
        cvnet_poll();
        fake_task();
        clock_us += 1000;
    }
}

// until the request ends (or passes run out): its result
static int wait_job(int passes, cvnet_job_t *j) {
    for (int i = 0; i < passes; i++) {
        const int r = cvnet_job(j);
        if (r != CVNET_BUSY) return r;
        run(1);
    }
    return cvnet_job(j);
}

// a body: the plugin's sink
static uint8_t got[200000];
static uint32_t got_n, stop_after = 0xFFFFFFFF;
static bool sink(void *ctx, const uint8_t *d, uint32_t n) {
    (void)ctx;
    if (got_n + n > sizeof got) return false;
    memcpy(got + got_n, d, n);
    got_n += n;
    return got_n < stop_after;
}

static uint8_t big[150000];

static void test_find(void) {
    cvnet_wifi_t w;
    CHECK(!cvnet_adapter() && !cvnet_wifi(&w));
    CHECK(cvnet_scan() == CVNET_E_NO_ADAPTER);
    answers = false;                        // a serial device that isn't one
    plug(true);
    run(200);
    CHECK(!cvnet_adapter());
    run(20000);                             // it stops asking
    CHECK(!cvnet_adapter());
    answers = true;
    plug(false);
    run(5);
    plug(true);                             // a real one
    run(50);
    CHECK(cvnet_adapter());
    CHECK(!strcmp(cvnet_adapter_version(), "0.1.0"));
    run(4000);                              // its status, asked for
    CHECK(cvnet_wifi(&w) && w.state == CVNET_WIFI_ONLINE && !strcmp(w.ssid, "ParrotNet") && w.rssi == -45 && w.saved);
    CHECK(w.ip[0] == 192 && w.ip[3] == 20);
}

static void test_events(void) {
    uint8_t r[64];
    st_state = 3, st_why = 5;               // it lost the network: an event
    reply(0xC2, 0, r, status_block(r));
    run(2);
    cvnet_wifi_t w;
    CHECK(cvnet_wifi(&w) && w.state == CVNET_WIFI_OFFLINE && w.why == CVNET_WHY_LOST);
    st_state = 2, st_why = 0;
    reply(0xC2, 0, r, status_block(r));
    run(2);
    CHECK(cvnet_wifi(&w) && w.state == CVNET_WIFI_ONLINE);
}

static void test_scan_join(void) {
    cvnet_job_t j;
    CHECK(cvnet_scan() == CVNET_BUSY);
    CHECK(cvnet_scan() == CVNET_E_BUSY);    // one at a time
    CHECK(wait_job(100, &j) == CVNET_OK);
    cvnet_net_t nets[8];
    const int k = cvnet_scan_list(nets, 8);
    CHECK(k == 3 && !strcmp(nets[0].ssid, "ParrotNet") && nets[0].rssi == -40 && nets[0].secure);
    CHECK(!strcmp(nets[1].ssid, "Cafe Free") && !nets[1].secure);
    CHECK(cvnet_scan_list(nets, 1) == 1);

    CHECK(cvnet_join("ParrotNet", "wrong", true) == CVNET_BUSY);
    CHECK(wait_job(100, &j) == CVNET_E_ADAPTER && j.why == CVNET_WHY_PASSWORD);
    CHECK(!strcmp(cvnet_words(CVNET_E_ADAPTER, &j), "The password is wrong."));
    cvnet_wifi_t w;
    CHECK(cvnet_wifi(&w) && w.state == CVNET_WIFI_OFFLINE);
    CHECK(cvnet_join("Nowhere", "x", true) == CVNET_BUSY);
    CHECK(wait_job(100, &j) == CVNET_E_ADAPTER && j.why == CVNET_WHY_NOT_FOUND);
    CHECK(cvnet_join("ParrotNet", "parrot123", true) == CVNET_BUSY);
    CHECK(wait_job(100, &j) == CVNET_OK);
    CHECK(cvnet_wifi(&w) && w.state == CVNET_WIFI_ONLINE);
    CHECK(cvnet_join("", "x", true) == CVNET_E_ARG);
    CHECK(cvnet_join("123456789012345678901234567890123", "x", true) == CVNET_E_ARG);
    CHECK(cvnet_forget() == CVNET_BUSY);
    CHECK(wait_job(100, &j) == CVNET_OK);
    CHECK(cvnet_wifi(&w) && w.state == CVNET_WIFI_NONE && !w.saved);
    st_state = 2, st_saved = 1;
}

static void get_case(uint32_t len, uint32_t max, int want, const char *what) {
    cvnet_job_t j;
    got_n = 0;
    body_len = len;
    const uint32_t a0 = acks;
    const int r = cvnet_get("https://plasticbugs.github.io/parrot-cart-plugins/registry.json", sink, NULL, max);
    CHECK(r == CVNET_BUSY);
    const int e = wait_job(5000, &j);
    if (e != want) printf("  %s: %d, wanted %d\n", what, e, want);
    CHECK(e == want);
    if (want == CVNET_OK) {
        CHECK(got_n == len && !memcmp(got, body, len) && j.got == len);
        CHECK(j.http == 200 && (j.length == len || !give_length));
        CHECK(len <= 4096 || acks > a0);     // past the window: it was opened again as the body went
    }
    run(5);
}

// the last fetch's SHA-256 is hex?
static bool sha_is(const char *hex) {
    cvnet_job_t j;
    cvnet_job(&j);
    char h[65];
    for (int i = 0; i < 32; i++) snprintf(h + 2 * i, 3, "%02x", j.sha256[i]);
    return !strcmp(h, hex);
}

static void test_get(void) {
    static const uint8_t abc[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    body = abc;
    get_case(3, 1000, CVNET_OK, "abc");
    CHECK(sha_is("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    get_case(56, 1000, CVNET_OK, "56 bytes");
    CHECK(sha_is("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    for (uint32_t i = 0; i < sizeof big; i++) big[i] = (uint8_t)(i * 7 + (i >> 9));
    body = big;
    get_case(0, 1000, CVNET_OK, "empty");
    CHECK(sha_is("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    get_case(1, 1000, CVNET_OK, "one byte");
    get_case(1024, 2000, CVNET_OK, "one frame");
    get_case(4096, 5000, CVNET_OK, "the window");
    get_case(150000, 200000, CVNET_OK, "150 KB");
    CHECK(sha_is("a14c1a9b4d1297636498ba2d0091e298a3d7e7890257fe2b1c036541565a7727"));
    give_length = false;
    get_case(9999, 200000, CVNET_OK, "no length");
    CHECK(sha_is("d759c651d743b95ae85d14ada372d4261502b119c2605d44a060e08badf651fd"));
    get_case(9999, 5000, CVNET_E_TOO_BIG, "no length, too big");
    give_length = true;
    get_case(9999, 5000, CVNET_E_TOO_BIG, "too big at HEAD");
    const int c0 = cancels;
    stop_after = 3000;
    get_case(50000, 200000, CVNET_E_STOPPED, "stopped by the plugin");
    stop_after = 0xFFFFFFFF;
    CHECK(cancels == c0 + 1);
    cut_at = 20000;
    get_case(50000, 200000, CVNET_E_ADAPTER, "cut");
    cvnet_job_t j;
    cvnet_job(&j);
    CHECK(j.why == CVNET_GET_CUT && !strcmp(cvnet_words(CVNET_E_ADAPTER, &j), "The download was cut off."));
    cut_at = 0xFFFFFFFF;
    http = 404;
    get_case(100, 1000, CVNET_E_ADAPTER, "404");
    cvnet_job(&j);
    CHECK(j.why == CVNET_GET_HTTP && j.http == 404);
    http = 200;
    garbage = true;                          // junk and a bad frame before each reply
    get_case(9999, 200000, CVNET_OK, "with garbage");
    CHECK(sha_is("d759c651d743b95ae85d14ada372d4261502b119c2605d44a060e08badf651fd"));
    garbage = false;
    CHECK(cvnet_get("", sink, NULL, 10) == CVNET_E_ARG);
}

static void test_unplug(void) {
    cvnet_job_t j;
    body_len = 100000;
    got_n = 0;
    CHECK(cvnet_get("https://x/y", sink, NULL, 200000) == CVNET_BUSY);
    run(10);
    plug(false);                             // pulled out mid-fetch
    CHECK(wait_job(10, &j) == CVNET_E_LOST);
    CHECK(!cvnet_adapter());
    CHECK(cvnet_get("https://x/y", sink, NULL, 200000) == CVNET_E_NO_ADAPTER);
    plug(true);
    run(50);
    CHECK(cvnet_adapter());
    get_case(5000, 200000, CVNET_OK, "after a replug");
}

static void test_cancel_and_late(void) {
    cvnet_job_t j;
    body_len = 100000;
    got_n = 0;
    CHECK(cvnet_get("https://x/y", sink, NULL, 200000) == CVNET_BUSY);
    run(3);
    cvnet_cancel();
    CHECK(cvnet_job(&j) == CVNET_E_CANCELLED);
    run(20);                                  // the old fetch's late frames: ignored
    CHECK(cvnet_job(&j) == CVNET_E_CANCELLED);
    get_case(3000, 200000, CVNET_OK, "after a cancel");
}

static void test_silent(void) {
    // the adapter stops answering (hung): the fetch times out, and it is asked who it is again
    cvnet_job_t j;
    body_len = 100000;
    CHECK(cvnet_get("https://x/y", sink, NULL, 200000) == CVNET_BUSY);
    run(2);
    // nothing more in either direction
    for (int i = 0; i < 60000 && cvnet_job(&j) == CVNET_BUSY; i++) {
        cvnet_poll();
        fc_len = 0;
        tc_tail = tc_head;
        clock_us += 1000;
    }
    CHECK(cvnet_job(&j) == CVNET_E_TIMEOUT);
    answers = true;
}

// ---- protocol 2 -------------------------------------------------------------------------------
static uint8_t fdata[1100];

// a transaction to its end: its result, *a its answer
static int fuji_wait(int passes, cvnet_fuji_answer_t *a) {
    for (int i = 0; i < passes && cvnet_fuji_answer(a) == CVNET_BUSY; i++) run(1);
    return cvnet_fuji_answer(a);
}

static void test_old_adapter(void) {
    // a protocol 1 adapter: no features, so no FujiNet and no TNFS
    cvnet_fuji_t t = {.unit = 0x71, .cmd = 'S'};
    CHECK(cvnet_adapter() && cvnet_adapter_features() == 0);
    CHECK(cvnet_fuji(&t, fdata, sizeof fdata) == CVNET_E_OLD);
    CHECK(cvnet_fuji_reset(false) == CVNET_E_OLD);
    CHECK(cvnet_get("tnfs://apps.irata.online/fujiblast/coleco/fujiblst.col", sink, NULL, 100000) == CVNET_E_OLD);
    CHECK(cvnet_stat("tnfs://apps.irata.online/x") == CVNET_E_OLD);
    CHECK(!strcmp(cvnet_words(CVNET_E_OLD, NULL), "The Wi-Fi adapter needs an update for that."));
}

static void test_protocol2(void) {
    // the old adapter above: HELLO [2] first, then an empty one
    CHECK(hellos_with_payload >= 1 && hellos_empty >= 1);
    CHECK(cvnet_adapter_protocol() == 0 || cvnet_adapter_protocol() == 1);
    plug(false);
    run(5);
    proto = 1;
    plug(true);
    run(50);
    CHECK(cvnet_adapter() && cvnet_adapter_protocol() == 1 && cvnet_adapter_features() == 0);
    cvnet_link_t l;
    cvnet_link(&l);                           // the diagnostic page's view: answered, after the fallback
    CHECK(l.port && l.state == 2 && l.hello_v1 && l.hello_tries >= 2);
    CHECK(cvnet_setup_start() == CVNET_E_OLD && cvnet_bootsel() == CVNET_E_OLD);
    CHECK(setups == 0 && bootsels == 0);

    plug(false);
    run(5);
    cvnet_link(&l);
    CHECK(!l.port && l.state == 0 && l.mounts >= 2 && l.umounts == l.mounts);
    plug(true);
    run(50);

    // a new one
    proto = 2;
    hellos_with_payload = hellos_empty = 0;
    plug(false);
    run(5);
    plug(true);
    run(50);
    CHECK(cvnet_adapter() && cvnet_adapter_protocol() == 2 && cvnet_adapter_features() == 3);
    {                                         // 0.2.0: setup, but no FujiNet and no TNFS
        cvnet_fuji_t t = {.unit = 0x71, .cmd = 'S'};
        CHECK(cvnet_fuji(&t, fdata, sizeof fdata) == CVNET_E_OLD && cvnet_fuji_reset(false) == CVNET_E_OLD);
        CHECK(cvnet_stat("tnfs://apps.irata.online/x") == CVNET_E_OLD);
        CHECK(cvnet_get("tnfs://apps.irata.online/x", sink, NULL, 100) == CVNET_E_OLD);
    }
    CHECK(!strcmp(cvnet_adapter_version(), "0.2.0") && hellos_empty == 0);
    cvnet_setup_t su;
    CHECK(!cvnet_setup(&su) && su.phase == CVNET_SETUP_OFF);
    cvnet_job_t j;
    CHECK(cvnet_setup_start() == CVNET_BUSY);
    CHECK(wait_job(100, &j) == CVNET_OK && j.kind == CVNET_JOB_SETUP);
    run(2);
    CHECK(cvnet_setup(&su) && su.phase == CVNET_SETUP_WAITING && !strcmp(su.network, "ParrotCart-AB12") &&
          !strcmp(su.password, "kq7mx2pa") && !strcmp(su.page, "192.168.4.1"));
    // the phone, the page, the join
    static const uint8_t ev1[] = {3, 0, 1, 0};
    reply(0xC3, 0, ev1, sizeof ev1);
    run(2);
    CHECK(cvnet_setup(&su) && su.phase == CVNET_SETUP_PAGE && su.phones == 1);
    static const uint8_t ev2[] = {6, 2, 1, 9, 'P', 'a', 'r', 'r', 'o', 't', 'N', 'e', 't'};
    reply(0xC3, 0, ev2, sizeof ev2);
    run(2);
    CHECK(cvnet_setup(&su) && su.phase == CVNET_SETUP_FAILED && su.why == CVNET_WHY_PASSWORD && !strcmp(su.ssid, "ParrotNet"));
    static const uint8_t ev3[] = {5, 0, 1, 9, 'P', 'a', 'r', 'r', 'o', 't', 'N', 'e', 't'};
    reply(0xC3, 0, ev3, sizeof ev3);
    run(2);
    CHECK(cvnet_setup(&su) && su.phase == CVNET_SETUP_ONLINE);
    static const uint8_t ev4[] = {0, 0, 0, 0};
    reply(0xC3, 0, ev4, sizeof ev4);
    run(2);
    CHECK(!cvnet_setup(&su) && su.phase == CVNET_SETUP_OFF && !strcmp(su.ssid, "ParrotNet") && !su.password[0]);
    // started again, and stopped
    CHECK(cvnet_setup_start() == CVNET_BUSY && wait_job(100, &j) == CVNET_OK);
    CHECK(cvnet_setup_stop() == CVNET_BUSY && wait_job(100, &j) == CVNET_OK && setup_stops == 1);
    run(2);
    CHECK(!cvnet_setup(&su) && su.phase == CVNET_SETUP_OFF);
    // BOOTSEL: the magic, and then the adapter goes
    CHECK(cvnet_bootsel() == CVNET_BUSY && wait_job(100, &j) == CVNET_OK && j.kind == CVNET_JOB_BOOTSEL);
    CHECK(bootsels == 1 && !memcmp(bootsel_magic, "BOOTSEL!", 8));
    plug(false);
    run(5);
    CHECK(!cvnet_adapter() && cvnet_adapter_features() == 0 && cvnet_adapter_protocol() == 0);
    CHECK(cvnet_bootsel() == CVNET_E_NO_ADAPTER);

    // a Pico 2 with no radio
    features = 0x0007;
    plug(true);
    run(50);
    CHECK(cvnet_adapter() && (cvnet_adapter_features() & CVNET_FEAT_NO_RADIO));
    CHECK(cvnet_setup_start() == CVNET_E_NO_RADIO);
    CHECK(!strcmp(cvnet_words(CVNET_E_NO_RADIO, NULL), "This Pico has no Wi-Fi. You need a Pico 2 W."));
    features = 0x0003;
    // and the old protocol for the rest
    proto = 1;
    plug(false);
    run(5);
    plug(true);
    run(50);
}

static void test_proto2(void) {
    proto = 2;
    features = 0x0303;                  // setup, BOOTSEL, FUJI and TNFS (0.2.1)
    hellos_with_payload = hellos_empty = 0;
    plug(false);
    run(5);
    plug(true);
    run(50);
    CHECK(cvnet_adapter() && !strcmp(cvnet_adapter_version(), "0.2.0"));
    CHECK(cvnet_adapter_features() == (CVNET_FEAT_SETUP | CVNET_FEAT_BOOTSEL | CVNET_FEAT_FUJI | CVNET_FEAT_TNFS));
    CHECK(cvnet_adapter_protocol() == 2 && hellos_empty == 0);
    run(4000);
    cvnet_wifi_t w;
    CHECK(cvnet_wifi(&w) && w.state == CVNET_WIFI_ONLINE);
}

static void test_fuji(void) {
    cvnet_fuji_answer_t a;
    CHECK(cvnet_fuji_answer(&a) == CVNET_OK);              // none yet
    CHECK(cvnet_fuji_reset(true) == CVNET_OK);
    run(3);
    CHECK(fuji_resets == 1 && fuji_reset_flags == 1);
    // an echo: the parameters with their sizes, and the payload, as sent
    uint8_t pay[CVNET_FUJI_PAYLOAD];
    for (int i = 0; i < CVNET_FUJI_PAYLOAD; i++) pay[i] = (uint8_t)(255 - i);
    cvnet_fuji_t t = {.unit = 0x71, .cmd = 'E', .nparam = 3, .psize = {1, 2, 4}, .pval = {0x12, 0x3456, 0x789ABCDE},
                      .payload = pay, .plen = CVNET_FUJI_PAYLOAD};
    CHECK(cvnet_fuji(&t, fdata, sizeof fdata) == CVNET_BUSY);
    CHECK(cvnet_fuji(&t, fdata, sizeof fdata) == CVNET_E_BUSY);   // one at a time
    CHECK(fuji_wait(50, &a) == CVNET_OK);
    static const uint8_t head[] = {0x71, 'E', 3, 1, 0x12, 2, 0x56, 0x34, 4, 0xDE, 0xBC, 0x9A, 0x78};
    CHECK(a.answer == 0x06 && a.status == 1 && a.len == sizeof head + CVNET_FUJI_PAYLOAD);
    CHECK(!memcmp(fdata, head, sizeof head) && !memcmp(fdata + sizeof head, pay, CVNET_FUJI_PAYLOAD));
    CHECK(fuji_wait(1, &a) == CVNET_OK && a.len == sizeof head + CVNET_FUJI_PAYLOAD);   // (it stays till the next)
    // a READ for more than a frame holds: 1022, cut to the buffer given
    cvnet_fuji_t rd = {.unit = 0x72, .cmd = 'R', .nparam = 1, .psize = {2}, .pval = {2000}};
    CHECK(cvnet_fuji(&rd, fdata, sizeof fdata) == CVNET_BUSY && fuji_wait(50, &a) == CVNET_OK);
    CHECK(a.answer == 0x06 && a.len == CVNET_FUJI_DATA && fdata[1021] == (uint8_t)(1021 * 3));
    memset(fdata, 0x55, sizeof fdata);
    CHECK(cvnet_fuji(&rd, fdata, 100) == CVNET_BUSY && fuji_wait(50, &a) == CVNET_OK);
    CHECK(a.len == 100 && fdata[99] == (uint8_t)(99 * 3) && fdata[100] == 0x55);
    // refused here: units, sizes, payloads that can't be
    cvnet_fuji_t bad = t;
    bad.unit = 0x70;
    CHECK(cvnet_fuji(&bad, fdata, sizeof fdata) == CVNET_E_ARG);
    bad = t, bad.psize[1] = 3;
    CHECK(cvnet_fuji(&bad, fdata, sizeof fdata) == CVNET_E_ARG);
    bad = t, bad.plen = CVNET_FUJI_PAYLOAD + 1;
    CHECK(cvnet_fuji(&bad, fdata, sizeof fdata) == CVNET_E_ARG);
    bad = t, bad.nparam = 9;
    CHECK(cvnet_fuji(&bad, fdata, sizeof fdata) == CVNET_E_ARG);
    // the adapter's NAK for a command it hasn't, and its ERROR
    cvnet_fuji_t q = {.unit = 0x73, .cmd = 0x99};
    CHECK(cvnet_fuji(&q, fdata, sizeof fdata) == CVNET_BUSY && fuji_wait(50, &a) == CVNET_OK);
    CHECK(a.answer == 0x15 && a.status == 146 && a.len == 0);
    q.cmd = 'Q';
    CHECK(cvnet_fuji(&q, fdata, sizeof fdata) == CVNET_BUSY && fuji_wait(50, &a) == CVNET_E_ADAPTER);
    // cancelled, and its answer late: dropped, the next one's taken
    cvnet_fuji_t d = {.unit = 0x71, .cmd = 'D'};
    fuji_delay = 20;
    CHECK(cvnet_fuji(&d, fdata, sizeof fdata) == CVNET_BUSY);
    run(3);
    CHECK(cvnet_fuji_answer(&a) == CVNET_BUSY);
    cvnet_fuji_cancel();
    CHECK(cvnet_fuji_answer(&a) == CVNET_E_CANCELLED);
    cvnet_fuji_t st = {.unit = 0x71, .cmd = 'S', .nparam = 2, .psize = {1, 1}};
    CHECK(cvnet_fuji(&st, fdata, sizeof fdata) == CVNET_BUSY && fuji_wait(50, &a) == CVNET_OK);
    CHECK(a.len == 4 && fdata[0] == 5 && fdata[2] == 1);
    run(30);                                                // (the late one comes: nothing changes)
    CHECK(fuji_held_tag == -1 && cvnet_fuji_answer(&a) == CVNET_OK && a.len == 4 && fdata[0] == 5);
    // a slow answer (an OPEN waiting for the network) is waited for
    fuji_delay = 3000;
    CHECK(cvnet_fuji(&d, fdata, sizeof fdata) == CVNET_BUSY);
    CHECK(fuji_wait(5000, &a) == CVNET_OK && a.len == 1 && fdata[0] == 0xEE);
    // events, after a reset that asked for them
    uint8_t r[8] = {0x72, 10, 0, 1};
    reply(0xC8, 0, r, 4);
    r[0] = 0x78;
    reply(0xC8, 0, r, 4);
    run(2);
    CHECK(cvnet_fuji_events() == 0x82 && cvnet_fuji_events() == 0);
    // beside a fetch: both go on
    static const uint8_t abc[] = "abc";
    for (uint32_t i = 0; i < sizeof big; i++) big[i] = (uint8_t)(i * 7 + (i >> 9));
    body = big;
    body_len = 30000;
    got_n = 0;
    cvnet_job_t j;
    CHECK(cvnet_get("https://x/y", sink, NULL, 200000) == CVNET_BUSY);
    run(3);
    CHECK(cvnet_fuji(&st, fdata, sizeof fdata) == CVNET_BUSY && fuji_wait(50, &a) == CVNET_OK && a.len == 4);
    CHECK(cvnet_job(&j) == CVNET_BUSY);
    CHECK(wait_job(5000, &j) == CVNET_OK && got_n == 30000 && !memcmp(got, big, 30000));
    (void)abc;
}

static void test_fuji_timeout_and_loss(void) {
    cvnet_fuji_answer_t a;
    cvnet_fuji_t x = {.unit = 0x71, .cmd = 'X'};
    CHECK(cvnet_fuji(&x, fdata, sizeof fdata) == CVNET_BUSY);
    CHECK(fuji_wait(40000, &a) == CVNET_E_TIMEOUT);
    CHECK(cvnet_adapter());                                 // (its status still came: not gone)
    fuji_held_tag = -1;
    CHECK(cvnet_fuji(&x, fdata, sizeof fdata) == CVNET_BUSY);
    run(5);
    plug(false);
    CHECK(fuji_wait(5, &a) == CVNET_E_LOST);
    cvnet_fuji_t st = {.unit = 0x71, .cmd = 'S'};
    CHECK(cvnet_fuji(&st, fdata, sizeof fdata) == CVNET_E_NO_ADAPTER);
    plug(true);
    run(50);
    CHECK(cvnet_adapter_features() & CVNET_FEAT_FUJI);
    fuji_held_tag = -1;
    CHECK(cvnet_fuji(&st, fdata, sizeof fdata) == CVNET_BUSY && fuji_wait(50, &a) == CVNET_OK && a.len == 4);
}

// 0.2.2: TNFS folders, the Wi-Fi details and power save
static void test_022(void) {
    cvnet_job_t j;
    cvnet_wifi_info_t wi;
    static uint8_t buf[CVNET_DIR_BUF_MAX];
    // an adapter without them (0.2.1): CVNET_E_OLD at once
    CHECK(cvnet_dir_open("tnfs://h/games") == CVNET_E_OLD && cvnet_wifi_info(&wi) == CVNET_E_OLD);
    CHECK(cvnet_power_save(false) == CVNET_E_OLD && cvnet_dir_read(buf, 300, 0) == CVNET_E_OLD);
    features = 0x071B;                  // Parrot Wi-Fi 0.2.2
    plug(false);
    run(5);
    plug(true);
    run(50);
    CHECK(cvnet_adapter_features() == 0x071B && (cvnet_adapter_features() & CVNET_FEAT_TNFS_DIR));
    run(4000);
    // a folder
    cvnet_dir_t d;
    CHECK(cvnet_dir_open("https://h/games") == CVNET_E_ARG && cvnet_dir_open(NULL) == CVNET_E_ARG);
    CHECK(cvnet_dir_open("tnfs://h/games") == CVNET_BUSY && cvnet_dir_open("tnfs://h/games") == CVNET_E_BUSY);
    CHECK(wait_job(100, &j) == CVNET_OK && j.kind == CVNET_JOB_DIR_OPEN);
    CHECK(cvnet_dir_opened(&d) && d.result == 0 && d.extended && d.count == 3);
    CHECK(cvnet_dir_read(buf, 100, 0) == CVNET_E_ARG && cvnet_dir_read(NULL, 300, 0) == CVNET_E_ARG);
    CHECK(cvnet_dir_read(buf, 1021, 0) == CVNET_E_ARG);
    cvnet_dirent_t e;
    CHECK(cvnet_dir_read(buf, CVNET_DIR_BUF_MAX, 0) == CVNET_BUSY && wait_job(100, &j) == CVNET_OK);
    CHECK(cvnet_dir_next(&e) && e.flags == CVNET_DIR_FOLDER && !strcmp(e.name, "arcade"));
    CHECK(cvnet_dir_next(&e) && e.flags == 0 && e.size == 100 && e.modified == 1734000100 && !strcmp(e.name, "a.col"));
    CHECK(cvnet_dir_next(&e) && strlen(e.name) == 255 && e.size == 7 && e.modified == 9);
    CHECK(!cvnet_dir_next(&e) && cvnet_dir_end());
    // one at a time, in the smallest buffer
    CHECK(cvnet_dir_open("tnfs://h/games") == CVNET_BUSY && wait_job(100, &j) == CVNET_OK && !cvnet_dir_end());
    int seen = 0, reads = 0;
    while (!cvnet_dir_end() && reads < 10) {
        CHECK(cvnet_dir_read(buf, CVNET_DIR_BUF_MIN, 1) == CVNET_BUSY && wait_job(100, &j) == CVNET_OK);
        reads++;
        while (cvnet_dir_next(&e)) seen++;
    }
    CHECK(seen == 3 && reads == 3);
    CHECK(cvnet_dir_close() == CVNET_OK);
    run(3);
    CHECK(dir_closes == 1 && !cvnet_dir_opened(&d));
    // no folder open: the adapter's EBADF
    CHECK(cvnet_dir_read(buf, 300, 0) == CVNET_BUSY && wait_job(100, &j) == CVNET_E_ADAPTER);
    CHECK(j.why == CVNET_GET_TNFS && j.http == 6 && cvnet_dir_end() && !cvnet_dir_next(&e));
    // no such folder
    CHECK(cvnet_dir_open("tnfs://h/X") == CVNET_BUSY && wait_job(100, &j) == CVNET_E_ADAPTER);
    CHECK(j.why == CVNET_GET_TNFS && j.http == 2 && !cvnet_dir_opened(&d) && d.result == CVNET_GET_TNFS);
    CHECK(!strcmp(cvnet_words(CVNET_E_ADAPTER, &j), "That isn't on the file server."));
    // a reply whose count and bytes don't agree
    CHECK(cvnet_dir_open("tnfs://h/games") == CVNET_BUSY && wait_job(100, &j) == CVNET_OK);
    dir_bad_reply = 1;
    CHECK(cvnet_dir_read(buf, 300, 1) == CVNET_BUSY && wait_job(100, &j) == CVNET_E_ADAPTER && !cvnet_dir_next(&e));
    dir_bad_reply = 0;
    // the Wi-Fi details
    memset(&wi, 0xEE, sizeof wi);
    CHECK(cvnet_wifi_info(NULL) == CVNET_E_ARG);
    CHECK(cvnet_wifi_info(&wi) == CVNET_BUSY && wait_job(100, &j) == CVNET_OK && j.kind == CVNET_JOB_WIFI_INFO);
    static const uint8_t mac[6] = {0x02, 0x50, 0x57, 0, 0, 1}, bssid[6] = {0x02, 0, 0, 0, 0, 0xAA};
    CHECK(wi.state == CVNET_WIFI_ONLINE && wi.known && !memcmp(wi.mac, mac, 6) && wi.ip[3] == 7 && wi.netmask[0] == 255);
    CHECK(wi.gateway[3] == 1 && wi.dns[0] == 10 && wi.dns2[0] == 8 && !memcmp(wi.bssid, bssid, 6) && wi.power_save);
    // power save
    CHECK(cvnet_power_save(false) == CVNET_BUSY && wait_job(100, &j) == CVNET_OK && power_now == 0 && power_calls == 1);
    CHECK(cvnet_wifi_info(&wi) == CVNET_BUSY && wait_job(100, &j) == CVNET_OK && !wi.power_save);
    power_result = 2;
    CHECK(cvnet_power_save(true) == CVNET_BUSY && wait_job(100, &j) == CVNET_E_ADAPTER && power_now == 0);
    CHECK(!strcmp(cvnet_words(CVNET_E_ADAPTER, &j), "The adapter's Wi-Fi chip said no."));
    power_result = 1;
    CHECK(cvnet_power_save(true) == CVNET_BUSY && wait_job(100, &j) == CVNET_E_NO_RADIO);
    power_result = 0;
    CHECK(cvnet_power_save(true) == CVNET_BUSY && wait_job(100, &j) == CVNET_OK && power_now == 1);
    features = 0x071F;                  // no radio: at once
    plug(false);
    run(5);
    plug(true);
    run(50);
    CHECK(cvnet_power_save(false) == CVNET_E_NO_RADIO && power_calls == 4);
    features = 0x071B;
    plug(false);
    run(5);
    plug(true);
    run(4050);
}

static void test_tnfs(void) {
    cvnet_job_t j;
    cvnet_stat_t s;
    CHECK(cvnet_stat("https://x/y") == CVNET_E_ARG);
    CHECK(cvnet_stat("TNFS://apps.irata.online/fujiblast/coleco/fujiblst.col") == CVNET_BUSY);
    CHECK(wait_job(100, &j) == CVNET_OK && cvnet_stat_result(&s));
    CHECK(s.result == 0 && s.size == 57344 && s.mode == 0x81A4 && s.modified == 0x40302010 && s.created == 1);
    CHECK(cvnet_stat("tnfs://apps.irata.online/X") == CVNET_BUSY);
    CHECK(wait_job(100, &j) == CVNET_E_ADAPTER && j.why == CVNET_GET_TNFS && j.http == 2 && !cvnet_stat_result(&s));
    CHECK(!strcmp(cvnet_words(CVNET_E_ADAPTER, &j), "That isn't on the file server."));
    j.http = 1;
    CHECK(!strcmp(cvnet_words(CVNET_E_ADAPTER, &j), "The file server said no."));
    const int g0 = tnfs_gets;
    for (uint32_t i = 0; i < sizeof big; i++) big[i] = (uint8_t)(i * 7 + (i >> 9));
    body = big;
    body_len = 57344;
    got_n = 0;
    CHECK(cvnet_get("tnfs://apps.irata.online/fujiblast/coleco/fujiblst.col", sink, NULL, 100000) == CVNET_BUSY);
    CHECK(wait_job(5000, &j) == CVNET_OK && got_n == 57344 && !memcmp(got, big, 57344) && tnfs_gets == g0 + 1);
}

int main(void) {
#if CVNET_EXT_MEM
    static uint64_t mem[CVNET_MEM_SIZE / 8];
    cvnet_memory(mem);
#endif
    test_find();
    test_old_adapter();
    test_events();
    test_scan_join();
    test_get();
    test_unplug();
    test_cancel_and_late();
    test_silent();
    test_protocol2();
    test_proto2();
    test_fuji();
    test_fuji_timeout_and_loss();
    test_tnfs();
    test_022();
    printf("cvnet_test%s: %d checks, %d failed\n", CVNET_EXT_MEM ? " (CVNET_EXT_MEM)" : "", checks, fails);
    return fails != 0;
}
