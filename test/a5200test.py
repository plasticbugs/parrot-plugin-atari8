#!/usr/bin/env python3
# test/a5200test.py OUT.a52: a small 5200 cartridge for test/run.sh, written
# here so the tests need no one's game. Each frame it plays what the 5200
# reads from controller 1 on POKEY's channels, which the plugin plays on
# the console's PSG:
#   channel 1  AUDF = POT0, the stick's x (114 at rest, 228 with pot common off)
#   channel 2  AUDF = POT1, the stick's y
#   channel 3  AUDF = KBCODE & $1F | $40 while a keypad key is down, else silent
# Pot common (CONSOL bit 2) is on, and off while the fire button is held,
# as games turn it off to look for a Trak-Ball. $BFFD = $FF: the 5200's OS
# starts the cartridge straight away, without its title screen.
import sys

org = 0xB000
code = bytearray()
labels = {}
fixups = []                     # (offset of a branch's operand, label)


def emit(*b):
    code.extend(b)


def label(name):
    labels[name] = org + len(code)


def branch(op, name):           # a relative branch to a label
    emit(op, 0)
    fixups.append((len(code) - 1, name))


emit(0x78, 0xD8)                        # SEI  CLD
emit(0xA9, 0x00, 0x8D, 0x0E, 0xD4)      # LDA #0  STA NMIEN
emit(0x8D, 0x08, 0xE8)                  # STA AUDCTL
emit(0xA9, 0x02, 0x8D, 0x0F, 0xE8)      # LDA #2  STA SKCTL (keypad scan on)
label('loop')
emit(0xA9, 0x04)                        # LDA #4 (pot common on)
emit(0xAC, 0x10, 0xC0)                  # LDY TRIG0 (0 while held)
branch(0xD0, 'consol')                  # BNE
emit(0xA9, 0x00)                        # LDA #0 (off)
label('consol')
emit(0x8D, 0x1F, 0xC0)                  # STA CONSOL
label('vbl')                            # wait for line 248
emit(0xAD, 0x0B, 0xD4, 0xC9, 0x7C)      # LDA VCOUNT  CMP #124
branch(0xD0, 'vbl')                     # BNE
emit(0xAD, 0x00, 0xE8, 0x8D, 0x00, 0xE8)    # LDA POT0  STA AUDF1
emit(0xAD, 0x01, 0xE8, 0x8D, 0x02, 0xE8)    # LDA POT1  STA AUDF2
emit(0xA9, 0xA8, 0x8D, 0x01, 0xE8, 0x8D, 0x03, 0xE8)  # LDA #$A8 (tone, volume 8)  STA AUDC1  STA AUDC2
emit(0xA2, 0xA0)                        # LDX #$A0 (silent)
emit(0xAD, 0x0F, 0xE8, 0x29, 0x04)      # LDA SKSTAT  AND #4 (0 while a key is down)
branch(0xD0, 'nokey')                   # BNE
emit(0xAD, 0x09, 0xE8, 0x29, 0x1F, 0x09, 0x40)  # LDA KBCODE  AND #$1F  ORA #$40
emit(0x8D, 0x04, 0xE8, 0xA2, 0xA8)      # STA AUDF3  LDX #$A8
label('nokey')
emit(0x8E, 0x05, 0xE8)                  # STX AUDC3
emit(0x8D, 0x0B, 0xE8)                  # STA POTGO (the next frame's pots)
label('out')                            # wait for line 248 to pass
emit(0xAD, 0x0B, 0xD4, 0xC9, 0x7C)      # LDA VCOUNT  CMP #124
branch(0xF0, 'out')                     # BEQ
emit(0x4C, labels['loop'] & 255, labels['loop'] >> 8)   # JMP loop

for at, name in fixups:
    rel = labels[name] - (org + at + 1)
    assert -128 <= rel <= 127
    code[at] = rel & 255

cart = bytearray([0xFF]) * 4096
cart[:len(code)] = code
cart[0xFE8:0xFFD] = bytes(0x00 for _ in range(0xFFD - 0xFE8))   # title: blank
cart[0xFFD] = 0xFF                                               # no title screen
cart[0xFFE] = org & 255
cart[0xFFF] = org >> 8
open(sys.argv[1], 'wb').write(cart)
