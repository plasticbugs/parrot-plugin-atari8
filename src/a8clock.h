// SPDX-License-Identifier: GPL-3.0-only
// a8clock.h: the FujiNet's clock, device $45 (APETIME and fujinet-lib's
// clock formats), for a8fuji.c. The time comes from a time server, by SNTP
// as FujiNet's own does (pool.ntp.org unless the settings name another),
// through one of the Wi-Fi adapter's network units; the cart's own timer
// keeps it after that. Time zones are POSIX TZ strings, as FujiNet keeps
// them ("PST8PDT,M3.2.0,M11.1.0"; "UTC" if none).
#pragma once
#include <stdbool.h>
#include <stdint.h>

// The time, asked for once: 1 known, 0 still asking (call again), -1 not
// to be had (no adapter, no answer: asked again 30 seconds later). unit:
// a network unit ($71 to $78) the Atari isn't using, 0 if none is free;
// server: "pool.ntp.org", or "host:port". restart: a new request from the
// Atari (a request that was given up on starts again).
int a8clock_sync(uint8_t unit, const char *server, bool restart);

// Forget the time (the cart's clock was set again, or for a test)
void a8clock_forget(void);

// A read command's answer, len bytes into out, the time in time zone tz:
// false for a command that isn't a time
bool a8clock_format(uint8_t cmd, const char *tz, uint8_t *out, int len);
