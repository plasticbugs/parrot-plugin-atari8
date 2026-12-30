#!/bin/sh
# test/bench.sh GAME [PASSES] [MHZ] [armcount options]: the plugin's speed
# on the cart's M33 (tools/armcount), playing GAME (an .xex, .atr or .car)
# for PASSES of main.c's loop (default 900, the first 300 not counted) at
# MHZ (150, or 200 for CLOCK 200): the time each pass takes, the Atari's
# frames and the pictures a second, and the emulator's deepest stack.
# SQUEEZE=1: with the picture squeezed (a8view.c). PICTURE=1 or 2: fine, or
# a close-up. TONES=1: the sound as tones. BUSY=us: that much of each pass
# taken, as the FujiNet's work takes it (up to 2000).
# Needs the kit's armcount venv (docs/testing.md): ARM_PY, or
# ~/armcount-venv/bin/python3.
set -e
top=$(cd "$(dirname "$0")/.." && pwd)
game=${1:?usage: test/bench.sh GAME [LISTS] [armcount options]}
lists=${2:-900}
mhz=${3:-150}
[ $# -ge 3 ] && shift 3 || shift $#
py=${ARM_PY:-$HOME/armcount-venv/bin/python3}
tmp=${TMPDIR:-/tmp}/atari8-bench${TAG:-}
mkdir -p "$tmp"
case "$game" in *.a52) is5200=1 ;; *) is5200= ;; esac
cd "$top"
core=vendor/atari800/src
cold= hot=
for f in $core/*.c $core/roms/*.c; do
    case $(basename "$f" .c) in
        pokeysnd|mzpokeysnd|colours|colours_ntsc|colours_pal|colours_external|cfg|rtime) ;;
        antic|cpu) hot="$hot $f" ;;
        *) cold="$cold $f" ;;
    esac
done
# shellcheck disable=SC2086
tools/armcount/build.sh "$tmp/bench.elf" test/bench.c test/fujistub.c src/a8stubs.c src/a8files.c src/a8sound.c src/a8play.c src/a8core.c src/a8roms.c src/a8view.c lib/arcade/arclist.c lib/arcade/arcdac.c src/a8plat.c src/a8pcm.c $cold \
    --hot $hot src/a8video.c lib/nescv/nescv.c -- -w -DHAVE_CONFIG_H -DNESCV_FAST_KEYS -DNESCV_MEMO_BITS=${MEMO:-9} -DNESCV_PCM -DNESCV_BESIDE -DCVF_CTRL2 -DBENCH_MHZ=$mhz ${SQUEEZE:+-DBENCH_SQUEEZE} ${TONES:+-DBENCH_TONES} ${is5200:+-DBENCH_5200} ${BUSY:+-DBENCH_BUSY_US=$BUSY} ${PICTURE:+-DBENCH_PICTURE=$PICTURE} -I$core -Isrc
python3 -c "import struct,os,sys; open(sys.argv[2],'wb').write(struct.pack('<I', os.path.getsize(sys.argv[1]))); open(sys.argv[3],'wb').write(struct.pack('<I', int(sys.argv[4])))" \
    "$game" "$tmp/size" "$tmp/lists" "$lists"
"$py" tools/armcount/armcount.py "$tmp/bench.elf" --lists $((lists + 8)) --from 300 --mhz $mhz \
    --load 0x11000000="$game" --load bench_size="$tmp/size" --load bench_lists="$tmp/lists" --each "$@" > "$tmp/out.txt"
grep -v "^ *list" "$tmp/out.txt" | grep -v "^at " | head -20
# the passes alone, then the report's lists (bench.c)
grep -E "^ *list" "$tmp/out.txt" | awk -v n=$lists -v mhz=$mhz '
    $2 >= 300 && $2 <= n { t += $3; k++; if ($3 > w) w = $3 }
    { c[NR] = $3 } END {
        r = c[NR-6] / 10000
        printf "at %d MHz: passes average %.2f ms, slowest %.2f ms (a TV frame is 16.77 ms)\n", mhz, t / k / mhz / 1000, w / mhz / 1000
        printf "Atari frames %.1f/s, pictures %.1f/s\n", 60 * (c[NR-5] / r) / (c[NR-3] / r), 60 * (c[NR-4] / r) / (c[NR-3] / r)
        printf "emulator stack: about %d bytes\n", c[NR-2] / r
        printf "heap (newlib malloc from _sbrk): %d bytes\n", c[NR-1] / r
        printf "lists with samples that came late: %d\n", c[NR] / r / 100 + 0.5 }'
