# lib

Code a plugin can build on, beyond the SDK's. `lib/` is on every
plugin's include path (`#include "z80/z80.h"`); add a folder's `.c` file
to the plugin's sources, or include it where its README says.

| Folder | What | License |
|---|---|---|
| `wired.h` | the console's controller for a screen-kernel plugin | MIT |
| `tms9918_rgb.h` | the console's 16 colours as RGB, for previews | MIT |
| `scalen/` | a picture scaled from N columns or lines to M, keeping thin strokes; half size, half-size sprites and a score line kept at full size, for pictures bigger than the screen | MIT |
| `dial/` | an arcade dial or spinner from the stick, a pad or a mouse | MIT |
| `z80/` | the Z80 as MAME 0.288 runs it, one copy for any number of CPUs | BSD 3-Clause (MAME) |
| `z80lite/` | a small, fast Z80 that runs whole instructions, for a sound CPU or when RAM is short | MIT |
| `sched/` | MAME 0.288's scheduler: CPUs, timers and input lines in MAME's order | BSD 3-Clause (MAME) |
| `mcs48/` | the 8035 and its family (MCS-48), an arcade sound board's CPU | BSD 3-Clause (MAME) |
| `mb88/` | Fujitsu's MB88xx 4-bit MCUs, inside Namco's 50XX to 54XX | BSD 3-Clause (MAME) |
| `namco/` | Namco's custom I/O chips on the three-Z80 boards (Galaga, Dig Dug): the 06XX bus and NMI timer, the 51XX inputs and coins, the 53XX DIP switches, the 54XX sound controller | BSD 3-Clause (MAME) |
| `er2055/` | the GI ER-2055 EAROM, 64 bytes of high scores and settings (Dig Dug, Atari boards) | BSD 3-Clause (MAME) |
| `sp0250/` | the GI SP0250 speech chip | BSD 3-Clause (MAME) |
| `ay8910/` | the AY-3-8910 and YM2149, any number, as MAME 0.288 makes them, the cart's samples from them, and outputs through a board's resistors | BSD 3-Clause (MAME) |
| `wsg/` | Namco's wavetable sound chips: the 3-voice WSG (Pac-Man, Galaga), the 15XX (Mappy) and the CUS30 (Rolling Thunder) | BSD 3-Clause (MAME) |
| `resnet/` | a board's colours from its resistors: MAME's `compute_resistor_weights` and `combine_weights`, so a driver's palette code ports as it is | BSD 3-Clause (MAME) |
| `m6809/` | the 6809 | BSD 3-Clause (MAME) |
| `m6800/` | the 6800, 6802 and 6808 | BSD 3-Clause (MAME) |
| `m6502/` | the NMOS 6502, with MAME's cycles and interrupt timing, and a proof board: Asteroids Deluxe | BSD 3-Clause (MAME) |
| `pokey/` | Atari's POKEY: sound, timers, pots, keyboard and RANDOM, with a fast way through quiet clocks | BSD 3-Clause (MAME) |
| `avgdvg/` | Atari's vector generators (the DVG and the AVGs), and their lines on the console's bitmap | BSD 3-Clause (MAME) |
| `discrete/` | some of MAME's discrete sound nodes: RC and active filters, LFSR noise, square waves, sample-and-hold | BSD 3-Clause (MAME) |
| `nescv/` | a frame plugin's picture encoder: an emulator's picture as the frame kernel's lists, a band at a time | LGPL 2.1 (the NES plugin) |
| `arcade/` | an arcade plugin's lists with samples, DAC, picture, loop, coin, and ROMs from the card, and the picture put right after a byte the console misread | MIT |
| `tms9918/` | for a machine with the console's video chip (ColecoVision, MSX1, SG-1000): that machine's TMS9918A with its status byte, and its video RAM and registers copied to the console's a list at a time, healed after a misread | MIT |
| `ay2sn/` | a machine's AY-3-8910, SCC or SN76489 played on the console's SN76489, worked out once a frame | MIT |

The MAME cores came from the cart's arcade plugins (Time Pilot, Star
Trek, Donkey Kong Jr., Robotron). Each was checked by building its
plugin on it and comparing with MAME, frame by frame and instruction by
instruction, and each README says how. They are templates: the board's
`.c` file sets the CPU's connections (memory, ports, waits) as macros
and includes the core, so they run inline. Build that file with `-O3
-fno-data-sections` (`references/porting.md`, "Memory and the build").

`ay8910/` grew from the Time Pilot plugin's AY code and was made
general for Jungle King and Popeye: any number of AYs or YMs, every
output table, the envelope and the ports. Writes are queued with their
tick, and `ay8910_run` makes a run of ticks' sum in a few steps, the
same as ticking each one. Its README has the board's side with
`lib/sched`, the cart's sample path, and the proof: Jungle King, Popeye
and Time Pilot in MAME, every sample the same.

`nescv/` came from the NES plugin, and the Neo Geo Pocket Color plugin
runs on it too. Its README says how it was checked.

`arcade/` is what the cart's Donkey Kong, Time Pilot and Mappy plugins
share around their boards, with Galaga's black runs, picture in parts
and heal. Its README shows the loop.

`mb88/`, `namco/` and `er2055/` came from the Galaga plugin's board,
with the 53XX and the EAROM added for Dig Dug. `namco/proof/` runs
Galaga's and Dig Dug's boards on them against MAME 0.288: every byte of
every frame, and the MCUs' traces instruction by instruction. Their
READMEs say how.

`z80lite/` came from the Neo Geo Pocket Color plugin's sound CPU. It is
a third the size of `z80/`, but it runs whole instructions, so it can't
match MAME's timeslices. Its README says which of the two to use, and
how it was checked against `z80/`.

`wsg/` came from the Mappy plugin's 15XX, with MAME's 3-voice WSG and
CUS30 added. It makes the same samples as MAME: it was checked against
MAME's own output with Galaga, Ms. Pac-Man, Mappy and Rolling Thunder,
and against the Mappy plugin. Its README says how, and how a board makes
the cart's samples from it.

`resnet/` came from Jungle King's palette. It gives the same doubles as
MAME's own `resnet.cpp`, built from MAME's source next to it, and the
same 64 pens as MAME running Jungle King. Its README says how.

`m6502/`, `pokey/`, `avgdvg/` and `discrete/` were written for Atari's
6502 vector games. `m6502/proof/` runs Asteroids Deluxe on all four
beside MAME: every instruction, every POKEY and discrete sample, and
every vector the same over 6,000 frames. Its board is the place to start
a port from (`references/porting.md`, "Atari's 6502 vector boards").

`tms9918/` and `ay2sn/` came from the MSX plugin (`tms.c`, `mirror.c`
and `sound.c`), made general for the ColecoVision, the Super Game Module
and the SG-1000. They are the Parrot Cart contributors' and MIT here,
though the MSX plugin as a whole is GPL-3.0. Their READMEs say how a
board wires them, what changed on the way, and how they were checked.
`references/porting.md`, "Machines with the console's chips", is where
to start.

A plugin that uses one keeps its license with it: the folder's `LICENSE`
and a credit in the plugin's README.

`lib/test.sh` runs every folder's smoke test; the kit's CI runs it too.
