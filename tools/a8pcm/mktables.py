#!/usr/bin/env python3
"""tools/a8pcm/mktables.py > src/a8pcmtab.h: a8pcm.c's two tables.

a8pcm_fir: the low pass from the steps (4 to a sample) down to the DAC's
samples, 64 taps, symmetric, so half of them. Flat to nearly half the
samples' rate, and rising towards it as much as the DAC's hold and the
steps' averages take off. In 1/32768ths, their sum 32768.

a8pcm_mix: POKEY's level for the volumes' sum, 0 to 64 (four channels at 15,
and 4 for the console speaker), 0 to 4095. POKEY's output isn't linear:
one channel is nearly so, and four loud ones together come to well under
four times one. y = v / (1 + (v / 24.5) ^ 3) ^ (1/3) is a smooth curve with
that shape: straight at first, 14 of 15 for one channel at its loudest and
about 24 of 60 for all four.
"""
from math import cos, pi, sin

TAPS, OVER = 64, 4
h = []
for i in range(TAPS):
    t = i - (TAPS - 1) / 2
    a = 0
    for k in range(48):
        f = (k + 0.5) * 0.01
        droop = sin(pi * f) / (pi * f) * sin(pi * f / OVER) / (pi * f / OVER)
        a += cos(2 * pi * f * t / OVER) / droop
    h.append(a * (0.54 + 0.46 * cos(2 * pi * t / TAPS)))
s = sum(h)
fir = [round(x / s * 32768) for x in h]
mix = [v / (1 + (v / 24.5) ** 3) ** (1 / 3) for v in range(65)]
top = mix[-1]
mix = [round(v / top * 4095) for v in mix] + [4095]


def table(name, kind, v):
    print(f"static const {kind} {name}[{len(v)}] = {{")
    for i in range(0, len(v), 11):
        print("    " + ", ".join(str(x) for x in v[i:i + 11]) + ",")
    print("};")


print("// SPDX-License-Identifier: GPL-3.0-only")
print("// Made by tools/a8pcm/mktables.py, which says what these are. Don't edit.")
table("a8pcm_fir", "int16_t", fir[:TAPS // 2])
table("a8pcm_mix", "uint16_t", mix)
print(f"#define A8PCM_MIX_TOP {top:.4f}f     // a8pcm_mix's 4095, in volumes")
