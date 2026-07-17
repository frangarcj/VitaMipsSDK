#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
FRAME=${1:-$ROOT/ge-gu-signal-stream.ppm}
HEADER_SIZE=15
WIDTH=960

if [ ! -f "$FRAME" ] ||
   [ "$(wc -c < "$FRAME" | tr -d ' ')" -ne 1566735 ] ||
   [ "$(dd if="$FRAME" bs=1 count=2 2>/dev/null)" != P6 ]; then
  echo "Invalid 960x544 PPM capture: $FRAME" >&2
  exit 1
fi

pixel()
{
  offset=$((HEADER_SIZE + ($2 * WIDTH + $1) * 3))
  dd if="$FRAME" bs=1 skip="$offset" count=3 2>/dev/null |
    od -An -tx1 | tr -d ' \n'
}

expect_pixel()
{
  actual=$(pixel "$2" "$3")
  if [ "$actual" != "$4" ]; then
    echo "Signal stream frame FAIL: $1 at ($2,$3) expected $4, got $actual" >&2
    exit 1
  fi
  echo "Signal stream frame: $1 ($2,$3)=$actual"
}

expect_pixel background 40 40 081018
expect_pixel gap-between-triangles 480 120 081018
expect_pixel first-segment-red 240 200 ff0000
# Cyan proves the SUSPEND handler rewrote the vertices before the
# continuation segment executed; magenta here means the whole list ran in
# one batch after the callback.
expect_pixel streamed-cyan 720 200 00ffff
echo "GU signal stream framebuffer PASS"
