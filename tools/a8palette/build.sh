#!/bin/sh
# tools/a8palette/build.sh: makes src/a8palette.h, atari800's NTSC palette,
# with atari800's own colours code built for this computer.
set -e
here=$(cd "$(dirname "$0")" && pwd)
top=$(cd "$here/../.." && pwd)
core=$top/vendor/atari800/src
tmp=${TMPDIR:-/tmp}/a8palette
mkdir -p "$tmp"
cc -O1 -w -DHAVE_CONFIG_H -I"$core" -I"$here" -o "$tmp/mkpalette" "$here/mkpalette.c" "$here/stubs.c" \
    "$core/colours.c" "$core/colours_ntsc.c" "$core/colours_pal.c" "$core/colours_external.c" "$core/util.c" -lm
"$tmp/mkpalette" > "$top/src/a8palette.h"
echo "made src/a8palette.h"
