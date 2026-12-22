#!/usr/bin/env python3
# test/fujitest.py DIR [ECHO_PORT [HOST]]: a disk and two small Atari
# programs for test/run.sh's FujiNet tests, written here so the tests need
# no one's software:
#
#   DIR/fntest.atr    a disk that boots on its own: a green screen and a
#                     tone (AUDF 54, AUDC $AA), for CONFIG to mount and boot
#   DIR/fujitest.xex  talks to the FujiNet through the OS's SIO (SIOV, $E459):
#                     an app key written and read back, N1: opened to an
#                     echo server (N:TCP://127.0.0.1:ECHO_PORT/), written,
#                     its status read until the echo is there, read and
#                     closed, and a command the FujiNet doesn't know, which
#                     must be NAKed (DSTATS 139). Then the clock ($45), its
#                     time from the time server test/run.sh starts (NTP_TIME
#                     below, UTC) in fnconfig.ini's zone (NTP_ZONE), and in
#                     one the program sets. Then CONFIG's page about the
#                     adapter (GET_ADAPTERCONFIG_EXTENDED): the model's
#                     gateway, netmask, DNS, MAC and BSSID. All right: a
#                     green screen and a tone of AUDF 36. A step that went
#                     wrong: a red screen and a tone of AUDF 100 + 8 * the
#                     step (1 to 18).
#   DIR/hosttest.xex  a disk from a server: host slot 2 set to HOST (a TNFS
#                     server, "127.0.0.1:PORT"), /ATARI/FNTEST.ATR from it
#                     set in D2's slot and mounted, its first sector read
#                     through D2, and D2's slot read back; then the
#                     server's /ATARI/ folder, listed: the folder GAMES/,
#                     FNTEST.ATR and the end (.hidden left out), and opened
#                     again, as CONFIG does at each move of its cursor (the
#                     FujiNet keeps the listing). The same tones.
#   DIR/hostold.xex   the same with an adapter that can't list a folder
#                     (Parrot Wi-Fi 0.2.1): the note "(update Parrot Wi-Fi
#                     to list)", then FNTEST.ATR, the copy kept on the card.
#   DIR/hostoff.xex   the same with no adapter: the note "(server out of
#                     reach)", then the copy kept on the card.
#   DIR/stream.xex    the netstream (FUJI $F0) to the echo server, TCP with
#                     "REGISTER": the motor line on, STREAM_TEXT out of the
#                     serial port (SEROUT) and back in (SERIN), "REGISTER"
#                     first, the motor off, and "STOP". Then on again, and a
#                     command with the motor on, which ends the stream; then
#                     a stream to a port where nothing listens, which fails
#                     (DSTATS 144). The same tones.
#
# The app key is creator $1234, app 1, key 2: the plugin keeps it in
# /FujiNet/Settings/12340102.key, "HELLO PARROT".
import os
import sys

NTP_TIME = (2026, 12, 21, 12, 34, 56)           # the test's time server's time, UTC
NTP_ZONE = 'PST8PDT,M3.2.0,M11.1.0'             # fnconfig.ini's: winter, UTC-8
ALT_ZONE = 'AEST-10AEDT,M10.1.0,M4.1.0/3'       # a program's: summer, UTC+11


class Asm:
    """Just enough of a 6502 assembler for these programs."""
    IMM = {'LDA': 0xA9, 'LDX': 0xA2, 'LDY': 0xA0, 'CMP': 0xC9, 'CPX': 0xE0, 'CPY': 0xC0, 'AND': 0x29}
    ABS = {'LDA': 0xAD, 'STA': 0x8D, 'LDX': 0xAE, 'STX': 0x8E, 'LDY': 0xAC, 'STY': 0x8C,
           'JMP': 0x4C, 'JSR': 0x20, 'CMP': 0xCD}
    ABX = {'LDA': 0xBD, 'STA': 0x9D, 'CMP': 0xDD}
    ABY = {'LDA': 0xB9, 'STA': 0x99}
    REL = {'BNE': 0xD0, 'BEQ': 0xF0}
    ZP = {'LDA': 0xA5, 'CMP': 0xC5}
    ONE = {'RTS': 0x60, 'INX': 0xE8, 'CLC': 0x18, 'SEC': 0x38, 'ASL': 0x0A, 'SEI': 0x78, 'CLI': 0x58}

    def __init__(self, org):
        self.org = org
        self.code = bytearray()
        self.labels = {}
        self.fix = []       # (offset, label, kind)

    def pc(self):
        return self.org + len(self.code)

    def label(self, name):
        assert name not in self.labels, name
        self.labels[name] = self.pc()

    def op(self, name, arg=None, mode=None):
        c = self.code
        if name in self.ONE:
            c.append(self.ONE[name])
        elif mode == 'z':
            c += bytes([self.ZP[name], arg & 0xFF])
        elif mode == '#':
            c += bytes([self.IMM[name], arg & 0xFF])
        elif name in self.REL:
            c += bytes([self.REL[name], 0])
            self.fix.append((len(c) - 1, arg, 'rel'))
        else:
            table = self.ABX if mode == 'x' else self.ABY if mode == 'y' else self.ABS
            c.append(table[name])
            if isinstance(arg, str):
                c += b'\0\0'
                self.fix.append((len(c) - 2, arg, 'abs'))
            else:
                c += bytes([arg & 0xFF, arg >> 8])

    def data(self, b):
        self.code += bytes(b)

    def word(self, v):
        if isinstance(v, str):
            self.code += b'\0\0'
            self.fix.append((len(self.code) - 2, v, 'abs'))
        else:
            self.code += bytes([v & 0xFF, v >> 8])

    def done(self):
        for at, name, kind in self.fix:
            v = self.labels[name]
            if kind == 'abs':
                self.code[at], self.code[at + 1] = v & 0xFF, v >> 8
            else:
                d = v - (self.org + at + 1)
                assert -128 <= d <= 127, name
                self.code[at] = d & 0xFF
        return bytes(self.code)


AUDF1, AUDC1, AUDCTL, SKCTL, COLOR4, SIOV, RTCLOK = 0xD200, 0xD201, 0xD208, 0xD20F, 0x02C8, 0xE459, 0x14
COLDSV = 0xE477


def tone_and_colour(a, audf, colour):
    a.op('LDA', 0, '#'); a.op('STA', AUDCTL)
    a.op('LDA', 3, '#'); a.op('STA', SKCTL)
    a.op('LDA', audf, '#'); a.op('STA', AUDF1)
    a.op('LDA', 0xAA, '#'); a.op('STA', AUDC1)
    a.op('LDA', colour, '#'); a.op('STA', COLOR4)


def boot_disk():
    # one boot sector at $0700: flags, 1 sector, load at $0700, init $0706 (an RTS);
    # the OS then jumps to the load address + 6
    a = Asm(0x0700)
    a.data([0x00, 0x01, 0x00, 0x07, 0x40, 0x07])
    a.label('go')
    tone_and_colour(a, 54, 0xC6)
    a.label('spin')
    a.op('JMP', 'spin')
    a.label('init')
    a.op('RTS')
    sector = bytearray(a.done())
    sector[4], sector[5] = a.labels['init'] & 0xFF, a.labels['init'] >> 8
    sector = bytes(sector).ljust(128, b'\0')
    sectors = 720
    size = sectors * 128
    header = bytes([0x96, 0x02, (size >> 4) & 0xFF, (size >> 12) & 0xFF, 128, 0,
                    (size >> 20) & 0xFF]).ljust(16, b'\0')
    return header + sector + bytes(size - 128)


def program(steps, data, boot=False, fail_boot=False):
    """steps: (name, DCB, check, wanted DSTATS[, again]), each run in turn
    through SIOV. A DCB is (device, command, DSTATS, buffer, length, aux1,
    aux2); check (buffer, bytes) compares the first bytes of a buffer after
    the step. again: a step whose check fails is run again a frame later, up
    to 240 times (the network's answer may not be in yet).
    data: (label, bytes) for the buffers.
    boot: all right, then half a second later a cold start (JMP $E477), as
    FujiNet's lobby restarts the Atari to boot what it mounted in D1.
    fail_boot: the same after a failed step's tone, as the lobby restarts
    the Atari whether its mount worked or not."""
    a = Asm(0x3000)
    tone_and_colour(a, 0, 0x34)
    a.op('LDA', 0, '#'); a.op('STA', AUDC1)
    for n, step in enumerate(steps, 1):
        if callable(step[1]):               # code of the step's own (it jumps to fail)
            a.op('LDA', n, '#'); a.op('STA', 'step')
            step[1](a, n)
            continue
        name, d, check, want = step[:4]
        again = len(step) > 4 and step[4]
        a.op('LDA', n, '#'); a.op('STA', 'step')
        if again:
            a.op('LDA', 240, '#'); a.op('STA', 'tries')
            a.label(f'again_{n}')
        a.op('LDX', 0, '#')
        a.label(f'copy_{n}')
        a.op('LDA', name, 'x'); a.op('STA', 0x0300, 'x'); a.op('INX'); a.op('CPX', 12, '#')
        a.op('BNE', f'copy_{n}')
        a.op('JSR', SIOV)
        if want is not None:            # (None: whatever it answers, as FujiNet's lobby has it)
            a.op('CPY', want, '#')
            a.op('BEQ', f'ok_{n}')
            a.op('JMP', 'fail')
        a.label(f'ok_{n}')
        if check:
            buf, want_bytes = check
            a.op('LDX', 0, '#')
            a.label(f'cmp_{n}')
            a.op('LDA', buf, 'x'); a.op('CMP', f'want_{n}', 'x'); a.op('BEQ', f'cmp_ok_{n}')
            if again:           # a frame, then again while there are tries left
                a.op('LDA', RTCLOK, 'z')
                a.label(f'frame_{n}')
                a.op('CMP', RTCLOK, 'z'); a.op('BEQ', f'frame_{n}')
                a.op('LDA', 'tries'); a.op('SEC'); a.data([0xE9, 1]); a.op('STA', 'tries')     # SBC #1
                a.op('BEQ', f'out_{n}'); a.op('JMP', f'again_{n}')
                a.label(f'out_{n}')
            a.op('JMP', 'fail')
            a.label(f'cmp_ok_{n}')
            a.op('INX'); a.op('CPX', len(want_bytes), '#'); a.op('BNE', f'cmp_{n}')
    tone_and_colour(a, 36, 0xC6)            # all right
    if boot:
        a.label('cold')
        a.op('LDA', 30, '#'); a.op('STA', 'tries')
        a.label('wait_boot')
        a.op('LDA', RTCLOK, 'z')
        a.label('frame_boot')
        a.op('CMP', RTCLOK, 'z'); a.op('BEQ', 'frame_boot')
        a.op('LDA', 'tries'); a.op('SEC'); a.data([0xE9, 1]); a.op('STA', 'tries')     # SBC #1
        a.op('BNE', 'wait_boot')
        a.op('JMP', COLDSV)
    a.label('spin_ok')
    a.op('JMP', 'spin_ok')
    a.label('fail')                         # a tone of 100 + 8 * the step
    a.op('LDA', 0, '#'); a.op('STA', AUDCTL)
    a.op('LDA', 3, '#'); a.op('STA', SKCTL)
    a.op('LDA', 'step'); a.op('ASL'); a.op('ASL'); a.op('ASL'); a.op('CLC')
    a.data([0x69, 100])                     # ADC #100
    a.op('STA', AUDF1)
    a.op('LDA', 0xAA, '#'); a.op('STA', AUDC1)
    a.op('LDA', 0x34, '#'); a.op('STA', COLOR4)
    if boot and fail_boot:
        a.op('JMP', 'cold')
    a.label('spin_fail')
    a.op('JMP', 'spin_fail')
    for step in steps:
        if callable(step[1]):
            continue
        name, (dev, cmd, dstats, buf, length, aux1, aux2) = step[:2]
        a.label(name)
        a.data([dev, 1, cmd, dstats])
        a.word(buf)
        a.data([15, 0, length & 0xFF, length >> 8, aux1, aux2])
    for n, step in enumerate(steps, 1):
        if not callable(step[1]) and step[2]:
            a.label(f'want_{n}'); a.data(step[2][1])
    a.label('step'); a.data([0])
    a.label('tries'); a.data([0])
    for label, b in data:
        a.label(label); a.data(b)
    code = a.done()
    org, end = a.org, a.org + len(code) - 1
    xex = bytes([0xFF, 0xFF, org & 0xFF, org >> 8, end & 0xFF, end >> 8]) + code
    xex += bytes([0xE0, 0x02, 0xE1, 0x02, org & 0xFF, org >> 8])    # RUNAD
    return xex


def fuji_program(echo_port):
    # an app key written and read back; N1: written, its status, read, closed;
    # a command the FujiNet doesn't know (NAK: 139)
    steps = [
        ('ak_open_w', (0x70, 0xDC, 0x80, 'ak_w', 6, 0, 0), None, 1),
        ('ak_write', (0x70, 0xDE, 0x80, 'keydata', 64, 12, 0), None, 1),
        ('ak_open_r', (0x70, 0xDC, 0x80, 'ak_r', 6, 0, 0), None, 1),
        ('ak_read', (0x70, 0xDD, 0x40, 'rbuf', 66, 0, 0), ('rbuf', bytes([12, 0]) + b'HELLO PARROT'), 1),
        ('n_open', (0x71, ord('O'), 0x80, 'spec', 256, 12, 0), None, 1),
        ('n_write', (0x71, ord('W'), 0x80, 'echo', 6, 6, 0), None, 1),
        ('n_status', (0x71, ord('S'), 0x40, 'sbuf', 4, 0, 0), ('sbuf', bytes([6, 0, 1])), 1, True),
        ('n_read', (0x71, ord('R'), 0x40, 'nbuf', 6, 6, 0), ('nbuf', b'PARROT'), 1),
        ('n_close', (0x71, ord('C'), 0x00, 'sbuf', 0, 0, 0), None, 1),
        ('unknown', (0x70, 0xAA, 0x00, 'sbuf', 0, 0, 0), None, 139),
        ('clk_ape', (0x45, 0x93, 0x40, 'tbuf', 6, 0, 0), ('tbuf', bytes([21, 12, 26, 4, 34, 56])), 1),
        ('clk_iso', (0x45, ord('I'), 0x40, 'ibuf', 25, 0, 0), ('ibuf', b'2026-12-21T04:34:56-0800\0'), 1),
        ('clk_utc', (0x45, ord('Z'), 0x40, 'ibuf', 25, 0, 0), ('ibuf', b'2026-12-21T12:34:56+0000\0'), 1),
        ('clk_tzlen', (0x45, ord('L'), 0x40, 'lbuf', 1, 0, 0), ('lbuf', bytes([len(NTP_ZONE) + 1])), 1),
        ('clk_settz', (0x45, 0x99, 0x80, 'zone', len(ALT_ZONE), len(ALT_ZONE), 0), None, 1),
        ('clk_alt', (0x45, 0x93, 0x40, 'tbuf', 6, 1, 0), ('tbuf', bytes([21, 12, 26, 23, 34, 56])), 1),
        # (the model's pretend network, test/wifi/model/host/model.c: gateway
        # and DNS 192.168.4.1, netmask 255.255.255.0, MAC 02:50:57:00:00:01,
        # BSSID 02:00:00:00:00:01; at 101 in the answer, and as text at 204)
        ('adapter', (0x70, 0xC4, 0x40, 'acfg', 240, 0, 0),
         ('acfg2', bytes([192, 168, 4, 1, 255, 255, 255, 0, 192, 168, 4, 1, 2, 0x50, 0x57, 0, 0, 1, 2, 0, 0, 0, 0, 1])), 1),
        ('adapter_s', (0x70, 0xC4, 0x40, 'acfg', 240, 0, 0), ('acfg3', b'02:50:57:00:00:01\0'), 1),
    ]
    data = [('ak_w', [0x34, 0x12, 0x01, 0x02, 0x01, 0x00]),       # creator $1234, app 1, key 2, write
            ('ak_r', [0x34, 0x12, 0x01, 0x02, 0x00, 0x00]),       # ... read
            ('keydata', b'HELLO PARROT'.ljust(64, b'\0')),
            ('echo', b'PARROT'), ('spec', f'N:TCP://127.0.0.1:{echo_port}/'.encode().ljust(256, b'\0')),
            ('sbuf', bytes(4)), ('nbuf', bytes(6)), ('rbuf', bytes(66)),
            ('tbuf', bytes(6)), ('ibuf', bytes(25)), ('lbuf', bytes(1)), ('zone', ALT_ZONE.encode()),
            ('acfg', bytes(101)), ('acfg2', bytes(204 - 101)), ('acfg3', bytes(240 - 204))]
    return program(steps, data)


def host_program(host, entries):
    # D2 from host slot 2 (fujinet.online: the stand-in's folder on the card),
    # /ATARI/FNTEST.ATR, to read; mounted; its first sector read through D2
    # (DDEVIC $32 with DUNIT 1, as the OS adds them); D2's slot read back;
    # then /ATARI/'s entries, each starting with the bytes given
    steps = [
        ('set_hosts', (0x70, 0xF3, 0x80, 'hosts', 256, 0, 0), None, 1),
        ('set_path', (0x70, 0xE2, 0x80, 'path', 256, 1, 0x11), None, 1),
        ('mount', (0x70, 0xF8, 0x00, 'sec', 0, 1, 1), None, 1),
        ('read_sec', (0x32, ord('R'), 0x40, 'sec', 128, 1, 0), ('sec', bytes([0x00, 0x01, 0x00, 0x07])), 1),
        ('rd_slots', (0x70, 0xF2, 0x40, 'slots', 304, 0, 0), ('slots2', bytes([1, 0x41]) + b'FNTEST.ATR\0'), 1),
        ('open_dir', (0x70, 0xF7, 0x80, 'dpath', 256, 1, 0), None, 1),
    ]
    for i, e in enumerate(entries):
        steps.append((f'dir_{i}', (0x70, 0xF6, 0x40, 'ent', 36, 36, 0), ('ent', e), 1))
    steps.append(('close_dir', (0x70, 0xF5, 0x00, 'ent', 0, 0, 0), None, 1))
    # opened again, as CONFIG does at each move of its cursor: the same first entry
    steps.append(('open_again', (0x70, 0xF7, 0x80, 'dpath', 256, 1, 0), None, 1))
    steps.append(('dir_again', (0x70, 0xF6, 0x40, 'ent', 36, 36, 0), ('ent', entries[0]), 1))
    steps.append(('close_again', (0x70, 0xF5, 0x00, 'ent', 0, 0, 0), None, 1))
    data = [('hosts', b'SD'.ljust(32, b'\0') + host.encode().ljust(32, b'\0') + bytes(192)),
            ('path', b'/ATARI/FNTEST.ATR'.ljust(256, b'\0')), ('sec', bytes(128)),
            ('slots', bytes(38)), ('slots2', bytes(304 - 38)),
            ('dpath', b'/ATARI/'.ljust(256, b'\0')), ('ent', bytes(36))]
    return program(steps, data)


def mount_program(host, path, sector, lobby=False):
    """FujiNet's lobby starting a game (its mount(), fujinet-lobby's
    clients/src/main.c): the host slots read, the last one set to the
    game's server, that host mounted, the device slots read and D1's set
    to the game's disk, its full path set, the disk mounted, the game's app
    key written (creator 1, app 1, key 16: FujiBlast's), then a cold start.
    Before the cold start, the disk's first sector read through D1 must
    start with sector's bytes. DTIM 15 in each DCB, as the lobby has it.
    A step that fails plays its tone (the mount's: 100 + 8 * 7).
    lobby: as the lobby itself, D1's status asked first (a running program
    asking must not change what boots), no sector read, and a cold start
    after a failed step too, as the lobby does."""
    slot = 7
    entry = bytes([slot, 0]) + path.encode()[:35].ljust(36, b'\0')
    steps = [
        ('d1_status', (0x31, ord('S'), 0x40, 'scratch', 4, 0, 0), None, None),   # (whatever it answers)
        ('get_hosts', (0x70, 0xF4, 0x40, 'scratch', 256, 0, 0), None, 1),
        ('put_hosts', (0x70, 0xF3, 0x80, 'hosts', 256, 0, 0), None, 1),
        ('mount_host', (0x70, 0xF9, 0x00, 'scratch', 0, slot, 0), None, 1),
        ('get_slots', (0x70, 0xF2, 0x40, 'scratch', 304, 0, 0), None, 1),
        ('put_slots', (0x70, 0xF1, 0x80, 'slots', 304, 0, 0), None, 1),
        ('set_path', (0x70, 0xE2, 0x80, 'path', 256, 0, slot << 4), None, 1),
        ('mount', (0x70, 0xF8, 0x00, 'scratch', 0, 0, 1), None, 1),
        ('ak_open', (0x70, 0xDC, 0x80, 'ak_w', 6, 0, 0), None, 1),
        ('ak_write', (0x70, 0xDE, 0x80, 'keydata', 64, 9, 0), None, 1),
        ('read_sec', (0x31, ord('R'), 0x40, 'sec', 128, 1, 0), ('sec', sector), 1),
    ]
    steps = steps[:-1] if lobby else steps[1:]
    data = [('hosts', b'SD'.ljust(32, b'\0') + bytes(32 * (slot - 1)) + host.encode().ljust(32, b'\0')),
            ('slots', entry + bytes(38 * 7)), ('path', path.encode().ljust(256, b'\0')),
            ('ak_w', [0x01, 0x00, 0x01, 0x10, 0x01, 0x00]),       # creator 1, app 1, key 16, write
            ('keydata', b'FUJIBLAST'.ljust(64, b'\0')), ('sec', bytes(128)), ('scratch', bytes(304))]
    return program(steps, data, boot=True, fail_boot=lobby)


SEROUT = SERIN = 0xD20D
IRQEN = IRQST = 0xD20E
AUDF3, AUDF4, SKRES, PACTL, POKMSK = 0xD204, 0xD206, 0xD20A, 0xD302, 0x10
STREAM_TEXT = b'PARROT NETSTREAM'


def stream_out_in(sent, back):
    """code for a step: POKEY set up as a netstream program has it (AUDF3
    39, 19200 baud), the motor line on, sent out of SEROUT a byte at a
    time (each when the last has gone: IRQST's output-ready bit), then
    len(back) bytes from SERIN (IRQST's serial-input bit), 4 seconds at
    most, compared with back; then the motor off. The IRQs stay off (SEI):
    the bits are polled. With back empty: no byte may come in a second."""
    def code(a, n):
        a.op('JMP', f'go_{n}')
        a.label(f'sent_{n}'); a.data(sent)
        a.label(f'back_{n}'); a.data(back)
        a.label(f'go_{n}')
        a.op('SEI')
        a.op('LDA', 39, '#'); a.op('STA', AUDF3)
        a.op('LDA', 0, '#'); a.op('STA', AUDF4)
        a.op('LDA', 0x28, '#'); a.op('STA', AUDCTL)
        a.op('LDA', 0x13, '#'); a.op('STA', SKCTL); a.op('STA', SKRES)
        a.op('LDA', 0x34, '#'); a.op('STA', PACTL)         # the motor on
        a.op('LDA', 0x30, '#'); a.op('STA', IRQEN)         # serial in, output ready
        a.op('LDX', 0, '#')
        a.label(f'tx_{n}')
        a.op('LDA', f'sent_{n}', 'x'); a.op('STA', SEROUT)
        a.label(f'txw_{n}')
        a.op('LDA', IRQST); a.op('AND', 0x10, '#'); a.op('BNE', f'txw_{n}')
        a.op('LDA', 0x20, '#'); a.op('STA', IRQEN); a.op('LDA', 0x30, '#'); a.op('STA', IRQEN)
        a.op('INX'); a.op('CPX', len(sent), '#'); a.op('BNE', f'tx_{n}')
        a.op('LDA', 240 if back else 60, '#'); a.op('STA', 'tries')
        a.op('LDX', 0, '#')
        a.label(f'rx_{n}')
        a.op('LDA', RTCLOK, 'z'); a.op('STA', 'tick')
        a.label(f'rxw_{n}')
        a.op('LDA', IRQST); a.op('AND', 0x20, '#'); a.op('BEQ', f'rxb_{n}')
        a.op('LDA', RTCLOK, 'z'); a.op('CMP', 'tick'); a.op('BEQ', f'rxw_{n}')
        a.op('STA', 'tick')
        a.op('LDA', 'tries'); a.op('SEC'); a.data([0xE9, 1]); a.op('STA', 'tries')     # SBC #1
        a.op('BNE', f'rxw_{n}')
        a.op('JSR', 'motor_off')
        if not back:                        # (a second, and nothing: all right)
            a.op('JMP', f'done_{n}')
            a.label(f'rxb_{n}')
            a.op('JSR', 'motor_off'); a.op('JMP', 'fail')
            a.label(f'done_{n}')
            return
        a.op('JMP', 'fail')
        a.label(f'rxb_{n}')
        a.op('LDA', SERIN); a.op('STA', 'rxbuf', 'x')
        a.op('LDA', 0x10, '#'); a.op('STA', IRQEN); a.op('LDA', 0x30, '#'); a.op('STA', IRQEN)
        a.op('INX'); a.op('CPX', len(back), '#'); a.op('BNE', f'rx_{n}')
        a.op('JSR', 'motor_off')
        a.op('LDX', 0, '#')
        a.label(f'cmp_{n}')
        a.op('LDA', 'rxbuf', 'x'); a.op('CMP', f'back_{n}', 'x'); a.op('BEQ', f'cmp_ok_{n}')
        a.op('JMP', 'fail')
        a.label(f'cmp_ok_{n}')
        a.op('INX'); a.op('CPX', len(back), '#'); a.op('BNE', f'cmp_{n}')
    return code


def motor_on(a, n):
    a.op('LDA', 0x34, '#'); a.op('STA', PACTL)


def motor_off_sub(a, n):
    """the subroutine motor_off (the motor off, POKEY's IRQs as the OS has
    them, CLI), jumped over"""
    a.op('JMP', 'past_motor_off')
    a.label('motor_off')
    a.op('LDA', 0x3C, '#'); a.op('STA', PACTL)
    a.op('LDA', POKMSK, 'z'); a.op('STA', IRQEN)
    a.op('CLI'); a.op('RTS')
    a.label('past_motor_off')


def stream_program(echo_port):
    def enable(host, flags):
        return host.encode() + b'\0' + bytes([flags, 39])
    steps = [
        ('motor_sub', motor_off_sub),
        ('ns_on', (0x70, 0xF0, 0x80, 'f_reg', 64, echo_port >> 8, echo_port & 0xFF), None, 1),
        ('ns_io', stream_out_in(STREAM_TEXT, b'REGISTER' + STREAM_TEXT)),
        ('ns_stop', (0x70, 0xF0, 0x80, 'f_stop', 64, 0, 0), None, 1),
        ('ns_again', (0x70, 0xF0, 0x80, 'f_tcp', 64, echo_port >> 8, echo_port & 0xFF), None, 1),
        ('ns_motor', motor_on),
        ('ns_cmd', (0x70, 0x3F, 0x40, 'scratch', 1, 0, 0), None, 1),        # a command, the motor on
        ('ns_io2', stream_out_in(STREAM_TEXT, b'')),                         # (nothing back: it ended)
        ('ns_none', (0x70, 0xF0, 0x80, 'f_none', 64, 0, 1), None, 144),     # port 1: nothing there
    ]
    data = [('f_reg', enable('127.0.0.1', 3).ljust(64, b'\0')),            # TCP, REGISTER
            ('f_tcp', enable('127.0.0.1', 1).ljust(64, b'\0')),
            ('f_stop', b'STOP'.ljust(64, b'\0')), ('f_none', enable('127.0.0.1', 1).ljust(64, b'\0')),
            ('scratch', bytes(4)), ('rxbuf', bytes(32)), ('tick', bytes(1))]
    return program(steps, data)


def game_xex():
    """a game that's an .xex: the boot disk's tone (AUDF 54), and nothing
    else"""
    a = Asm(0x2800)
    tone_and_colour(a, 54, 0xC6)
    a.label('spin')
    a.op('JMP', 'spin')
    code = a.done()
    org, end = a.org, a.org + len(code) - 1
    return (bytes([0xFF, 0xFF, org & 0xFF, org >> 8, end & 0xFF, end >> 8]) + code +
            bytes([0xE0, 0x02, 0xE1, 0x02, org & 0xFF, org >> 8]))


def boot_lobby_program():
    """CONFIG's L: boot mode 2 (SET_BOOT_MODE, the lobby into D1), then a
    cold start"""
    steps = [('boot_mode', (0x70, 0xD6, 0x00, 'scratch', 0, 2, 0), None, 1)]
    return program(steps, [('scratch', bytes(4))], boot=True)


if __name__ == '__main__':
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    open(os.path.join(out, 'fntest.atr'), 'wb').write(boot_disk())
    open(os.path.join(out, 'fujitest.xex'), 'wb').write(fuji_program(int(sys.argv[2]) if len(sys.argv) > 2 else 0))
    host = sys.argv[3] if len(sys.argv) > 3 else 'fujinet.online'
    for name, entries in (('hosttest', [b'GAMES/\0', b'FNTEST.ATR\0', b'\x7f\x7f']),
                          ('hostold', [b'(update Parrot Wi-Fi to list)\0', b'FNTEST.ATR\0']),
                          ('hostoff', [b'(server out of reach)\0', b'FNTEST.ATR\0'])):
        open(os.path.join(out, name + '.xex'), 'wb').write(host_program(host, entries))
    # the lobby's start, with the game's disk: fntest.atr, or the disk named
    # in A8_MOUNT_DISK (its first sector is what D1 must read)
    disk = os.environ.get('A8_MOUNT_DISK')
    sector = open(disk, 'rb').read()[16:32] if disk else boot_disk()[16:32]
    open(os.path.join(out, 'mount.xex'), 'wb').write(mount_program(host, 'fujiblast/atari/fujiblst.atr', sector))
    open(os.path.join(out, 'lobby.xex'), 'wb').write(mount_program(host, 'fujiblast/atari/fujiblst.atr', sector, True))
    open(os.path.join(out, 'bootlobby.xex'), 'wb').write(boot_lobby_program())
    # (and one whose game isn't on the server: its mount fails; and one whose
    # game is an .xex, game.xex)
    open(os.path.join(out, 'lobbymiss.xex'), 'wb').write(mount_program(host, 'fujiblast/atari/missing.atr', sector, True))
    open(os.path.join(out, 'lobbyxex.xex'), 'wb').write(mount_program(host, 'fujiblast/atari/game.xex', sector, True))
    open(os.path.join(out, 'game.xex'), 'wb').write(game_xex())
    open(os.path.join(out, 'stream.xex'), 'wb').write(stream_program(int(sys.argv[2]) if len(sys.argv) > 2 else 0))
    # fnconfig.ini for fujitest.xex: the zone, and the time server (NTP_PORT in
    # the environment: test/run.sh's, on 127.0.0.1); always 4096 bytes, as the
    # plugin keeps it
    ini = f'[General]\ntimezone={NTP_ZONE}\n[Network]\nsntpserver=127.0.0.1:{os.environ.get("NTP_PORT", "123")}\n'
    open(os.path.join(out, 'fnconfig.ini'), 'wb').write(ini.encode().ljust(4096, b'\n'))
