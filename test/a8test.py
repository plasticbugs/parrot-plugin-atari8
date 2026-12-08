#!/usr/bin/env python3
# test/a8test.py OUT.xex: a small Atari program for test/run.sh, written
# here so the tests need no one's game. It plays a tone on POKEY's first
# channel (AUDF 72, AUDC $AA: about 437 Hz, volume 10), a higher one while
# START is held (AUDF 36), and none while the fire button is held. The
# screen is red, and blue while the stick is pushed.
import sys

code = bytes([
    0xA9, 0x00, 0x8D, 0x08, 0xD2,       # 2000 LDA #0  STA AUDCTL
    0xA9, 0x03, 0x8D, 0x0F, 0xD2,       # 2005 LDA #3  STA SKCTL
    # loop:
    0xA2, 0x48,                         # 200A LDX #72
    0xAD, 0x1F, 0xD0,                   # 200C LDA CONSOL
    0x29, 0x01,                         # 200F AND #1 (START: 0 when held)
    0xD0, 0x02,                         # 2011 BNE +2
    0xA2, 0x24,                         # 2013 LDX #36
    0x8E, 0x00, 0xD2,                   # 2015 STX AUDF1
    0xA9, 0xAA,                         # 2018 LDA #$AA
    0xAC, 0x84, 0x02,                   # 201A LDY STRIG0 (0 when held)
    0xD0, 0x02,                         # 201D BNE +2
    0xA9, 0xA0,                         # 201F LDA #$A0 (volume 0)
    0x8D, 0x01, 0xD2,                   # 2021 STA AUDC1
    0xA9, 0x34,                         # 2024 LDA #$34 (red)
    0xAC, 0x78, 0x02,                   # 2026 LDY STICK0 (15 at rest)
    0xC0, 0x0F,                         # 2029 CPY #15
    0xF0, 0x02,                         # 202B BEQ +2
    0xA9, 0x84,                         # 202D LDA #$84 (blue)
    0x8D, 0xC6, 0x02,                   # 202F STA COLOR2
    0x8D, 0xC8, 0x02,                   # 2032 STA COLOR4
    0x4C, 0x0A, 0x20,                   # 2035 JMP loop
])
start = 0x2000
xex = bytes([0xFF, 0xFF, start & 255, start >> 8, (start + len(code) - 1) & 255, (start + len(code) - 1) >> 8]) + code
xex += bytes([0xE0, 0x02, 0xE1, 0x02, start & 255, start >> 8])     # RUNAD
open(sys.argv[1], 'wb').write(xex)
