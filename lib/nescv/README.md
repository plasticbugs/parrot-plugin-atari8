# lib/nescv

A frame plugin's picture encoder: an emulator's 256 x 192 picture, one
byte a pixel, turned into the frame kernel's lists (`parrotcart_frames()`,
`sdk/gbcv/kernel/gbkernel.asm`). The screen is Graphics II, 32 x 24
cells, each 8-pixel row in two of the console's 15 colours. Each third of
the screen has 256 pattern slots, so a cell the console already has costs
only its name. The names are double-buffered and flip in vertical blank,
so the console always shows a whole picture.

It came from the NES plugin and also runs the Neo Geo Pocket Color
plugin, which added a band over some columns only and a faster key.

| File | What |
|---|---|
| `nescv.h` | the API, with what each call does |
| `nescv.c` | the encoder, and the NES's APU as PSG bytes |
| `test.c` | the smoke test |
| `LICENSE` | the GNU LGPL 2.1 |

Add it to the plugin's sources (`lib/` is on the include path already):

```cmake
target_sources(mygame PRIVATE ${PARROTCART_DIR}/lib/nescv/nescv.c)
set_source_files_properties(${PARROTCART_DIR}/lib/nescv/nescv.c
    PROPERTIES COMPILE_OPTIONS "-O3;-fno-data-sections")
target_compile_definitions(mygame PRIVATE NESCV_FAST_KEYS)
```

Its hot functions go in RAM on the cart (`.time_critical`).

## Use

```c
#include "nescv/nescv.h"

static nescv_t enc;                 // about 92 KB: keep it static
static uint8_t list[NESCV_LIST_MAX];

nescv_init(&enc);

// when the emulator has drawn a frame, if a picture is wanted
if (nescv_wants_picture(&enc)) {
    for (int r = 0; r < NESCV_ROWS; r++)          // band r: 8 lines from line 8r
        nescv_band(&enc, r, pixels + r * 8 * pitch, pitch, lut);
    nescv_band_done(&enc, ++index, C_BLACK);      // C_BLACK: the border
}

// once each TV frame (cvf_frames() has moved on), in the plugin's loop
if (!pending) {
    n = nescv_tv_frame(&enc, psg, npsg, list);   // psg: this frame's PSG bytes
    pending = true;
}
if (pending && cvf_publish(list, n)) pending = false;   // (false: the last one isn't taken yet)
```

`lut` maps the emulator's pixel bytes to colours 1-15. With `lut` NULL
the pixels are colours 1-15 already, and the encoder takes a faster path
that keys each row by its eight colours.

A picture that changes in one place only (a handheld's screen inside a
border, say) can send just those cells: `nescv_band_start()`, then
`nescv_band_cols(e, r, px, pitch, lut, c0, c1)` for columns `c0` to
`c1 - 1` of each band that changed, then `nescv_band_done()`. The cells
left out keep what the last picture had.

`nescv_vram()` and `nescv_reg()` put the plugin's writes (sprites, a
register) at the start of the next list. `nescv_psg()` makes PSG bytes
from a NES APU's state, for a NES-like sound chip. Everything else is in
`nescv.h`.

### With sprites

Built with `-DNESCV_SPRITES`, a picture can bring the console's own
sprites (16 x 16, one colour each), for a machine whose moving objects
would lose colours in the two-colour cells. It takes about 3 KB of RAM
more and 4 to 5 KB of code:

```c
if (nescv_wants_picture(&enc)) {
    nescv_sprites_start(&enc);
    for (each sprite, the front one first)
        nescv_sprite(&enc, x, y, colour, rows);   // rows: 16 of 16 bits, bit 15 left
    ... nescv_band() and nescv_band_done(), the picture without them
}
```

The patterns go in ahead and the attributes into a table that isn't on
screen, and the flip to the picture's names turns to its sprites too, in
plain lists and in lists with samples. So the sprites and the background
never show apart. If only the sprites move, only they are sent.

The console shows four sprites on a line, and all 16 lines of a sprite
count, the empty ones too. The caller chooses which ones, and draws the
rest into the picture. Keep a choice for a second or so, or an object at
the limit changes back and forth (the Intellivision plugin's
`src/intvspr.c` has one way).

### With samples

Built with `-DNESCV_PCM` (and `lib/arcade/arclist.c`, `arcdac.c`),
`nescv_pcm_list()` makes lists back to back with `lib/arcade`'s 100
samples each (`references/porting.md`, "Lists back to back"), for a
machine that plays a speech chip or a DAC:

```c
if (samples_playing) {
    n = nescv_pcm_list(&enc, arc_dac_samples(&dac, s, ARC_PCM_N), list);
    after = 2;
} else if (after) {                 // two short lists, so the next starts in the blank
    n = arc_list_after(list, psg, arc_dac_silence(&dac, psg));
    after--;
} else {
    n = nescv_tv_frame(&enc, psg, npsg, list);
}
```

Such a list starts wherever the last one ended, so the registers (the
flip to a finished picture, the border, `nescv_reg()`'s) go in its blank
part, safe anywhere, and the flip can tear one TV frame. The cells, the
names and `nescv_vram()`'s go between the samples at 31 cycles a byte, a
run in each gap; what's left of a gap sends the screen as it is again.
That's about a third of what `nescv_tv_frame()` sends, so a picture
takes about three times the lists, and pictures come half as often.

## Switches

| Define | What |
|---|---|
| `NESCV_FAST_KEYS` | compares cells four words at a time instead of with `memcmp`, which newlib does a byte at a time. The pictures are the same, only faster. The NES plugin leaves it out only to stay what ran on its console tests |
| `NESCV_MEMO_BITS=N` | rows remembered, 2^N at 8 bytes each (12 by default: 32 KB). 10 saves 24 KB, at the cost of more rows worked out again |
| `NESCV_LUTS` | `nescv_band_luts()`, four tables for a picture dithered as it goes in |
| `NESCV_BESIDE` | `nescv_cells()`, `nescv_offer_cells()` and `nescv_prepare()`, for a picture made over several TV frames beside the encoder |
| `NESCV_PCM` | `nescv_pcm_list()`, lists with samples (above) |

## Cost on the cart

About 10 KB of code and tables with `-O3`, and `nescv_t` is 92 KB of RAM
(68 KB with `NESCV_MEMO_BITS=10`). A busy picture can need more writes
than one TV frame has time for: it then takes two or three frames, and
the pictures in between are skipped. A third of the screen with more
than 255 different cells keeps some cells' old look for a picture
(`stats.held`).

`bench.c` counts the lists' time with `tools/armcount`: a picture of
made-up tiles scrolling a pixel a list.

```sh
tools/armcount/build.sh /tmp/nvbench.elf lib/nescv/bench.c --hot lib/nescv/nescv.c -- -DNESCV_FAST_KEYS
tools/armcount/build.sh /tmp/nvpcm.elf lib/nescv/bench.c lib/arcade/arclist.c lib/arcade/arcdac.c \
    --hot lib/nescv/nescv.c -- -DNESCV_FAST_KEYS -DNESCV_PCM -DBENCH_PCM
~/armcount-venv/bin/python3 tools/armcount/armcount.py /tmp/nvpcm.elf --lists 600 --from 20 \
    --print work_us_sum --print work_us_max --print work_count --print pictures
```

A list that starts no picture took 0.12 ms on average (0.31 ms at
most) from `nescv_tv_frame()`, and 0.49 ms (0.60 ms) from
`nescv_pcm_list()`, 0.40 ms of that the DAC and the samples' list. A
list that starts a picture looks its cells up, which costs the same
either way. In 580 lists, 92 pictures went to the console without
samples and 44 with them.

`lib/test.sh` runs its smoke test, `test.c`, as it is, with
`NESCV_FAST_KEYS` and with `NESCV_PCM`: pictures go through the encoder,
its lists run on a model of the console's video RAM, and the screen read
back must match pixel for pixel. With `NESCV_PCM`, a picture and the
caller's writes go in through lists with samples, each by the kernel's
rules and as long as `lib/arcade` makes it, then the lists after them.

## License

The GNU LGPL 2.1 (`LICENSE`), as the NES plugin it came from. A plugin
that uses it keeps it under the LGPL: say so in the plugin's README and
`THIRD-PARTY.md`, and link to the source of the release, as
`docs/release-checklist.md` says for GPL and LGPL code. The rest of the
plugin can stay under its own license, as long as a user could rebuild
the plugin with a changed `nescv.c` (shipping the plugin's source does
that).
