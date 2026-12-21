// SPDX-License-Identifier: GPL-3.0-only
// a8clock.c: the FujiNet's clock (a8clock.h). The commands and their
// formats are FujiNet's (fujinet-firmware's lib/device/fujiClock, GPL-3.0),
// written again here for the cart.
#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"

#include "a8clock.h"
#include "a8fnio.h"

// ---- the time server (SNTP, RFC 4330) --------------------------------------------------
#define NTP_UNIX   2208988800u      // 1900 to 1970, in seconds
#define RETRY_US   30000000u        // after a failure, the next try
#define WAIT_US    1500000u         // an answer's wait, each of 3 tries

static struct {
    bool known;
    int64_t base_us;                // Unix time in microseconds, less time_us_64()
    bool failed;
    uint64_t failed_at;
    uint8_t step, tries, unit;
    uint64_t sent_at;
    uint8_t pkt[48];
    uint8_t ans[48];                // the answers come here (after the call that asked has returned)
    char spec[80];
} c;

enum { S_OPEN, S_WRITE, S_STATUS, S_READ, S_CLOSE };

void a8clock_forget(void) {
    memset(&c, 0, sizeof c);
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

// One command to the unit: 1 done (all right), 0 busy, -1 failed
static int ask(uint8_t cmd, uint8_t aux1, const uint8_t *data, uint16_t len, uint8_t *reply, uint16_t want) {
    uint16_t got;
    bool ack;
    uint8_t status;
    const int r = fnio_net(c.unit, cmd, aux1, 0, data, len, reply, want, &got, &ack, &status);
    if (r == FNIO_BUSY) return 0;
    return r == FNIO_OK && ack && status == 1 && got >= want ? 1 : -1;
}

static int give_up(void) {
    c.failed = true;
    c.failed_at = time_us_64();
    c.step = S_OPEN;
    return -1;
}

int a8clock_sync(uint8_t unit, const char *server, bool restart) {
    if (c.known) return 1;
    if (restart) {
        if (c.failed && time_us_64() - c.failed_at < RETRY_US) return -1;
        c.failed = false;
        c.step = S_OPEN;
        c.tries = 0;
        c.unit = unit;
    }
    if (c.failed || !c.unit) return give_up();
    for (;;) {
        int r;
        switch (c.step) {
        case S_OPEN: {              // read and write, no translation
            snprintf(c.spec, sizeof c.spec, strchr(server, ':') ? "N:UDP://%.64s/" : "N:UDP://%.64s:123/", server);
            r = ask('O', 12, (const uint8_t *)c.spec, (uint16_t)(strlen(c.spec) + 1), NULL, 0);
            if (r <= 0) return r < 0 ? give_up() : 0;
            // a client's request, version 4, its time a random number to see again in the answer
            memset(c.pkt, 0, sizeof c.pkt);
            c.pkt[0] = 0x23;
            const uint64_t t = time_us_64() * 0x9E3779B97F4A7C15ull;
            memcpy(c.pkt + 40, &t, 8);
            c.step = S_WRITE;
            break;
        }
        case S_WRITE: {             // (again after a wait with no answer: the same request)
            r = ask('W', 48, c.pkt, 48, NULL, 0);
            if (r <= 0) return r < 0 ? give_up() : 0;
            c.sent_at = time_us_64();
            c.tries++;
            c.step = S_STATUS;
            break;
        }
        case S_STATUS: {            // the answer there yet?
            const uint8_t *st = c.ans;
            r = ask('S', 0, NULL, 0, c.ans, 4);
            if (r == 0) return 0;
            if (r < 0) return give_up();
            if ((st[0] | st[1] << 8) >= 48) {
                c.step = S_READ;
                break;
            }
            if (time_us_64() - c.sent_at < WAIT_US) return 0;
            if (c.tries >= 3) {
                c.step = S_CLOSE;   // (no answer: closed, then given up)
                c.pkt[0] = 0;
                break;
            }
            c.step = S_WRITE;
            break;
        }
        case S_READ: {
            const uint8_t *a = c.ans;
            r = ask('R', 48, NULL, 0, c.ans, 48);
            if (r == 0) return 0;
            if (r < 0) return give_up();
            // a server's answer (mode 4), synchronized (stratum 1 to 15), to this request
            const uint32_t secs = be32(a + 40), frac = be32(a + 44);
            if ((a[0] & 7) != 4 || a[1] == 0 || a[1] > 15 || memcmp(a + 24, c.pkt + 40, 8) != 0 || !secs) {
                c.pkt[0] = 0;
            } else {
                const uint64_t now = time_us_64();
                // (from 2036 the 32 bits start again: a time before 1970 is the next era's)
                const int64_t unix_s = secs >= NTP_UNIX ? (int64_t)(secs - NTP_UNIX) : (int64_t)secs + 4294967296ll - NTP_UNIX;
                const int64_t us = unix_s * 1000000 + (int64_t)(((uint64_t)frac * 1000000u) >> 32) + (int64_t)(now - c.sent_at) / 2;
                c.base_us = us - (int64_t)now;
                c.pkt[0] = 1;       // (known once closed)
            }
            c.step = S_CLOSE;
            break;
        }
        case S_CLOSE:
            r = ask('C', 0, NULL, 0, NULL, 0);
            if (r == 0) return 0;
            c.step = S_OPEN;
            if (c.pkt[0] != 1) return give_up();
            c.known = true;
            return 1;
        }
    }
}

// ---- time zones (POSIX TZ: "std offset [dst [offset] [,start[/time],end[/time]]]") --------
// (dates from 1970 to 2105: days and seconds fit 32 bits)
static uint32_t days_from_civil(int y, int m, int d) {      // days since 1970-01-01
    y -= m <= 2;
    const uint32_t era = (uint32_t)y / 400, yoe = (uint32_t)y - era * 400;
    const uint32_t doy = (uint32_t)(153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + (uint32_t)d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

static void civil_from_days(uint32_t z, int *y, int *m, int *d) {
    z += 719468;
    const uint32_t era = z / 146097, doe = z - era * 146097;
    const uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const uint32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yoe + era * 400) + (*m <= 2);
}

static bool leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

static const char *tz_name(const char *p) {
    if (*p == '<') {
        while (*p && *p != '>') p++;
        return *p ? p + 1 : p;
    }
    while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) p++;
    return p;
}

static const char *tz_num(const char *p, int *v) {
    *v = 0;
    while (*p >= '0' && *p <= '9') *v = *v * 10 + (*p++ - '0');
    return p;
}

// [+-]h[:m[:s]], in seconds; NULL if there's no number
static const char *tz_hms(const char *p, int32_t *secs) {
    int sign = 1, h, m = 0, s = 0;
    if (*p == '+' || *p == '-') sign = *p++ == '-' ? -1 : 1;
    if (*p < '0' || *p > '9') return NULL;
    p = tz_num(p, &h);
    if (*p == ':') p = tz_num(p + 1, &m);
    if (*p == ':') p = tz_num(p + 1, &s);
    *secs = sign * (h * 3600 + m * 60 + s);
    return p;
}

typedef struct {
    char kind;                      // 'M' month.week.day, 'J' Julian day 1-365, 'n' day 0-365
    int m, w, d;
    int32_t at;                     // seconds into the day, local time
} rule_t;

static const char *tz_rule(const char *p, rule_t *r) {
    r->at = 7200;
    r->kind = *p == 'M' || *p == 'J' ? *p++ : 'n';
    p = tz_num(p, r->kind == 'M' ? &r->m : &r->d);
    if (r->kind == 'M') {
        if (*p == '.') p = tz_num(p + 1, &r->w);
        if (*p == '.') p = tz_num(p + 1, &r->d);
    }
    if (*p == '/') {
        const char *q = tz_hms(p + 1, &r->at);
        p = q ? q : p + 1;
    }
    return p;
}

static uint32_t rule_day(const rule_t *r, int y) {
    const uint32_t jan1 = days_from_civil(y, 1, 1);
    if (r->kind == 'J') return jan1 + (uint32_t)r->d - 1 + (leap(y) && r->d >= 60);
    if (r->kind == 'n') return jan1 + (uint32_t)r->d;
    static const uint8_t DAYS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const int m = r->m >= 1 && r->m <= 12 ? r->m : 1;
    const uint32_t first = days_from_civil(y, m, 1);
    const int wd = (int)((first + 4) % 7);                  // 1970-01-01 was a Thursday
    uint32_t day = first + (uint32_t)(((r->d - wd) % 7 + 7) % 7 + (r->w > 0 ? r->w - 1 : 0) * 7);
    const uint32_t n = DAYS[m - 1] + (m == 2 && leap(y));
    while (day >= first + n) day -= 7;
    return day;
}

// Seconds east of UTC in time zone tz at Unix time t
static int32_t tz_offset(const char *tz, uint32_t t) {
    int32_t std, dst;
    const char *p = tz_hms(tz_name(tz), &std);
    if (!p) return 0;                                       // "UTC", or nothing
    std = -std;                                             // (POSIX counts west)
    const char *q = tz_name(p);
    if (q == p) return std;                                 // no summer time
    p = q;
    dst = std + 3600;
    if (*p && *p != ',') {
        int32_t v;
        q = tz_hms(p, &v);
        if (q) dst = -v, p = q;
    }
    rule_t a = {'M', 3, 2, 0, 7200}, b = {'M', 11, 1, 0, 7200};    // (with none, the USA's)
    if (*p == ',') {
        p = tz_rule(p + 1, &a);
        if (*p == ',') tz_rule(p + 1, &b);
    }
    int y, m, d;
    civil_from_days((uint32_t)(t + std) / 86400, &y, &m, &d);
    const int64_t start = (int64_t)rule_day(&a, y) * 86400 + a.at - std, end = (int64_t)rule_day(&b, y) * 86400 + b.at - dst;
    const bool summer = start < end ? t >= start && t < end : t < end || t >= start;
    return summer ? dst : std;
}

// ---- the formats -----------------------------------------------------------------------
bool a8clock_format(uint8_t cmd, const char *tz, uint8_t *out, int len) {
    if (!c.known) return false;
    const uint64_t us = (uint64_t)(c.base_us + (int64_t)time_us_64());
    const uint32_t t = (uint32_t)(us / 1000000);
    const int hund = (int)((uint32_t)(us - (uint64_t)t * 1000000) / 10000);
    const int32_t off = cmd == 'Z' ? 0 : tz_offset(tz && *tz ? tz : "UTC", t);
    const uint32_t lt = t + (uint32_t)off, sod = lt % 86400;
    int y, mo, d;
    civil_from_days(lt / 86400, &y, &mo, &d);
    const int h = (int)(sod / 3600), mi = (int)(sod / 60 % 60), s = (int)(sod % 60);
    uint8_t b[32];
    int n;
    memset(b, 0, sizeof b);
    switch (cmd) {
    case 0x93:                      // APETIME: day, month, year - 2000, hour, minute, second
    case 0x9A:
        b[0] = (uint8_t)d, b[1] = (uint8_t)mo, b[2] = (uint8_t)(y - 2000), b[3] = (uint8_t)h, b[4] = (uint8_t)mi, b[5] = (uint8_t)s;
        n = 6;
        break;
    case 'T':                       // simple: century, year, month, day, hour, minute, second
    case 'M':                       // ... and hundredths
        b[0] = (uint8_t)(y / 100), b[1] = (uint8_t)(y % 100), b[2] = (uint8_t)mo, b[3] = (uint8_t)d;
        b[4] = (uint8_t)h, b[5] = (uint8_t)mi, b[6] = (uint8_t)s, b[7] = (uint8_t)hund;
        n = cmd == 'M' ? 8 : 7;
        break;
    case 'P':                       // ProDOS
        b[0] = (uint8_t)(d + (mo << 5)), b[1] = (uint8_t)(((y % 100) << 1) + (mo >> 3)), b[2] = (uint8_t)mi, b[3] = (uint8_t)h;
        n = 4;
        break;
    case 'S':                       // Apple III SOS: YYYYMMDD0HHMMSS000
        n = snprintf((char *)b, sizeof b, "%04d%02d%02d0%02d%02d%02d000", y, mo, d, h, mi, s) + 1;
        break;
    case 'I':                       // ISO 8601, with the zone's offset (UTC: +0000)
    case 'Z': {
        const int32_t o = off < 0 ? -off : off;
        n = snprintf((char *)b, sizeof b, "%04d-%02d-%02dT%02d:%02d:%02d%c%02d%02d", y, mo, d, h, mi, s,
                     off < 0 ? '-' : '+', (int)(o / 3600), (int)(o / 60 % 60)) + 1;
        break;
    }
    default:
        return false;
    }
    memset(out, 0, (size_t)len);
    memcpy(out, b, (size_t)(n < len ? n : len));
    return true;
}
