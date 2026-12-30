#!/bin/sh
# test/run.sh -- everything about the kit that a Mac can check.
#
#   test/run.sh [example ...]      default: the template's plugin and every example
#
# For each plugin:
#   1. its own main.c is built for the Mac and run against models of the
#      console, the card, the pads and the PSRAM (test/host/host.c), with a
#      script of inputs; what it showed, played, sent and wrote is checked
#   2. the lists it sent the console are played to the SDK's real Z80
#      kernel in headless MAME (tools/mame-replay.sh), and MAME's picture
#      must be the model's, pixel for pixel
# and for the card examples, on FAT16, FAT32 and exFAT images made by
# tools/mkcard.sh (hdiutil on a Mac), macOS's own fsck and a mount afterwards.
# On Linux, with dosfstools and mtools, the FAT16 and FAT32 cards in an MBR
# (the ones tools/new-plugin.py's tests make) work too: fsck.fat checks
# them and mtools reads the save. exFAT and GPT images need a Mac, and are
# skipped elsewhere. NO_HDIUTIL=1 takes the Linux way on a Mac.
#
# Output in $TMPDIR/parrotcart-test (pictures: */screen.png).
# NO_MAME=1 skips step 2. Step 2 needs mame, sjasmplus and the ColecoVision
# BIOS, coleco.zip (MAME's name for it), which the kit doesn't have. Put
# coleco.zip in a folder of your own and name that folder in MAME_ROMPATH:
#   MAME_ROMPATH=$HOME/mame/roms test/run.sh
# or put it where MAME already looks: the rompath in its mame.ini, or with
# no mame.ini, a roms folder in the folder you run this from. Without it,
# step 2 is skipped and the script says why.
# What this can't check is the cart itself: USB, the real card, the PSRAM
# chip, timing on the bus. docs/testing.md has the console test plan.
set -e
kit=$(cd "$(dirname "$0")/.." && pwd)
out=${TMPDIR:-/tmp}/parrotcart-test
mkdir -p "$out"
# a name that isn't a test here would run nothing and pass: say so instead
names=$(sed -n 's/^if wanted \([A-Za-z0-9_-]*\);.*/\1/p' "$0" | sort -u)
for want in "$@"; do
    printf '%s\n' "$names" | grep -qx -- "$want" || {
        echo "test/run.sh: no test called \"$want\". The tests:" $names >&2
        exit 2
    }
done
nl='
'
status=0
have_mame=1
[ -n "$NO_MAME" ] && have_mame=0
command -v mame >/dev/null 2>&1 && command -v sjasmplus >/dev/null 2>&1 || have_mame=0
[ $have_mame = 1 ] || echo "(no MAME step: NO_MAME is set, or mame or sjasmplus isn't installed)"
# is the BIOS where MAME looks? (asked headless, as tools/mame-replay.sh runs MAME)
. "$kit/tools/mame/bios.sh"
if [ $have_mame = 1 ] && ! bios_check; then
    have_mame=0
    echo "(no MAME step, so the lists aren't played to the real kernel:"
    printf '%s\n' "$bios_why" | sed 's/^/  /'
    echo "  docs/testing.md has more.)"
fi

# run NAME DIR [build options] [patterns] -- with PC_* in the environment;
# then the log must match each pattern (grep -E), and must not match a
# pattern that starts with ! ('!psg.* F0': no such line). The build options come
# first, as test/host/build.sh and sim/run.sh take them, for a plugin with
# sources outside DIR: --src PATTERN, --vendor PATTERN (someone else's
# code: no UBSan, no warnings), --include DIR, --define NAME[=V]. (sh keeps
# a function's PC_*=... after it returns: they are cleared, so one run's
# script isn't the next's.)
# A frame plugin whose lists run back to back says so in its CMakeLists.txt
# (parrotcart_frames(TARGET BACK_TO_BACK)), or PC_BACK_TO_BACK=1 here: the
# model and the MAME step then check that the console goes straight from
# one list into the next, instead of failing lists longer than a frame.
run() {
    run_one "$@"
    unset PC_SCRIPT PC_END PC_CARD PC_OPEN PC_ID PC_NO_PSRAM PC_NO_LAUNCH PC_BACK_TO_BACK PC_B2B_T PC_B2B_PSG PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3
}
run_one() {
    name=$1; dir=$2; shift 2
    o=$out/$name
    rm -rf "$o"; mkdir -p "$o"
    printf '%s\n' "$name"
    # the build's options, a line each (so a value keeps its spaces), and no globbing until build.sh
    bopts=
    while [ $# -gt 1 ]; do
        case "$1" in --src|--vendor|--include|--define) bopts="$bopts$1$nl$2$nl"; shift 2 ;; *) break ;; esac
    done
    [ -d "$dir" ] || { echo "  (not here: $dir)"; return 0; }
    set -f; IFS=$nl
    # shellcheck disable=SC2086
    if ! "$kit/test/host/build.sh" "$dir" "$o/run" $bopts 2>"$o/build.log"; then built=0; else built=1; fi
    set +f; IFS=' 	'"$nl"
    if [ $built = 0 ]; then
        echo "  the Mac build FAILED:"; sed 's/^/    /' "$o/build.log" | head -20; status=1
        unset PC_SCRIPT PC_OPEN PC_CARD PC_NO_PSRAM PC_END PC_BACK_TO_BACK PC_B2B_T PC_B2B_PSG PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3; return 0
    fi
    if grep -v '^ld: warning' "$o/build.log" | grep -q 'warning:'; then echo "  FAIL: warnings:"; grep 'warning:' "$o/build.log" | sed 's/^/    /' | head; status=1; fi
    PC_OUT=$o "$o/run" || status=1
    # (sh keeps a function's VAR=value prefixes set after it: not into the next run)
    unset PC_SCRIPT PC_OPEN PC_CARD PC_NO_PSRAM PC_END PC_BACK_TO_BACK PC_B2B_T PC_B2B_PSG PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3
    log_check "$o/log.txt" "$@" || status=1
    python3 -I "$kit/tools/png256.py" check "$o/screen.png" >/dev/null || { echo "  FAIL: screen.png isn't a 256x192 screenshot"; status=1; }
    if [ $have_mame = 1 ]; then
        if "$kit/tools/mame-replay.sh" "$o/lists.bin" "$o" 120 >"$o/mame.log" 2>&1 &&
           python3 -I "$kit/tools/png256.py" same "$o/screen.png" "$o/mame-256x192.png" >>"$o/mame.log" 2>&1; then
            echo "  MAME: the real kernel shows the same picture ($(grep -o '[0-9]* of [0-9]* lists run' "$o/mame.log"))"
            if grep -q 'longer than their TV frame' "$o/mame.log" && ! grep -q 'replay: 0 lists took longer' "$o/mame.log"; then
                echo "  FAIL in MAME: $(grep 'longer than' "$o/mame.log")"; status=1
            fi
            if grep -q 'lists back to back' "$o/mame.log"; then
                if grep -q ' 0 of them followed by a wait' "$o/mame.log"; then
                    echo "  MAME: $(grep -o '[0-9]* lists back to back' "$o/mame.log"), none followed by a wait"
                else echo "  FAIL in MAME: $(grep 'back to back' "$o/mame.log" | sed 's/^replay: //')"; status=1; fi
            fi
        else
            echo "  FAIL in MAME:"; tail -3 "$o/mame.log" | sed 's/^/    /'; status=1
        fi
    fi
}

# log_check LOG PATTERN... -- LOG must match each pattern (grep -E), and
# not one that starts with !; 1 if it doesn't, saying why
log_check() (
    log=$1; shift
    ok=0
    for want in "$@"; do
        [ -n "${A8_SAMPLES:-}" ] && case $want in *psg*) continue ;; esac
        case $want in
        !*) ! grep -Eq -- "${want#!}" "$log" ||
                { echo "  FAIL: $log has: ${want#!}"; grep -E -- "${want#!}" "$log" | head -3 | sed 's/^/    /'; ok=1; } ;;
        *) grep -Eq -- "$want" "$log" || { echo "  FAIL: nothing in $log matches: $want"; ok=1; } ;;
        esac
    done
    exit $ok
)

wanted() { [ -z "$ONLY" ] && return 0; case " $ONLY " in *" $1 "*) return 0 ;; esac; return 1; }
ONLY="$*"

# The card helpers leave the caller's variables alone: each runs in a
# subshell, ( ... ), so the names it uses are its own, and a check that
# fails sets status=1 through its exit code.

# a card image: FILESYSTEM:LAYOUT:NAME -> $out/card-NAME.cdr, from a small
# tree, with more folders and files if asked:
#   card SPEC [/FOLDER ...] [FILE=/PATH ...]
# a FILE=/PATH copies FILE (on this computer) to /PATH on the card, making
# its folders: card "MS-DOS FAT32:MBRSPUD:game" "$out/game.rom=/GAMES/Game one.rom".
# FILESYSTEM and LAYOUT are hdiutil's names; tools/mkcard.sh makes it (a
# plugin's own cards too: it gives the volume a name, which hdiutil needs
# when the folder's name is longer than 11 characters)
card() (
    fsname=${1%%:*}; rest=${1#*:}; layout=${rest%%:*}; cname=${rest#*:}
    shift
    tree=$out/tree
    rm -rf "$tree" "$out/card-$cname.cdr"
    mkdir -p "$tree/NOTES" "$tree/PLUGINS"
    for d in "$@"; do
        case $d in
        *=/*) src=${d%%=/*}; dst=/${d#*=/}     # (first: FILE is often a full path)
            [ -f "$src" ] || { echo "  FAIL: card: no file $src"; exit 1; }
            mkdir -p "$tree$(dirname "$dst")"; cp "$src" "$tree$dst" ;;
        /*) mkdir -p "$tree$d" ;;
        *) echo "  FAIL: card: $d is neither /FOLDER nor FILE=/PATH"; exit 1 ;;
        esac
    done
    printf 'Hello from the card.\nThis is the first file.\n' > "$tree/A first file.txt"
    i=1; : > "$tree/NOTES/Long story.txt"
    while [ $i -le 60 ]; do echo "Line $i of a story long enough to scroll, and to wrap around the screen's 30 columns." >> "$tree/NOTES/Long story.txt"; i=$((i + 1)); done
    case $fsname in "MS-DOS FAT16") fs=fat16 ;; "MS-DOS FAT32") fs=fat32 ;; *) fs=exfat ;; esac
    case $layout in GPT*) lay=gpt ;; *) lay=mbr ;; esac
    "$kit/tools/mkcard.sh" "$tree" "$out/card-$cname.cdr" $fs $lay
)

# hdiutil detach, again with -force if the disk is busy (Spotlight, or
# another test's attach at the same moment)
detach() { hdiutil detach -quiet "$1" 2>/dev/null || { sleep 1; hdiutil detach -quiet -force "$1"; }; }

# without hdiutil (Linux): the first partition's byte offset in an MBR image
part_offset() { python3 -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(512); print(struct.unpack_from("<I", d, 454)[0] * 512 if d[510:512] == b"\x55\xaa" else 0)' "$1"; }
# (NO_HDIUTIL=1: the Linux way on a Mac too, with Homebrew's dosfstools
# and mtools)
have_hdiutil=0
[ -n "${NO_HDIUTIL:-}" ] || ! command -v hdiutil >/dev/null 2>&1 || have_hdiutil=1
# a card spec only a Mac can make (exFAT, or GPT): say so, and skip it
mac_only() {
    [ $have_hdiutil = 0 ] || return 1
    case $1 in ExFAT:*|*:GPT*) echo "  (skipped on this computer: $1 needs a Mac's hdiutil)"; return 0 ;; esac
    return 1
}

# macOS's opinion of an image the plugin wrote to: fsck (card_fsck NAME FS,
# FS as hdiutil names it: "MS-DOS FAT32", ExFAT)
card_fsck() { fsck_card "$@" || status=1; }
fsck_card() (
    cname=$1; fs=$2
    img=$out/card-$cname.cdr
    if [ $have_hdiutil = 0 ]; then
        # (Linux: fsck.fat on a copy of the partition, as it takes no offset)
        case $fs in ExFAT) echo "  FAIL: an exFAT card needs a Mac's hdiutil"; exit 1 ;; esac
        command -v fsck.fat >/dev/null 2>&1 || { echo "  FAIL: no fsck.fat: install dosfstools (and mtools)"; exit 1; }
        off=$(part_offset "$img")
        dd if="$img" of="$out/fsck-$cname.part" bs=512 skip=$((off / 512)) 2>/dev/null
        fsck_ok=1
        fsck.fat -n "$out/fsck-$cname.part" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck.fat"; fsck_ok=0; }
        rm -f "$out/fsck-$cname.part"
        [ $fsck_ok = 1 ] && [ $# = 2 ] && echo "  fsck.fat: clean"
        [ $fsck_ok = 1 ]
        exit
    fi
    dev=$(hdiutil attach -nomount -readonly "$img" | awk '$1 ~ /s[0-9]+$/ {d = $1} END {print d}')
    whole=${dev%s*}
    fsck_ok=1
    case $fs in ExFAT) fsck_exfat -n "$dev" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck_exfat"; fsck_ok=0; } ;;
                *) fsck_msdos -n "$dev" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck_msdos"; fsck_ok=0; } ;; esac
    detach "$whole"
    [ $fsck_ok = 1 ] && [ $# = 2 ] && echo "  macOS: fsck clean"
    [ $fsck_ok = 1 ]
)

# card_fsck, then the save file's bytes: 512 of them, starting with MAGIC,
# a run count at byte 8 (card_check NAME FS RUNS [/PATH/OF.SAV MAGIC]:
# /SDCARD.SAV and PCSAVE1)
card_check() { check_card "$@" || status=1; }
check_card() (
    cname=$1; fs=$2; runs=$3; save=${4:-/SDCARD.SAV}; magic=${5:-PCSAVE1}
    ok=1
    fsck_card "$cname" "$fs" quiet || ok=0
    img=$out/card-$cname.cdr
    mnt=$out/mnt-$cname
    mkdir -p "$mnt"
    if [ $have_hdiutil = 1 ]; then
        hdiutil attach -quiet -readonly -nobrowse -mountpoint "$mnt" "$img"
        file=$mnt$save
    else
        # (Linux: mtools copies the save out, the partition at its byte offset)
        file=$out/save-$cname.bin
        rm -f "$file"
        MTOOLS_SKIP_CHECK=1 mcopy -n -i "$img@@$(part_offset "$img")" "::$save" "$file" 2>/dev/null || true
    fi
    got=$(python3 -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(); print(len(d), d[:len(sys.argv[2])].decode(), struct.unpack_from("<I", d, 8)[0])' "$file" "$magic" 2>&1) || true
    [ $have_hdiutil = 0 ] || detach "$mnt"
    if [ "$got" = "512 $magic $runs" ]; then echo "  $([ $have_hdiutil = 1 ] && echo macOS || echo fsck.fat): fsck clean, $save is 512 bytes, run $runs"
    else echo "  FAIL: $save on the card: $got (wanted run $runs)"; ok=0; fi
    [ $ok = 1 ]
)

# test/b2b, made wrong on purpose: the model must fail it with PATTERN
# (b2b_fails NAME LIST_T BLANK_WRITES PATTERN [K]: K, its sound as 100
# writes of K bytes), and MAME see the gaps
b2b_fails() {
    o=$out/$1
    rm -rf "$o"; mkdir -p "$o"
    printf '%s\n' "$1"
    "$kit/test/host/build.sh" "$kit/test/b2b" "$o/run" 2>"$o/build.log" || { echo "  the Mac build FAILED"; status=1; return 0; }
    if PC_OUT=$o PC_END=500 PC_BACK_TO_BACK=1 PC_B2B_T=$2 PC_B2B_VB=$3 PC_B2B_PSG=${5:-0} "$o/run" >"$o/out.txt"; then
        echo "  FAIL: the model passed it"; status=1
    elif grep -q "$4" "$o/out.txt"; then
        echo "  the model fails it, as it should: $(grep -o "$4" "$o/out.txt" | head -1)"
    else
        echo "  FAIL: the model failed it for something else:"; head -3 "$o/out.txt" | sed 's/^/    /'; status=1
    fi
    if [ $have_mame = 1 ] && [ "$3" = 0 ]; then
        "$kit/tools/mame-replay.sh" "$o/lists.bin" "$o" 60 >"$o/mame.log" 2>&1 || true
        if grep -q ' [1-9][0-9]* of them followed by a wait' "$o/mame.log"; then
            echo "  MAME: $(grep -o '[0-9]* of them followed by a wait' "$o/mame.log")"
        else echo "  FAIL in MAME: no wait seen"; tail -3 "$o/mame.log" | sed 's/^/    /'; status=1; fi
    fi
}

# ---- the plugin in src/ (tools/new-plugin.py rewrites this part) ----
# Each run fails on any rule the models see (test/host/host.c). After a
# run's folder, add what your plugin's log must show, as grep -E patterns:
# its note ('note "Saved"'), PSG bytes ('psg 9F'), MIDI ('midi 90 3C'). A
# pattern that starts with ! must not show ('!psg.* F0').
# card() puts files of yours on a card image too, FILE=/PATH:
#   card "MS-DOS FAT32:MBRSPUD:fat32" "$out/game.rom=/GAMES/GAME.ROM"
# atari800's core, as CMakeLists.txt builds it, for the Mac build: --vendor
# and a file, a line each
a8core() {
    for f in "$kit"/vendor/atari800/src/*.c "$kit"/vendor/atari800/src/roms/*.c; do
        case $(basename "$f" .c) in
            pokeysnd|mzpokeysnd|colours|colours_ntsc|colours_pal|colours_external|cfg|rtime) ;;
            *) printf -- '--vendor\n../%s\n' "${f#"$kit"/}" ;;
        esac
    done
    printf -- '--include\n../vendor/atari800/src\n--define\nHAVE_CONFIG_H\n--define\nNESCV_FAST_KEYS\n--define\nNESCV_MEMO_BITS=9\n--define\nNESCV_PCM\n--define\nNESCV_BESIDE\n'
    printf -- '--define\nFSRO_WSCRATCH\n'
}
a8opts=$(a8core)
# The sound is tones here (src/main.c), for the psg patterns below; atari8-samples unsets it.
# With A8_SAMPLES=1 it's samples in all of them, for the FujiNet's, and log_check skips the psg patterns.
[ -n "${A8_SAMPLES:-}" ] || export A8_TONES=1
# POKEY as samples against lib/pokey, which is MAME's, and the tones' pitches
if wanted atari8-pokey; then
    echo atari8-pokey
    ${CC:-cc} -std=gnu11 -O2 -w -DHAVE_CONFIG_H -I"$kit/vendor/atari800/src" -I"$kit/src" -I"$kit/lib" -I"$kit/sdk/firmware/revc/sdk" \
        "$kit/test/pcm_test.c" "$kit/lib/arcade/arcdac.c" "$kit/lib/arcade/arclist.c" -lm -o "$out/pcm_test" && "$out/pcm_test" || status=1
    ${CC:-cc} -O2 -Wall -Wextra -I"$kit/lib" -I"$kit/src" "$kit/test/tones_test.c" -lm -o "$out/tones_test" && "$out/tones_test" || status=1
fi
# Started from the Plugins page: Altirra BASIC, with no card
if wanted atari8; then
    # shellcheck disable=SC2086
    PC_END=3000 PC_SCRIPT="500:joy=up+fire 900:joy= 1200:key=5 1500:key= 2000:joy=fire2 2300:joy=" \
        run atari8 "$kit/src" $a8opts 'note "Atari BASIC XL' '!crashed|Won.t|Can.t' 'back to the menu'
fi
# BASIC from a USB keyboard: SO.0,121,10,8 (SOUND 0,121,10,8) is middle C
# at volume 8 (psg 8B 1A 92). A pad is plugged in and out at the end.
if wanted atari8-usb; then
    k=2000 s=
    for u in 16 12 37 27 36 1E 1F 1E 36 1E 27 36 25 28; do s="$s $k:keydown=$u $((k + 60)):keyup=$u"; k=$((k + 150)); done
    # shellcheck disable=SC2086
    PC_END=5000 PC_SCRIPT="$s 4500:pad=south+plus 4700:pad=off" \
        run atari8-usb "$kit/src" $a8opts 'usb: the port is a host' 'psg 8B 1A 92' 'back to the menu'
fi
# A program opened from the card (test/a8test.py): its tone (psg 80 10), a higher one (82 08)
# with START (keypad 1), none with fire; its red screen, blue with the stick
if wanted atari8-open; then
    python3 -I "$kit/test/a8test.py" "$out/a8test.xex"
    card "MS-DOS FAT32:MBRSPUD:fat32" "$out/a8test.xex=/ATARI8/TEST.XEX"
    # shellcheck disable=SC2086
    PC_CARD=$out/card-fat32.cdr PC_OPEN="/ATARI8/TEST.XEX" PC_END=4000 \
        PC_SCRIPT="1500:key=1 1900:key= 2500:joy=fire 2900:joy= 3300:joy=right" \
        run atari8-open "$kit/src" $a8opts 'note "TEST.XEX XL 60/s' 'psg 80 10 91' 'psg 82 08 91' '^ *2[5-8][0-9]{2} psg 81 00 9F' 'back to the menu'
fi
# A 5200 cartridge (test/a5200test.py) that plays what it reads from controller 1: POT0
# and POT1 as tones on PSG voices 0 and 1 (83 19: 114, the centre), the keypad's key on
# voice 2. The stick at rest; pot common off while fire is held (82 32: 228); the stick
# left (89 01: 6); a USB pad's left stick part of the way left (63) and at rest a little
# off centre (114). When pot common comes back on, the stick at rest is swept: left,
# right, up, down, two frames each (89 01, 86 30, A9 01, A6 30), but not while the
# pad's stick is held part left (the pad's fire button turns pot common off and on).
# Then # and * tapped (CE 0E #, CC 0F *) and held (CB 13 START, CF 11 PAUSE), the
# pad's L R ZL ZR and top button (* # 1 2 3), and both fire buttons with *, the menu,
# which sends the game neither fire nor *.
if wanted atari8-5200; then
    python3 -I "$kit/test/a5200test.py" "$out/a5200test.a52"
    card "MS-DOS FAT32:MBRSPUD:fat32" "$out/a5200test.a52=/ATARI8/TEST.A52"
    # shellcheck disable=SC2086
    PC_CARD=$out/card-fat32.cdr PC_OPEN="/ATARI8/TEST.A52" PC_END=11000 \
        PC_SCRIPT="1500:joy=fire 1800:joy= 2000:joy=left 2300:joy= 2400:pad= 2500:lstick=-1000,0 \
2600:pad=south 2650:pad= 2800:lstick=150,-200 3000:key=# 3100:key= 3400:key=# 4200:key= 4500:key=* 4600:key= 4900:key=* \
5700:key= 6000:pad=l 6200:pad=r 6400:pad=zl 6600:pad=zr 6800:pad=north 7000:pad= \
7500:joy=fire+fire2 7500:key=*" \
        run atari8-5200 "$kit/src" $a8opts 'note "TEST.A52 5200 60/s' \
        '^ *1[0-4][0-9]{2} psg 83 19 92 A3 19 B2 C1 00' '^ *1[5-7][0-9]{2} psg 82 32 92 A2 32 B2' \
        '^ *2[0-2][0-9]{2} psg 89 01 92 A3 19 B2' '^ *2[5-7][0-9]{2} psg 80 0E 92 A3 19 B2' \
        '^ *2[89][0-9]{2} psg 83 19 92 A3 19 B2' \
        '^ *18[0-9]{2} psg 89 01 92 A3 19 B2' '^ *1[89][0-9]{2} psg 86 30 92 A3 19 B2' \
        '^ *19[0-9]{2} psg 83 19 92 A9 01 B2' '^ *19[0-9]{2} psg 83 19 92 A6 30 B2' \
        '^ *26[0-4][0-9] psg 82 32' '^ *27[0-9]{2} psg 80 0E' '!^ *2[67][0-9]{2} psg (86 30|.* A9 01|.* A6 30)' \
        '^ *3[12][0-9]{2} psg .* CE 0E' '!^ *3[0-3][0-9]{2} psg .* CB 13' \
        '^ *(39|4[01])[0-9]{2} psg .* CB 13' '!^ *(3[5-9]|4[0-4])[0-9]{2} psg .* CE 0E' \
        '^ *4[67][0-9]{2} psg .* CC 0F' '!^ *4[5-8][0-9]{2} psg .* CF 11' \
        '^ *5[4-6][0-9]{2} psg .* CF 11' '!^ *(49|5[0-7])[0-9]{2} psg .* CC 0F' \
        '^ *6[01][0-9]{2} psg .* CC 0F' '^ *6[23][0-9]{2} psg .* CE 0E' '^ *6[45][0-9]{2} psg .* C0 15' \
        '^ *6[67][0-9]{2} psg .* C9 14' '^ *6[89][0-9]{2} psg .* C2 14' \
        '!^ *(7[5-9]|8[0-9]|9[0-9])[0-9]{2} psg (82 32|.* (CC 0F|CF 11))' \
        'the controllers: back to the menu'
fi
# The view's keys on the same cartridge: keypad 5 is CD 12, but not with both fire buttons
# held (the picture squeezed), nor is a fire button (82 32) till all of them are let go
if wanted atari8-view; then
    python3 -I "$kit/test/a5200test.py" "$out/a5200test.a52"
    card "MS-DOS FAT32:MBRSPUD:fat32" "$out/a5200test.a52=/ATARI8/TEST.A52"
    # shellcheck disable=SC2086
    PC_CARD=$out/card-fat32.cdr PC_OPEN="/ATARI8/TEST.A52" PC_END=8000 \
        PC_SCRIPT="6000:joy=fire+fire2 6200:key=5 6400:key= 6600:joy=fire 6800:joy= 7000:key=5 7200:key=" \
        run atari8-view "$kit/src" $a8opts '!^ *6[0-9]{3} psg .* CD 12' '^ *60[0-9]{2} psg 82 32' \
        '!^ *6[3-9][0-9]{2} psg 82 32' '^ *7[01][0-9]{2} psg .* CD 12' 'back to the menu'
fi
# ---- the FujiNet (src/a8fuji.c) ----
# card_file CARD /PATH: the file's bytes on the card image, on stdout (a Mac:
# hdiutil; elsewhere mtools), or nothing if it isn't there
card_file() (
    img=$out/card-$1.cdr
    if [ $have_hdiutil = 1 ]; then
        mnt=$out/mnt-$1
        mkdir -p "$mnt"
        hdiutil attach -quiet -readonly -nobrowse -mountpoint "$mnt" "$img"
        cat "$mnt$2" 2>/dev/null || true
        detach "$mnt"
    else
        MTOOLS_SKIP_CHECK=1 mtype -i "$img@@$(part_offset "$img")" "::$2" 2>/dev/null || true
    fi
)
# Its sound as samples, from the start (no choice on the card), in lists back to back
if wanted atari8-samples; then
    python3 -I "$kit/test/a8test.py" "$out/a8test.xex"
    card "MS-DOS FAT32:MBRSPUD:fat32" "$out/a8test.xex=/ATARI8/TEST.XEX"
    unset A8_TONES
    # shellcheck disable=SC2086
    PC_CARD=$out/card-fat32.cdr PC_OPEN="/ATARI8/TEST.XEX" PC_END=4000 PC_BACK_TO_BACK=1 \
        PC_SCRIPT="1500:key=1 1900:key= 2500:joy=fire 2900:joy= 3300:joy=right" \
        run atari8-samples "$kit/src" $a8opts 'note "TEST.XEX XL (59|60|61)/s .*p S"' '!crashed' 'back to the menu'
    export A8_TONES=1
fi
# The game's choices: both fires with 7 (tones) and with 4 twice (the usual picture for good).
# They're in /ATARI8/SETTINGS.SAV, and the next start has them.
if wanted atari8-settings; then
    python3 -I "$kit/test/a8test.py" "$out/a8test.xex"
    card "MS-DOS FAT32:MBRSPUD:fat32" "$out/a8test.xex=/ATARI8/TEST.XEX"
    unset A8_TONES
    # shellcheck disable=SC2086
    PC_CARD=$out/card-fat32.cdr PC_OPEN="/ATARI8/TEST.XEX" PC_END=7000 PC_BACK_TO_BACK=1 \
        PC_SCRIPT="1500:joy=fire+fire2 1700:key=7 1900:key= 2100:joy= 3500:joy=fire+fire2 3700:key=4 3900:key= 4100:joy=" \
        run atari8-settings "$kit/src" $a8opts 'note "TEST.XEX XL [0-9]*/s [0-9]*p S"' 'note "TEST.XEX XL [0-9]*/s [0-9]*p"' 'back to the menu'
    card_file fat32 /ATARI8/SETTINGS.SAV > "$out/settings.sav"
    python3 -I -c '
import struct, sys
d = open(sys.argv[1], "rb").read()
sets = [struct.unpack_from("<Q", d, s + 16)[0] & 7 for s in range(0, len(d), 512) if d[s:s + 8] == b"A8SETS01"]
if len(d) != 8192 or 5 not in sets: sys.exit("  FAIL: SETTINGS.SAV: %d bytes, choices %s" % (len(d), sets))
print("  SETTINGS.SAV has the choices")' "$out/settings.sav" || status=1
    # shellcheck disable=SC2086
    PC_CARD=$out/card-fat32.cdr PC_OPEN="/ATARI8/TEST.XEX" PC_END=3000 \
        run atari8-settings2 "$kit/src" $a8opts 'note "TEST.XEX XL' '!p S"' 'psg 80 10 91' 'back to the menu'
    export A8_TONES=1
fi
# The FujiNet's network on this computer: the Wi-Fi adapter's model
# (test/wifi, its network ParrotNet saved, so it joins at once), with a TCP
# echo server and a TNFS server (test/wifi/tnfsserv.py, serving
# $out/fn-tnfs) on 127.0.0.1, the only address the model's FujiNet reaches.
# fuji_net_start sets fn_echo and fn_tnfs (their ports) and PC_NET;
# fuji_net_stop stops them all. Without the model: fn_model is empty.
# fn_opts: more of the model's options (--allow HOST, --act-as 0.2.1);
# fn_tnfs_opts: the TNFS server's (--plain).
fuji_net_start() {
    fn_model=$("$kit/test/wifi/build.sh" "$out/wifi-model/parrotwifi-model" 2>/dev/null) || fn_model=
    [ -n "$fn_model" ] || return 0
    rm -f "$out/fn-echo-port" "$out/fn-tnfs-port"
    python3 -I -c '
import socketserver, sys
class Echo(socketserver.BaseRequestHandler):
    def handle(self):
        while True:
            d = self.request.recv(4096)
            if not d:
                return
            self.request.sendall(d)
s = socketserver.ThreadingTCPServer(("127.0.0.1", 0), Echo)
open(sys.argv[1], "w").write(str(s.server_address[1]))
s.serve_forever()' "$out/fn-echo-port" &
    fn_echo_pid=$!
    # shellcheck disable=SC2086
    python3 -I "$kit/test/wifi/tnfsserv.py" ${fn_tnfs_opts:-} "$out/fn-tnfs" "$out/fn-tnfs-port" &
    fn_tnfs_pid=$!
    # a time server (SNTP) on 127.0.0.1 whose time is test/fujitest.py's NTP_TIME
    rm -f "$out/fn-ntp-port"
    python3 -I -c '
import calendar, socket, struct, sys
sys.path.insert(0, sys.argv[2])
from fujitest import NTP_TIME
t = calendar.timegm(NTP_TIME + (0, 0, 0)) + 2208988800
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.bind(("127.0.0.1", 0))
open(sys.argv[1], "w").write(str(s.getsockname()[1]))
while True:
    d, a = s.recvfrom(512)
    if len(d) >= 48 and d[0] & 7 == 3:
        s.sendto(bytes([0x24, 2, 6, 0xEC]) + bytes(8) + b"PRRT" + struct.pack(">II", t, 0) + d[40:48]
                 + struct.pack(">IIII", t, 0, t, 0), a)' "$out/fn-ntp-port" "$kit/test" &
    fn_ntp_pid=$!
    i=0; while { [ ! -s "$out/fn-echo-port" ] || [ ! -s "$out/fn-tnfs-port" ] || [ ! -s "$out/fn-ntp-port" ]; } && [ $i -lt 100 ]; do i=$((i + 1)); sleep 0.1; done
    fn_echo=$(cat "$out/fn-echo-port") fn_tnfs=$(cat "$out/fn-tnfs-port") fn_ntp=$(cat "$out/fn-ntp-port")
    # the saved network (test/wifi/model/core/pw_creds.h): ParrotNet, parrot123
    python3 -I -c '
import sys
ssid, pw = b"ParrotNet", b"parrot123"
r = b"PWCR" + bytes([1, len(ssid)]) + ssid.ljust(32, b"\0") + bytes([len(pw)]) + pw.ljust(64, b"\0")
c = 0xFFFF
for b in r:
    c ^= b << 8
    for _ in range(8):
        c = ((c << 1) ^ 0x1021) & 0xFFFF if c & 0x8000 else (c << 1) & 0xFFFF
open(sys.argv[1], "wb").write(r + bytes([c & 255, c >> 8]))' "$out/fn-creds"
    fn_here=$(pwd)
    cd "$out"                   # (a socket's path must be short: fn.sock here)
    rm -f fn.sock
    # shellcheck disable=SC2086
    "$fn_model" --socket fn.sock --join-ms 30 --creds fn-creds --log fn-model.log ${fn_opts:-} >/dev/null 2>&1 &
    fn_model_pid=$!
    i=0; while [ ! -S fn.sock ] && [ $i -lt 100 ]; do i=$((i + 1)); sleep 0.05; done
    export PC_NET=fn.sock
}
fuji_net_stop() {
    unset PC_NET
    [ -n "$fn_model" ] || return 0
    kill "$fn_model_pid" "$fn_echo_pid" "$fn_tnfs_pid" "$fn_ntp_pid" 2>/dev/null || true
    wait "$fn_model_pid" "$fn_echo_pid" "$fn_tnfs_pid" "$fn_ntp_pid" 2>/dev/null || true
    cd "$fn_here"
}
# test/fujitest.py's program, opened from the card, on the network above:
# an app key written and read back, N1: opened to the echo server, written
# and read back, a command the FujiNet doesn't know, NAKed, and the clock,
# from the time server above in fnconfig.ini's zone and in one the program
# sets. All right:
# its tone of AUDF 36 (psg 82 08). The key is then in
# /FujiNet/Settings/12340102.key, and the plugin has made the FujiNet entry
# in /ATARI8 (CONFIG is on the card). nopatch: through the serial port,
# with no SIO patch.
fuji_keys() {   # fuji_keys NAME [nopatch]
    name=$1
    mkdir -p "$out/fn-tnfs"
    fuji_net_start
    if [ -z "$fn_model" ]; then
        echo "$name"; echo "  FAIL: test/wifi/build.sh didn't build the adapter's model"; status=1; return
    fi
    NTP_PORT=$fn_ntp python3 -I "$kit/test/fujitest.py" "$out/fuji" "$fn_echo"
    printf 'CONFIG stand-in\n' > "$out/fuji/autorun.atr"
    card "MS-DOS FAT32:MBRSPUD:$name" "$out/fuji/fujitest.xex=/ATARI8/FUJITEST.XEX" \
        "$out/fuji/autorun.atr=/FujiNet/Atari 800/autorun.atr" "$out/fuji/fnconfig.ini=/FujiNet/Settings/fnconfig.ini"
    [ "${2:-}" = nopatch ] && export A8_NOPATCH=1
    # shellcheck disable=SC2086
    PC_CARD=$out/card-$name.cdr PC_OPEN="/ATARI8/FUJITEST.XEX" PC_END=6000 PC_SCRIPT="5500:snap=done" \
        run "$name" "$kit/src" $a8opts 'note "FUJITEST.XEX XL 60/s' 'psg 82 08 91' '!crashed|Won.t|Can.t' 'back to the menu'
    unset A8_NOPATCH
    fuji_net_stop
    key=$(card_file "$name" /FujiNet/Settings/12340102.key)
    if [ "$key" = "HELLO PARROT" ]; then echo "  the app key on the card: $key"
    else echo "  FAIL: the app key on the card: \"$key\""; status=1; fi
    if [ -n "$(card_file "$name" "/ATARI8/(FujiNet).fuji")" ]; then echo "  the FujiNet entry is on the card"
    else echo "  FAIL: no /ATARI8/(FujiNet).fuji"; status=1; fi
    fsck_card "$name" "MS-DOS FAT32" quiet || status=1
}
if wanted atari8-fujinet; then fuji_keys atari8-fujinet; fi
# FujiNet's CONFIG (A8_FUJINET_CONFIG=its autorun.atr, from FujiNet's
# firmware, data/fs/atari/; not in this repo), started from the FujiNet
# entry, with no adapter: the Wi-Fi off (GET_WIFI_ENABLED 0) once the USB
# port has had a while to find one; its host and disk slot screens, then
# host 1 (SD, the card): the folder ATARI8, test/fujitest.py's disk mounted
# in D1 to read, and the Atari booted from it (!): its green screen and
# tone (AUDF 54).
if wanted atari8-fujinet-config; then
    if [ -z "${A8_FUJINET_CONFIG:-}" ] || [ ! -f "$A8_FUJINET_CONFIG" ]; then
        echo "atari8-fujinet-config"; echo "  (skipped: A8_FUJINET_CONFIG names no file: FujiNet's CONFIG, autorun.atr)"
    else
        python3 -I "$kit/test/fujitest.py" "$out/fuji"
        printf 'FujiNet\r\n' > "$out/fuji/entry"
        card "MS-DOS FAT32:MBRSPUD:fujiconfig" "$out/fuji/fntest.atr=/ATARI8/FNTEST.ATR" \
            "$A8_FUJINET_CONFIG=/FujiNet/Atari 800/autorun.atr" "$out/fuji/entry=/ATARI8/(FujiNet).fuji"
        # keys (USB HID): 2B TAB, 28 RETURN, 51 down, 1E 1, 29 ESC, 3B F2 (OPTION)
        k() { printf '%s:keydown=%s %s:keyup=%s ' "$1" "$2" $(($1 + 60)) "$2"; }
        sc="6000:snap=hosts $(k 6500 2B)7200:snap=devices $(k 7500 2B)$(k 8000 28)9500:snap=files $(k 10000 28)"
        sc="${sc}11500:snap=atari8 $(k 12000 51)$(k 12500 28)13500:snap=slot $(k 14000 1E)$(k 14500 28)$(k 15000 28)"
        sc="${sc}$(k 16000 29)17000:snap=mounted 17500:keydown=3B 17800:keyup=3B 20500:snap=booted"
        # shellcheck disable=SC2086
        A8_FUJILOG=1 PC_CARD=$out/card-fujiconfig.cdr PC_OPEN="/ATARI8/(FujiNet).fuji" PC_END=22000 PC_SCRIPT="$sc" \
            run atari8-fujinet-config "$kit/src" $a8opts 'note "FujiNet XL 60/s' '!crashed|Won.t|Can.t' \
            '!^ *(1[0-6]|[0-9])[0-9]{3} psg 81 0C 91' '^ *2[01][0-9]{3} psg 81 0C 91' 'back to the menu' \
            2>"$out/atari8-fujinet-config.trace"
        unset A8_FUJILOG
        log_check "$out/atari8-fujinet-config.trace" '^ *[1-4][0-9]{3} wifi enabled: 0, no adapter' || status=1
        ini=$(card_file fujiconfig /FujiNet/Settings/fnconfig.ini)
        if printf '%s\n' "$ini" | grep -q '^path=/ATARI8/FNTEST.ATR$'; then echo "  fnconfig.ini on the card: slot 1 is /ATARI8/FNTEST.ATR"
        else echo "  FAIL: fnconfig.ini on the card has no path=/ATARI8/FNTEST.ATR"; status=1; fi
        fsck_card fujiconfig "MS-DOS FAT32" quiet || status=1
        # again with the Wi-Fi adapter's model online: CONFIG's adapter
        # page (C), with its network, address and the adapter's version
        mkdir -p "$out/fn-tnfs"
        fuji_net_start
        if [ -n "$fn_model" ]; then
            card "MS-DOS FAT32:MBRSPUD:fujiconfignet" "$A8_FUJINET_CONFIG=/FujiNet/Atari 800/autorun.atr" \
                "$out/fuji/entry=/ATARI8/(FujiNet).fuji"
            # shellcheck disable=SC2086
            PC_CARD=$out/card-fujiconfignet.cdr PC_OPEN="/ATARI8/(FujiNet).fuji" PC_END=9000 \
                PC_SCRIPT="5000:snap=hosts $(k 5500 06)7500:snap=adapter" \
                run atari8-fujinet-config-net "$kit/src" $a8opts 'note "FujiNet XL 60/s' '!crashed|Won.t|Can.t' 'back to the menu'
        fi
        fuji_net_stop
    fi
fi
if wanted atari8-fujinet-serial; then fuji_keys atari8-fujinet-serial nopatch; fi
# FujiNet's netstream (FUJI $F0): test/fujitest.py's stream program, on the
# network above: a stream to the echo server with "REGISTER", the motor
# line on, its text out of the serial port and back in after "REGISTER",
# the motor off and "STOP"; on again, and a command with the motor on,
# which ends it (nothing comes back after); then a port where nothing
# listens, an error (144). All right: psg 82 08. Through the SIO patch, and
# through the serial port (nopatch).
fuji_stream() {     # fuji_stream NAME [nopatch]
    mkdir -p "$out/fn-tnfs"
    fuji_net_start
    if [ -z "$fn_model" ]; then
        echo "$1"; echo "  FAIL: test/wifi/build.sh didn't build the adapter's model"; status=1; return
    fi
    python3 -I "$kit/test/fujitest.py" "$out/fuji" "$fn_echo"
    card "MS-DOS FAT32:MBRSPUD:$1" "$out/fuji/stream.xex=/ATARI8/STREAM.XEX"
    [ "${2:-}" = nopatch ] && export A8_NOPATCH=1
    # shellcheck disable=SC2086
    A8_FUJILOG=1 PC_CARD=$out/card-$1.cdr PC_OPEN="/ATARI8/STREAM.XEX" PC_END=8000 \
        run "$1" "$kit/src" $a8opts 'note "STREAM.XEX XL 60/s' 'psg 82 08 91' '!crashed|Won.t|Can.t' 'back to the menu' \
        2>"$out/$1.trace"
    unset A8_FUJILOG A8_NOPATCH
    fuji_net_stop
    log_check "$out/$1.trace" 'stream on: N:TCP://127.0.0.1:[0-9]+/, N8:' 'fuji 70 F0 00 00: C' \
        'stream: a command frame with the motor on' 'fuji 70 F0 00 01: E' || status=1
    grep -h 'stream off' "$out/$1.trace" | head -2 | sed 's/^ */  /'
}
if wanted atari8-fujinet-stream; then fuji_stream atari8-fujinet-stream; fi
if wanted atari8-fujinet-stream-serial; then fuji_stream atari8-fujinet-stream-serial nopatch; fi
# FujiNet's FujiBlast (A8_FUJIBLAST=its Atari disk, fujiblst.atr; not in
# this repo) against test/fujiblast.py, a stand-in server on 127.0.0.1, its
# app keys as FujiNet's lobby leaves them (the name, and the server
# tcp://127.0.0.1:PORT/?table=blast4). Fire on its title: the room, over
# the netstream. The stand-in must get HELLO and the game's credits (it
# took the room's state), and its pings; Esc leaves the room for the list
# of rooms, the stream stopped and started again.
if wanted atari8-fujinet-blast; then
    if [ -z "${A8_FUJIBLAST:-}" ] || [ ! -f "$A8_FUJIBLAST" ]; then
        echo "atari8-fujinet-blast"; echo "  (skipped: A8_FUJIBLAST names no file: FujiBlast's fujiblst.atr)"
    else
        mkdir -p "$out/fn-tnfs"
        fuji_net_start
        rm -f "$out/fb-port" "$out/fujiblast.log"
        fb_port=$(python3 -I -c 'import socket; s = socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1])')
        python3 -I "$kit/test/fujiblast.py" "$fb_port" "$out/fujiblast.log" &
        fb_pid=$!
        printf 'PARROT' > "$out/fuji-name.key"
        printf 'tcp://127.0.0.1:%s/?table=blast4' "$fb_port" > "$out/fuji-blast.key"
        card "MS-DOS FAT32:MBRSPUD:fujiblast" "$A8_FUJIBLAST=/ATARI8/FUJIBLST.ATR" \
            "$out/fuji-name.key=/FujiNet/Settings/00010100.key" "$out/fuji-blast.key=/FujiNet/Settings/00010110.key"
        # shellcheck disable=SC2086
        A8_FUJILOG=1 PC_CARD=$out/card-fujiblast.cdr PC_OPEN="/ATARI8/FUJIBLST.ATR" PC_END=26000 \
            PC_SCRIPT="5000:snap=title 6000:joy=fire 6300:joy= 20000:snap=room 21000:keydown=29 21100:keyup=29 25500:snap=rooms" \
            run atari8-fujinet-blast "$kit/src" $a8opts 'note "FUJIBLST.ATR XL 60/s' '!crashed|Won.t|Can.t' 'back to the menu' \
            2>"$out/atari8-fujinet-blast.trace"
        unset A8_FUJILOG
        kill "$fb_pid" 2>/dev/null || true; wait "$fb_pid" 2>/dev/null || true
        fuji_net_stop
        log_check "$out/atari8-fujinet-blast.trace" 'stream on: N:TCP://127.0.0.1:[0-9]+/' '!stream .*: can' || status=1
        log_check "$out/fujiblast.log" 'HELLO version 1 table blast4 name PARROT' 'sent the state' 'credit' 'ping' \
            'tables listed' || status=1
        echo "  the stand-in: $(grep -c credit "$out/fujiblast.log") credits, $(grep -c ping "$out/fujiblast.log") pings"
    fi
fi
# A disk from a server: test/fujitest.py's host program sets host slot 2
# to the TNFS server above, puts its /ATARI/FNTEST.ATR in D2, mounts it,
# reads its first sector and D2's slot back, and lists /ATARI/ (the folder
# GAMES/, then FNTEST.ATR; .hidden left out), twice, the second time from
# the listing the FujiNet kept (psg 82 08: all right). The
# disk is then kept on the card, in /FujiNet/Atari 800/127.0.0.1_PORT/ATARI/
# (the host's colon as _). Then the same card with no adapter: a note, and
# the kept copy mounted and listed.
fuji_host_files() {
    rm -rf "$out/fn-tnfs"; mkdir -p "$out/fn-tnfs/ATARI/GAMES"
    python3 -I "$kit/test/fujitest.py" "$out/fuji"
    cp "$out/fuji/fntest.atr" "$out/fn-tnfs/ATARI/FNTEST.ATR"
    printf 'not listed\n' > "$out/fn-tnfs/ATARI/.hidden"
}
# fuji_host NAME CARD PROGRAM: the host program PROGRAM (hosttest, hostold)
# on a card of its own, card-CARD.cdr, with the model and the server as
# fuji_net_start has them
fuji_host() {
    rm -f "$out/fn-model.log"
    fuji_net_start
    if [ -z "$fn_model" ]; then
        echo "$1"; echo "  FAIL: test/wifi/build.sh didn't build the adapter's model"; status=1; return 1
    fi
    python3 -I "$kit/test/fujitest.py" "$out/fuji" 0 "127.0.0.1:$fn_tnfs"
    up=$(printf '%s' "$3" | tr '[:lower:]' '[:upper:]')
    card "MS-DOS FAT32:MBRSPUD:$2" "$out/fuji/$3.xex=/ATARI8/$up.XEX" "$out/fuji/hostoff.xex=/ATARI8/HOSTOFF.XEX"
    # shellcheck disable=SC2086
    PC_CARD=$out/card-$2.cdr PC_OPEN="/ATARI8/$up.XEX" PC_END=6000 \
        run "$1" "$kit/src" $a8opts "note \"$up.XEX XL 60/s" 'psg 82 08 91' '!crashed|Won.t|Can.t' 'back to the menu'
    fuji_net_stop
    kept="/FujiNet/Atari 800/127.0.0.1_$fn_tnfs/ATARI/FNTEST.ATR"
    if card_file "$2" "$kept" | cmp -s - "$out/fuji/fntest.atr"; then
        echo "  the server's disk is kept on the card"
    else echo "  FAIL: $kept isn't the server's disk"; status=1; fi
    fsck_card "$2" "MS-DOS FAT32" quiet || status=1
}
if wanted atari8-fujinet-host; then
    fuji_host_files
    if fuji_host atari8-fujinet-host fujihost hosttest; then
        log_check "$out/fn-model.log" 'tnfs dir: OPENDIRX, 1 folders of 2' || status=1
        n=$(grep -c 'tnfs dir: OPENDIRX' "$out/fn-model.log")
        if [ "$n" = 1 ]; then echo "  /ATARI/ listed once, and kept when opened again"
        else echo "  FAIL: /ATARI/ listed $n times"; status=1; fi
        # the same card, and no adapter: the kept copy
        cp "$out/card-fujihost.cdr" "$out/card-fujioffline.cdr"
        # shellcheck disable=SC2086
        PC_CARD=$out/card-fujioffline.cdr PC_OPEN="/ATARI8/HOSTOFF.XEX" PC_END=4000 \
            run atari8-fujinet-offline "$kit/src" $a8opts 'note "HOSTOFF.XEX XL 60/s' 'psg 82 08 91' '!crashed|Won.t|Can.t' 'back to the menu'
    fi
fi
# CONFIG and the adapter's Wi-Fi (A8_FUJINET_CONFIG, as for atari8-fujinet-config). CONFIG asks
# if the Wi-Fi is on once, as it starts (GET_WIFI_ENABLED), and after a 0
# never opens a server. The answer waits for an adapter that's coming, and
# for one that's joining its network: an adapter plugged in 3 s after the
# start (net=on), and one whose join takes 4 s (PC_REALTIME: the console's
# clock no faster than this computer's). Each time CONFIG's host 2, the
# TNFS server above, opens on Return (the model lists its folder).
if wanted atari8-fujinet-wifi; then
    if [ -z "${A8_FUJINET_CONFIG:-}" ] || [ ! -f "$A8_FUJINET_CONFIG" ]; then
        echo "atari8-fujinet-wifi"; echo "  (skipped: A8_FUJINET_CONFIG names no file: FujiNet's CONFIG, autorun.atr)"
    else
        fuji_host_files
        printf 'FujiNet\r\n' > "$out/fuji/entry"
        k() { printf '%s:keydown=%s %s:keyup=%s ' "$1" "$2" $(($1 + 60)) "$2"; }
        fuji_wifi() {   # fuji_wifi NAME SCRIPT: host 2 opened (51 down, 28 RETURN)
            rm -f "$out/fn-model.log"
            fuji_net_start
            if [ -z "$fn_model" ]; then
                echo "$1"; echo "  FAIL: test/wifi/build.sh didn't build the adapter's model"; status=1; return
            fi
            printf '[Host1]\nname=SD\n[Host2]\nname=127.0.0.1:%s\n' "$fn_tnfs" > "$out/fuji/wifi.ini"
            card "MS-DOS FAT32:MBRSPUD:$1" "$A8_FUJINET_CONFIG=/FujiNet/Atari 800/autorun.atr" \
                "$out/fuji/entry=/ATARI8/(FujiNet).fuji" "$out/fuji/wifi.ini=/FujiNet/Settings/fnconfig.ini"
            # shellcheck disable=SC2086
            A8_FUJILOG=1 PC_CARD=$out/card-$1.cdr PC_OPEN="/ATARI8/(FujiNet).fuji" PC_END=12000 \
                PC_SCRIPT="$2 7000:snap=hosts $(k 7500 51)$(k 8000 28)11000:snap=server" \
                run "$1" "$kit/src" $a8opts 'note "FujiNet XL 60/s' '!crashed|Won.t|Can.t' 'back to the menu' 2>"$out/$1.trace"
            unset A8_FUJILOG
            fuji_net_stop
            log_check "$out/$1.trace" 'wifi enabled: 1' 'fuji 70 FA 00 00: C' 'fuji 70 F7 01 00: C' || status=1
            log_check "$out/fn-model.log" 'tnfs dir: OPENDIRX' || status=1
            grep -h 'wifi enabled' "$out/$1.trace" | sed 's/^ */  /'
        }
        fuji_wifi atari8-fujinet-wifi-plug "0:net=off 3000:net=on"
        fn_opts="--join-ms 4000"; export PC_REALTIME=1
        fuji_wifi atari8-fujinet-wifi-join ""
        unset fn_opts PC_REALTIME
    fi
fi
# The same with an older server, without OPENDIRX (the adapter lists it
# the plain way, in the server's own order: the FujiNet sorts it)
if wanted atari8-fujinet-plain; then
    fuji_host_files
    fn_tnfs_opts=--plain
    fuji_host atari8-fujinet-plain fujiplain hosttest && { log_check "$out/fn-model.log" 'tnfs dir: no OPENDIRX, the plain way' || status=1; }
    fn_tnfs_opts=
fi
# And with an adapter that can't list a folder (Parrot Wi-Fi 0.2.1): the
# note "(update Parrot Wi-Fi to list)", then the copy kept on the card
if wanted atari8-fujinet-old; then
    fuji_host_files
    fn_opts="--act-as 0.2.1"
    fuji_host atari8-fujinet-old fujiold hostold && { log_check "$out/fn-model.log" '!tnfs dir' || status=1; }
    fn_opts=
fi
# FujiNet's lobby starting a game, on this computer's network. fujitest.py's
# mount.xex does what the lobby's mount() does: host and device slots, the
# disk's path, MOUNT_IMAGE, the game's app key, each with the lobby's DTIM
# of 15. Then it reads D1's first sector, plays its tone (AUDF 36, psg 82
# 08) and starts the Atari again (cold), which boots the disk: the disk's
# tone (AUDF 54, psg 81 0C). A failed step plays 100 + 8 * its number; the
# mount's is AUDF 156 (psg 86 22). The disk is fujitest.py's, 92,176 bytes
# (FujiBlast's size), at /fujiblast/atari/fujiblst.atr on the TNFS server.
# Every way the mount can stall must end in an answer before the Atari's
# own timeout (DTIM): the trace (A8_FUJILOG) must never say the Atari's own
# timeout came.
#   the loop: a few runs on a poor network (loss, latency, a slow line, and
#     a pass with no time to spare, A8_NOSPARE=1, as when the picture or the
#     network takes each pass's whole frame), each of which must start the
#     game. A8_FUJINET_LOOP=N runs N more, both SIO paths, slower networks
#     too: each must start the game or fail its mount with an error. (On
#     the serial path the OS tries a failed command twice, so its error can
#     take two time limits: each run has 75 s.)
#   stall: the server stops answering part-way through the disk
#     (test/udpstall.py): the mount fails, with an error.
#   unplug: the adapter pulled out during the fetch: an error at once.
#   slow: 3 KB/s, too slow for the disk in DTIM: an error before the Atari's
#     own timeout, the fetch cancelled.
#   save: the server's disk changed (a new time), and the card stops part
#     of the way through its copy (A8_SAVE_STALL=1, the Mac only): an error
#     in time, and the copy deleted, never left part old and part new.
#   again: CONFIG's boot mode 2, the lobby kept on the card (the model can't
#     reach tnfs.fujinet.online), whose game isn't on the server: each failed
#     mount and cold start boots the lobby again, as on a real FujiNet.
#   xex: the same, with a game that's an .xex (as most of the lobby's are),
#     and the lobby asking D1's status first: the game's mounted once, and
#     after the cold start the game boots (its tone, AUDF 54), not the lobby.
fuji_mount_ok() {       # fuji_mount_ok DIR: the run in DIR started the game
    grep -q 'F8 00 01: C' "$1/fuji.txt" && grep -Eq 'psg 82 08 91' "$1/log.txt" && grep -Eq 'psg 81 0C 91' "$1/log.txt"
}
fuji_mount_err() {      # fuji_mount_err DIR: its mount failed, with an error
    grep -q 'F8 00 01: E' "$1/fuji.txt" && grep -Eq 'psg 86 22 91' "$1/log.txt"
}
fuji_mount_one() {      # fuji_mount_one NAME CARD PROGRAM END [SCRIPT]: the plugin built below, again
    o=$out/$1
    rm -rf "$o"; mkdir -p "$o"
    cp "$out/card-$2.cdr" "$o/card.cdr"
    PC_OUT=$o PC_CARD=$o/card.cdr PC_OPEN=/ATARI8/$3 PC_END=$4 PC_SCRIPT="${5:-}" A8_FUJILOG=1 \
        "$out/atari8-fujinet-mount/run" >"$o/out.txt" 2>"$o/fuji.txt" || { echo "  FAIL: $1: $(tail -1 "$o/out.txt")"; return 1; }
    if grep -q "the Atari's own timeout" "$o/fuji.txt"; then
        echo "  FAIL: $1: the Atari's own timeout came: $(grep "own timeout" "$o/fuji.txt" | head -1)"; return 1
    fi
}
fn_model_again() {      # the adapter's model again, with fn_opts (the servers stay)
    kill "$fn_model_pid" 2>/dev/null || true
    wait "$fn_model_pid" 2>/dev/null || true
    rm -f fn.sock
    # shellcheck disable=SC2086
    "$fn_model" --socket fn.sock --join-ms 30 --creds fn-creds --log fn-model.log ${fn_opts:-} >/dev/null 2>&1 &
    fn_model_pid=$!
    i=0; while [ ! -S fn.sock ] && [ $i -lt 100 ]; do i=$((i + 1)); sleep 0.05; done
}
if wanted atari8-fujinet-mount; then
    rm -rf "$out/fn-tnfs"; mkdir -p "$out/fn-tnfs/fujiblast/atari"
    python3 -I "$kit/test/fujitest.py" "$out/fuji"
    cp "$out/fuji/fntest.atr" "$out/fn-tnfs/fujiblast/atari/fujiblst.atr"
    cp "$out/fuji/game.xex" "$out/fn-tnfs/fujiblast/atari/game.xex"
    rm -f "$out/fn-model.log"
    fn_opts="--loss-pct 1 --latency-ms 10"
    fuji_net_start
    if [ -z "$fn_model" ]; then
        echo "atari8-fujinet-mount"; echo "  FAIL: test/wifi/build.sh didn't build the adapter's model"; status=1
    else
        # the stall's relay in front of the server: nothing after the 40th read
        rm -f "$out/fn-stall-port"
        python3 -I "$kit/test/udpstall.py" "$fn_tnfs" "$out/fn-stall-port" 40 0 >"$out/fn-stall.log" 2>&1 &
        stall_pid=$!
        i=0; while [ ! -s "$out/fn-stall-port" ] && [ $i -lt 100 ]; do i=$((i + 1)); sleep 0.05; done
        python3 -I "$kit/test/fujitest.py" "$out/fuji-stall" 0 "127.0.0.1:$(cat "$out/fn-stall-port")"
        python3 -I "$kit/test/fujitest.py" "$out/fuji" 0 "127.0.0.1:$fn_tnfs"
        card "MS-DOS FAT32:MBRSPUD:fujimount" "$out/fuji/mount.xex=/ATARI8/MOUNT.XEX" \
            "$out/fuji-stall/mount.xex=/ATARI8/STALL.XEX" "$out/fuji/bootlobby.xex=/ATARI8/BOOTLOBY.XEX" \
            "$out/fuji/lobbymiss.xex=/FujiNet/Atari 800/tnfs.fujinet.online/ATARI/_lobby.xex"
        card "MS-DOS FAT32:MBRSPUD:fujimountx" "$out/fuji/bootlobby.xex=/ATARI8/BOOTLOBY.XEX" \
            "$out/fuji/lobbyxex.xex=/FujiNet/Atari 800/tnfs.fujinet.online/ATARI/_lobby.xex"
        cp "$out/card-fujimount.cdr" "$out/card-fujimountrun.cdr"
        # the first of the loop: loss and latency, built, and in MAME
        # shellcheck disable=SC2086
        PC_CARD=$out/card-fujimountrun.cdr PC_OPEN=/ATARI8/MOUNT.XEX PC_END=20000 PC_SCRIPT="19000:snap=game" \
            run atari8-fujinet-mount "$kit/src" $a8opts 'note "MOUNT.XEX XL 60/s' 'psg 82 08 91' 'psg 81 0C 91' \
            '!psg 86 22 91' '!crashed|Won.t|Can.t' 'back to the menu'
        kept="/FujiNet/Atari 800/127.0.0.1_$fn_tnfs/fujiblast/atari/fujiblst.atr"
        if card_file fujimountrun "$kept" | cmp -s - "$out/fuji/fntest.atr"; then
            echo "  the game's disk is kept on the card"
        else echo "  FAIL: $kept isn't the server's disk"; status=1; fi
        fsck_card fujimountrun "MS-DOS FAT32" quiet || status=1
        # the rest of the loop
        n=0
        for spec in "--latency-ms 30 --rate 60000|" "--loss-pct 1 --latency-ms 20|nospare" "--loss-pct 2|nopatch"; do
            n=$((n + 1)); fn_opts=${spec%|*}; how=${spec#*|}
            fn_model_again
            [ "$how" = nospare ] && export A8_NOSPARE=1
            [ "$how" = nopatch ] && export A8_NOPATCH=1
            if fuji_mount_one "atari8-fujinet-mount-$n" fujimount MOUNT.XEX 30000 && fuji_mount_ok "$out/atari8-fujinet-mount-$n"; then
                echo "  again ($fn_opts${how:+, $how}): the game started"
            else echo "  FAIL: again ($fn_opts${how:+, $how}): the game didn't start ($out/atari8-fujinet-mount-$n)"; status=1; fi
            unset A8_NOSPARE A8_NOPATCH
        done
        # stall, unplug, slow
        fn_opts=; fn_model_again
        if fuji_mount_one atari8-fujinet-mount-stall fujimount STALL.XEX 30000 && fuji_mount_err "$out/atari8-fujinet-mount-stall"; then
            echo "  stall: the server stopped part-way, and the mount failed with an error"
        else echo "  FAIL: stall: no error for the mount ($out/atari8-fujinet-mount-stall)"; status=1; fi
        kill "$stall_pid" 2>/dev/null || true
        fn_opts="--latency-ms 20"; fn_model_again
        if fuji_mount_one atari8-fujinet-mount-unplug fujimount MOUNT.XEX 8000 "3000:net=off" &&
           fuji_mount_err "$out/atari8-fujinet-mount-unplug" &&
           [ "$(sed -n 's/^ *\([0-9]*\) psg 86 22 91.*/\1/p' "$out/atari8-fujinet-mount-unplug/log.txt" | head -1)" -le 4000 ]; then
            echo "  unplug: the adapter pulled out, and the mount failed with an error within a second"
        else echo "  FAIL: unplug: no error for the mount within a second ($out/atari8-fujinet-mount-unplug)"; status=1; fi
        fn_opts="--rate 3000"; fn_model_again
        if fuji_mount_one atari8-fujinet-mount-slow fujimount MOUNT.XEX 40000 && fuji_mount_err "$out/atari8-fujinet-mount-slow" &&
           grep -q 'F8: out of time' "$out/atari8-fujinet-mount-slow/fuji.txt"; then
            echo "  slow: 3 KB/s, and the mount failed with an error before the Atari's own timeout"
        else echo "  FAIL: slow: no error for the mount in time ($out/atari8-fujinet-mount-slow)"; status=1; fi
        touch -t 202601020304 "$out/fn-tnfs/fujiblast/atari/fujiblst.atr"
        fn_opts=; fn_model_again
        export A8_SAVE_STALL=1          # (as a prefix to a function it would stay set after, in some shells)
        fuji_mount_one atari8-fujinet-mount-save fujimountrun MOUNT.XEX 25000; saved=$?
        unset A8_SAVE_STALL
        if [ $saved = 0 ] && fuji_mount_err "$out/atari8-fujinet-mount-save" && grep -q 'F8: out of time' "$out/atari8-fujinet-mount-save/fuji.txt" &&
           cp "$out/atari8-fujinet-mount-save/card.cdr" "$out/card-fujisave.cdr" &&
           [ "$(card_file fujisave "$kept" | wc -c | tr -d ' ')" = 0 ] && fsck_card fujisave "MS-DOS FAT32" quiet; then
            echo "  save: the card stopped part of the way, the mount failed with an error and the copy is gone"
        else echo "  FAIL: save: no error in time, or the copy cut short is still there ($out/atari8-fujinet-mount-save)"; status=1; fi
        fn_opts=; fn_model_again
        if fuji_mount_one atari8-fujinet-mount-again fujimount BOOTLOBY.XEX 12000 &&
           [ "$(grep -c 'F8 00 01: E' "$out/atari8-fujinet-mount-again/fuji.txt")" -ge 3 ]; then
            echo "  again: the lobby booted again after each failed mount ($(grep -c 'F8 00 01: E' "$out/atari8-fujinet-mount-again/fuji.txt") in 12 s)"
        else echo "  FAIL: again: the lobby didn't boot again after its failed mount ($out/atari8-fujinet-mount-again)"; status=1; fi
        if fuji_mount_one atari8-fujinet-mount-xex fujimountx BOOTLOBY.XEX 15000 &&
           [ "$(grep -c 'F8 00 01: C' "$out/atari8-fujinet-mount-xex/fuji.txt")" = 1 ] &&
           grep -q 'psg 81 0C 91' "$out/atari8-fujinet-mount-xex/log.txt"; then
            echo "  xex: the lobby's .xex game booted after its cold start"
        else echo "  FAIL: xex: the lobby's .xex game didn't boot ($out/atari8-fujinet-mount-xex)"; status=1; fi
        # the long loop (A8_FUJINET_LOOP=N)
        if [ -n "${A8_FUJINET_LOOP:-}" ]; then
            ok=0 err=0 bad=0 lk=0          # (lk: fn_model_again has an i of its own)
            while [ $lk -lt "$A8_FUJINET_LOOP" ]; do
                case $((lk % 10)) in
                0) fn_opts="--loss-pct 5 --latency-ms 60" ;; 1) fn_opts="--loss-pct 10 --latency-ms 30" ;;
                2) fn_opts="--latency-ms 80" ;; 3) fn_opts="--loss-pct 2 --rate 20000" ;;
                4) fn_opts="--loss-pct 15" ;; 5) fn_opts="--latency-ms 40 --rate 10000" ;;
                6) fn_opts="--loss-pct 7 --latency-ms 100" ;; 7) fn_opts="--rate 8000" ;;
                8) fn_opts="--loss-pct 20 --latency-ms 10" ;; *) fn_opts="--loss-pct 3 --latency-ms 150" ;;
                esac
                fn_model_again
                [ $((lk % 2)) = 1 ] && export A8_NOPATCH=1
                [ $((lk % 3)) = 2 ] && export A8_NOSPARE=1
                d=atari8-fujinet-mount-loop-$lk
                if fuji_mount_one "$d" fujimount MOUNT.XEX 75000; then
                    if fuji_mount_ok "$out/$d"; then ok=$((ok + 1))
                    elif fuji_mount_err "$out/$d"; then err=$((err + 1))
                    else bad=$((bad + 1)); echo "  FAIL: loop run $lk ($fn_opts): neither started nor an error ($out/$d)"; fi
                else bad=$((bad + 1)); fi
                unset A8_NOPATCH A8_NOSPARE
                lk=$((lk + 1))
            done
            echo "  the long loop: $A8_FUJINET_LOOP runs, $ok started the game, $err failed the mount with an error, $bad neither"
            [ $bad = 0 ] || status=1
        fi
        fn_opts=
    fi
    fuji_net_stop
fi
# FujiNet's CONFIG, live (A8_FUJINET_LIVE=1, and A8_FUJINET_CONFIG): host
# slot 2 set to tnfs.fujinet.online (fnconfig.ini on the card), its top
# folder listed, then its third folder (ATARI, as the server has them
# today), and CONFIG's page about the adapter. TNFS reads only. Pictures:
# hosts, top, atari, adapter.
if wanted atari8-fujinet-list; then
    if [ -z "${A8_FUJINET_LIVE:-}" ] || [ -z "${A8_FUJINET_CONFIG:-}" ] || [ ! -f "$A8_FUJINET_CONFIG" ]; then
        echo "atari8-fujinet-list"; echo "  (skipped: it needs A8_FUJINET_LIVE=1, for the internet, and A8_FUJINET_CONFIG)"
    else
        mkdir -p "$out/fn-tnfs" "$out/fuji"
        printf 'FujiNet\r\n' > "$out/fuji/entry"
        printf '[Host1]\nname=SD\n[Host2]\nname=tnfs.fujinet.online\n[Host3]\nname=apps.irata.online\n' > "$out/fuji/list.ini"
        rm -f "$out/fn-model.log"
        fn_opts="--allow tnfs.fujinet.online"
        fuji_net_start
        fn_opts=
        if [ -z "$fn_model" ]; then
            echo "atari8-fujinet-list"; echo "  FAIL: test/wifi/build.sh didn't build the adapter's model"; status=1
        else
            card "MS-DOS FAT32:MBRSPUD:fujilist" "$A8_FUJINET_CONFIG=/FujiNet/Atari 800/autorun.atr" \
                "$out/fuji/entry=/ATARI8/(FujiNet).fuji" "$out/fuji/list.ini=/FujiNet/Settings/fnconfig.ini"
            # keys (USB HID): 51 down, 28 RETURN, 29 ESC, 06 C
            k() { printf '%s:keydown=%s %s:keyup=%s ' "$1" "$2" $(($1 + 60)) "$2"; }
            sc="4000:snap=hosts $(k 4500 51)$(k 5000 28)9000:snap=top $(k 9500 51)$(k 10000 51)$(k 10500 28)"
            sc="${sc}15000:snap=atari $(k 15500 29)$(k 17000 06)19500:snap=adapter"
            # shellcheck disable=SC2086
            PC_REALTIME=1 PC_CARD=$out/card-fujilist.cdr PC_OPEN="/ATARI8/(FujiNet).fuji" PC_END=20000 PC_SCRIPT="$sc" \
                run atari8-fujinet-list "$kit/src" $a8opts 'note "FujiNet XL 60/s' '!crashed|Won.t|Can.t' 'back to the menu'
        fi
        fuji_net_stop
        if [ -n "$fn_model" ]; then
            log_check "$out/fn-model.log" 'tnfs tnfs.fujinet.online:16384 /$' 'tnfs dir: OPENDIRX, [0-9]+ folders of [0-9]+' \
                '!tnfs dir: [0-9]+, tnfs error' || status=1
            echo "  the listings:" $(grep -o 'tnfs dir: .*' "$out/fn-model.log" | tr '\n' ';')
            n=$(grep -c 'tnfs dir: OPENDIRX' "$out/fn-model.log")
            if [ "$n" = 2 ]; then echo "  two listings, the top folder kept while the cursor moved"
            else echo "  FAIL: $n listings, not 2"; status=1; fi
            fsck_card fujilist "MS-DOS FAT32" quiet || status=1
        fi
    fi
fi
# FujiNet's lobby, live (A8_FUJINET_LIVE=1, and A8_FUJINET_CONFIG): first
# host 3, apps.irata.online, in CONFIG: its top folder, listed.
# Then CONFIG's L (boot mode 2) fetches /ATARI/_lobby.xex from
# tnfs.fujinet.online and boots it; the name PARROTTE goes in its app key;
# it lists the games from lobby.fujinet.online; RETURN on the first game,
# RETURN on its first table: the lobby fetches the game's program from its
# TNFS server (allowed: tnfs.fujinet.online and apps.irata.online), and the
# Atari boots it, up to the game's own screen. Reads only (TNFS reads,
# HTTP GETs). The model doesn't let the game reach its server, so it can't
# join a room. The game is the lobby's first, or A8_LOBBY_ROW (1 to 3) rows
# down: a game whose program is on another server isn't fetched (the test
# says so). Pictures: hosts, server, games, tables, game.
if wanted atari8-fujinet-lobby; then
    if [ -z "${A8_FUJINET_LIVE:-}" ] || [ -z "${A8_FUJINET_CONFIG:-}" ] || [ ! -f "$A8_FUJINET_CONFIG" ]; then
        echo "atari8-fujinet-lobby"; echo "  (skipped: it needs A8_FUJINET_LIVE=1, for the internet, and A8_FUJINET_CONFIG)"
    else
        mkdir -p "$out/fn-tnfs" "$out/fuji"
        printf 'FujiNet\r\n' > "$out/fuji/entry"
        rm -f "$out/fn-model.log"
        fn_opts="--allow tnfs.fujinet.online --allow lobby.fujinet.online --allow apps.irata.online"
        fuji_net_start
        fn_opts=
        if [ -z "$fn_model" ]; then
            echo "atari8-fujinet-lobby"; echo "  FAIL: test/wifi/build.sh didn't build the adapter's model"; status=1
        else
            card "MS-DOS FAT32:MBRSPUD:fujilobby" "$A8_FUJINET_CONFIG=/FujiNet/Atari 800/autorun.atr" \
                "$out/fuji/entry=/ATARI8/(FujiNet).fuji"
            # keys (USB HID): 51 down, 28 RETURN, 29 ESC, 0F L, 1C Y, 2E = (the lobby's down); the name
            # in capitals (mods=02, shift)
            k() { printf '%s:keydown=%s %s:keyup=%s ' "$1" "$2" $(($1 + 60)) "$2"; }
            sc="4000:snap=hosts $(k 4500 51)$(k 5000 51)$(k 5500 28)8000:snap=server $(k 9000 29)"
            sc="${sc}$(k 10000 0F)$(k 11000 1C)$(k 11500 28)16900:mods=02 "
            t=17000; for c in 13 04 15 15 12 17 17 08; do sc="${sc}$(k $t $c)"; t=$((t + 200)); done
            sc="${sc}18700:mods=0 $(k 18800 28)25000:snap=games "
            # (the lobby takes keys a few seconds after its list is up: = from 27000, a second apart)
            i=0; while [ "$i" -lt "${A8_LOBBY_ROW:-0}" ] && [ "$i" -lt 3 ]; do sc="${sc}$(k $((27000 + 1000 * i)) 2E)"; i=$((i + 1)); done
            sc="${sc}$(k $((26000 + 1500 * (i > 0) + 1000 * i)) 28)$((31500 + 1000 * i)):snap=tables $(k $((32500 + 1000 * i)) 28)"
            sc="${sc}60000:snap=game"
            sc=$(printf '%s\n' $sc | sort -n | tr '\n' ' ')
            # shellcheck disable=SC2086
            PC_REALTIME=1 PC_CARD=$out/card-fujilobby.cdr PC_OPEN="/ATARI8/(FujiNet).fuji" PC_END=61000 PC_SCRIPT="$sc" \
                run atari8-fujinet-lobby "$kit/src" $a8opts 'note "FujiNet XL 60/s' '!crashed|Won.t|Can.t' 'back to the menu'
        fi
        fuji_net_stop
        if [ -n "$fn_model" ]; then
            log=$out/fn-model.log
            log_check "$log" 'tnfs apps.irata.online:16384 /$' 'tnfs tnfs.fujinet.online:16384 /ATARI/_lobby.xex' \
                'open mode 12, translation 0: https://lobby.fujinet.online/games\?bin=1&platform=atari' \
                '!fuji N[1-8]: open mode [0-9]+, translation [0-9]+: [A-Za-z]+://[^lL]' || status=1
            game=$(sed -n 's/^ *[0-9.]* tnfs \([^ ]*:[0-9]*\) \(\/.*\)$/\1\2/p' "$log" | grep -v '_lobby.xex$' | grep -v ':16384/$' | tail -1)
            case ${game%%:*} in
            '') echo "  FAIL: the lobby didn't ask for a game's program"; status=1 ;;
            tnfs.fujinet.online | apps.irata.online)
                # (fetched, then kept on the card: the mount ended)
                kept="/FujiNet/Atari 800/${game%%:*}/${game#*/}"
                if [ "$(grep -c 'get: OK' "$log")" -ge 2 ] && [ "$(card_file fujilobby "$kept" | wc -c)" -gt 0 ]; then
                    echo "  the lobby started the game: $game"
                else echo "  FAIL: the lobby didn't fetch $game, or it isn't kept in $kept"; status=1; fi ;;
            *) echo "  the lobby asked for $game, on a server the test doesn't allow: not fetched (A8_LOBBY_ROW=N picks the game N rows down)" ;;
            esac
            name=$(card_file fujilobby /FujiNet/Settings/00010100.key)
            if [ "$name" = PARROTTE ]; then echo "  the lobby's name on the card: $name"
            else echo "  FAIL: the lobby's name on the card: \"$name\""; status=1; fi
            fsck_card fujilobby "MS-DOS FAT32" quiet || status=1
        fi
    fi
fi

# ---- the examples ----
# (left out with examples/: tools/new-plugin.py --examples keeps them)

[ $status = 0 ] && if [ $have_mame = 1 ]; then echo "all checks passed (pictures: $out/*/screen.png)"
else echo "all checks passed on the models, with no MAME step (above: why) (pictures: $out/*/screen.png)"; fi
exit $status
