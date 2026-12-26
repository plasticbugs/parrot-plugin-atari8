// SPDX-License-Identifier: GPL-3.0-only
// test/fujistub.c: the FujiNet for test/bench.sh, with nothing attached. The
// SIO hook (sio.c, pokey.c) runs as in the plugin, and every FujiNet
// command gets a NAK, as from a FujiNet that isn't there.
#include <stdbool.h>

#include "config.h"
#include "atari.h"
#include "sio.h"

int A8_FujiSIOV(int device, int command) { (void)device, (void)command; return 'N'; }
int A8_FujiAccept(int device, int command, int aux1, int aux2, int *dir, int *len) {
    (void)device, (void)command, (void)aux1, (void)aux2, (void)dir, (void)len;
    return 'N';
}
void A8_FujiStart(UBYTE const *data, int len) { (void)data, (void)len; }
int A8_FujiResult(UBYTE *data, int max, int *len) { (void)data, (void)max; *len = 0; return 'E'; }
void a8fuji_reset(bool cold) { (void)cold; }
void A8_FujiBoot(void) {}
void A8_FujiCommandFrame(void) {}
void A8_FujiMotor(int on) { (void)on; }
int A8_FujiStreamOn;
void A8_FujiStreamOut(UBYTE byte) { (void)byte; }
int A8_FujiStreamIn(void) { return -1; }
int A8_FujiStreamWaiting(void) { return 0; }
