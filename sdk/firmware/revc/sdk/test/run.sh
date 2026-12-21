#!/bin/sh
# test/run.sh -- the SDK's checks that run on the Mac:
#   1. cvusb_test: the USB readers (keyboards, mice, pads, MIDI both ways,
#      a MIDI device's descriptors) and cvinput.h's player 1
#   2. test_cvreadme.py: the README converter, rule by rule
#   3. the pad table: mkpadtable.py's binary of padtable.txt read back to
#      lines and made again, the same bytes; cvpadtab_test: the reader
#      (cvpadtab.c) given tables it mustn't believe, entries it must skip,
#      ops it may pass over, and 10,000 tables with bytes changed at random
#      (../padtest/test/run.sh checks the Switch 2 Pro entry against sw2pro.c)
#   4. cvmidiq_test: MIDI on time (cvmidiq.h), the queue and its clock, and a
#      minute of music from a loop with busy stretches
#   5. cvnet_test: cvnet.c (NET) against a fake Parrot Wi-Fi adapter: finding
#      it, scans, joins, fetches in pieces with the window kept, fetches cut,
#      stopped or too big, a replug, garbage between frames (the card's side
#      is tried in the kit's models, with the adapter's own model); protocol
#      2: features, setup's start, events and stop, BOOTSEL, FujiNet
#      transactions, FUJI RESET and its events, TNFS, TNFS folders, the
#      Wi-Fi details and power save; built twice, the second with
#      CVNET_EXT_MEM (the buffers in memory given), and cvnet.c compiled
#      once more with CVNET_CARD, as a plugin with NET and CARD has it
#   5. cvlaunch_test: the launch and return blocks (cvlaunch.h), and a return
#      that asks the menu to start a game (api 3), as menus of each age read it,
#      and as the kernels leave it (cvl_leave); and cvlaunch.h in a C++ file
#   6. cvappkey_test: FujiNet app keys on FAT16, FAT32 and exFAT images
#      (macOS: hdiutil, fsck_msdos, fsck_exfat); elsewhere, or with
#      NO_HDIUTIL=1, FAT16 and FAT32 with dosfstools and mtools
#   7. cvpico_test: cvpico.c (PICO_UF2) against fake drives: a Pico 2's
#      bootloader written whole, a stick never touched, an RP2040 and a
#      drive whose INFO_UF2.TXT isn't an RP2350's left alone, the cable
#      pulled halfway, the last block held back, a block that isn't UF2
#   8. msc_test: TinyUSB's mass storage host (sdk/tinyusb) and cvusb_pico.c
#      against model drives, with usbh's one-at-a-time enumeration: a hub's
#      card reader never ready on LUN 0 left alone, so the Pico and the
#      adapter after it are enumerated (its set-up never ended before, and
#      held up every device after it), a USB stick left alone, Raspberry
#      Pi's bootloaders set up, a drive never ready given up on, the
#      diagnostic list of devices
# The parts that need the cart (the rest of TinyUSB, the timer, the port's choice) are
# tried on the console with ../../featuretest. Output in $TMPDIR/sdk-test.
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
out=${TMPDIR:-/tmp}/sdk-test
mkdir -p "$out"
cd "$here"
cc -O2 -std=c11 -Wall -Wextra -Wno-missing-field-initializers -fsanitize=address,undefined -I. -DCVUSB_PADS=1 \
    test/cvusb_test.c cvusb_keys.c cvusb_midi.c hidpad.c swpro.c -o "$out/cvusb_test"
"$out/cvusb_test"
python3 -I test/test_cvreadme.py
python3 -I mkpadtable.py padtable.txt --bin "$out/padtable.bin"
python3 -I mkpadtable.py --dump "$out/padtable.bin" > "$out/padtable-dump.txt"
python3 -I mkpadtable.py "$out/padtable-dump.txt" --bin "$out/padtable-again.bin"
cmp "$out/padtable.bin" "$out/padtable-again.bin"
cc -O1 -std=c11 -Wall -Wextra -Wno-missing-field-initializers -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I. test/cvpadtab_test.c cvpadtab.c -o "$out/cvpadtab_test"
"$out/cvpadtab_test" "$out/padtable.bin"
cc -O1 -g -std=c11 -Wall -Wextra -Wno-missing-field-initializers -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I. test/cvmidiq_test.c cvmidiq.c -o "$out/cvmidiq_test"
"$out/cvmidiq_test"
cc -O1 -std=c11 -Wall -Wextra -Wno-missing-field-initializers -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I. -Itest/stub test/cvnet_test.c cvnet.c -o "$out/cvnet_test"
"$out/cvnet_test"
cc -O1 -std=c11 -Wall -Wextra -Wno-missing-field-initializers -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I. -Itest/stub -DCVNET_EXT_MEM=1 test/cvnet_test.c cvnet.c -o "$out/cvnet_test_ext"
"$out/cvnet_test_ext"
# (and cvnet.c as a plugin with NET and CARD builds it, cvnet_get_file()
# and all: it must compile, with no warnings)
cc -std=c11 -Wall -Wextra -Werror -Wno-missing-field-initializers -fsyntax-only -I. -Itest/stub -I../sdplayer \
    -DCVNET_CARD=1 -DCVNET_EXT_MEM=1 cvnet.c
echo "cvnet.c with CVNET_CARD: builds"
cc -O1 -std=c11 -Wall -Wextra -Wno-missing-field-initializers -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I. test/cvlaunch_test.c -o "$out/cvlaunch_test"
"$out/cvlaunch_test"
# (cvlaunch.h in a C++ file too: GCC's C++ has no _Static_assert)
printf '#include "cvlaunch.h"\n' | c++ -std=c++17 -Wall -Wextra -Werror -fsyntax-only -I. -x c++ -
echo "cvlaunch.h in C++: builds"
# 6. cvappkey_test: FujiNet app keys on the card (cvappkey.h) through fsro,
#    on FAT16, FAT32 and exFAT images made by hdiutil (never the card), as
#    the menu and plugins build fsro.c and with FSRO_WSCRATCH (ColecoVision
#    1.3.0); then fsck, and the Mac's own reading of the key files
for ws in 0 1; do
    cc -O1 -std=gnu11 -Wall -Wextra -Wno-missing-field-initializers -fsanitize=address,undefined -fno-sanitize-recover=all \
        -I. $( [ $ws = 1 ] && echo -DFSRO_WSCRATCH=1 ) test/cvappkey_test.c ../sdplayer/fsro.c -o "$out/cvappkey_test$ws"
done
want='PARROT|tcp://fujinet.online:9910/?table=blast1|64|00010100.key 00010110.key 12340506.key 12340507.key '
if [ -z "${NO_HDIUTIL:-}" ] && command -v hdiutil >/dev/null 2>&1; then
    mkdir -p "$out/ak-empty"
    for spec in "MS-DOS FAT16:fat16" "MS-DOS FAT32:fat32" "ExFAT:exfat"; do
        fsname=${spec%%:*}; name=${spec#*:}
        for ws in 0 1; do
            img=$out/ak-$name-$ws
            rm -f "$img.cdr"
            hdiutil create -quiet -srcfolder "$out/ak-empty" -fs "$fsname" -layout MBRSPUD -size 40m -format UDTO -o "$img"
            "$out/cvappkey_test$ws" "$img.cdr"
            dev=$(hdiutil attach -nomount -readonly "$img.cdr" | awk '$1 ~ /s[0-9]+$/ {d = $1} END {print d}')
            case $fsname in ExFAT) fsck_exfat -n "$dev" > "$img.fsck" 2>&1 || { echo "  fsck_exfat FAILED"; cat "$img.fsck"; exit 1; } ;;
                            *) fsck_msdos -n "$dev" > "$img.fsck" 2>&1 || { echo "  fsck_msdos FAILED"; cat "$img.fsck"; exit 1; } ;; esac
            hdiutil detach -quiet "$(echo "$dev" | sed 's/s[0-9]*$//')"
            mkdir -p "$img.mnt"
            hdiutil attach -quiet -readonly -nobrowse -mountpoint "$img.mnt" "$img.cdr"
            k=$img.mnt/FujiNet/Settings
            got=$(printf '%s|%s|%s|%s' "$(cat "$k/00010100.key")" "$(cat "$k/00010110.key")" "$(wc -c < "$k/12340506.key" | tr -d ' ')" "$(ls "$k" | tr '\n' ' ')")
            hdiutil detach -quiet "$img.mnt"
            [ "$got" = "$want" ] || { echo "  the Mac reads the keys as: $got"; exit 1; }
        done
    done
    echo "cvappkey: the Mac reads the same keys (fsck clean)"
elif command -v mkfs.fat >/dev/null 2>&1 && command -v fsck.fat >/dev/null 2>&1 && command -v mtype >/dev/null 2>&1; then
    # Linux (or NO_HDIUTIL=1): FAT16 and FAT32 in an MBR, by dosfstools, and
    # mtools reads the keys back (exFAT needs a Mac)
    export MTOOLS_SKIP_CHECK=1
    for name in fat16 fat32; do
        for ws in 0 1; do
            img=$out/ak-$name-$ws.img
            rm -f "$img"
            dd if=/dev/zero of="$img" bs=1048576 count=0 seek=40 2>/dev/null
            python3 -I -c '
import struct, sys
img, kind = sys.argv[1], int(sys.argv[2], 16)
mbr = bytearray(512)
mbr[446:462] = struct.pack("<B3sB3sII", 0, b"\xfe\xff\xff", kind, b"\xfe\xff\xff", 2048, 40 * 2048 - 2048)
mbr[510:512] = b"\x55\xaa"
with open(img, "r+b") as f:
    f.write(mbr)
' "$img" "$([ $name = fat16 ] && echo 0E || echo 0C)"
            mkfs.fat -F "${name#fat}" -s "$([ $name = fat16 ] && echo 2 || echo 1)" --offset=2048 -n PARROTCART "$img" $(((40 * 2048 - 2048) / 2)) >/dev/null
            "$out/cvappkey_test$ws" "$img"
            dd if="$img" of="$img.part" bs=512 skip=2048 2>/dev/null
            fsck.fat -n "$img.part" > "$img.fsck" 2>&1 || { echo "  fsck.fat FAILED"; cat "$img.fsck"; exit 1; }
            k="$img@@1048576"
            got=$(printf '%s|%s|%s|%s' "$(mtype -i "$k" ::/FujiNet/Settings/00010100.key)" "$(mtype -i "$k" ::/FujiNet/Settings/00010110.key)" "$(mtype -i "$k" ::/FujiNet/Settings/12340506.key | wc -c | tr -d ' ')" "$(mdir -b -i "$k" ::/FujiNet/Settings | sed 's|.*/||' | tr 'A-Z' 'a-z' | sort | tr '\n' ' ')")
            rm -f "$img.part"
            [ "$got" = "$want" ] || { echo "  mtools reads the keys as: $got"; exit 1; }
        done
    done
    echo "cvappkey: mtools reads the same keys (fsck.fat clean; exFAT needs a Mac)"
else
    echo "cvappkey: no card images (they need macOS's hdiutil, or dosfstools and mtools)"
fi
cc -O1 -std=c11 -Wall -Wextra -Wno-missing-field-initializers -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I. -Itest/stub test/cvpico_test.c cvpico.c -o "$out/cvpico_test"
"$out/cvpico_test"
cc -O1 -std=c11 -Wall -Wextra -Wno-missing-field-initializers -fsanitize=address,undefined -fno-sanitize-recover=all \
    -DCVUSB_PICO_UF2=1 -Itest/mscstub -Itinyusb/src -I. -Itest/stub test/msc_test.c tinyusb/src/class/msc/msc_host.c \
    cvusb_pico.c -o "$out/msc_test"
"$out/msc_test"
echo "sdk: all checks passed"
