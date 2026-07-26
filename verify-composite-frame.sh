#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
FRAME=${1:-$ROOT/ge-gu-composite-layout.ppm}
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
    echo "Composite frame FAIL: $1 at ($2,$3) expected $4, got $actual" >&2
    exit 1
  fi
  echo "Composite frame: $1 ($2,$3)=$actual"
}

expect_pixel background 10 10 081018
expect_pixel top-outside 480 72 081018
expect_pixel red-corner 480 80 ff0000
expect_pixel green-corner 150 460 00fb00
expect_pixel blue-corner 810 460 0000ff
expect_pixel interpolated-center 480 300 6b494a
expect_pixel green-interior 300 400 29ae21
expect_pixel blue-interior 660 400 2924b5
echo "GU composite vertex layout framebuffer PASS"
