#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
FRAME=${1:-$ROOT/ge-gu-texture.ppm}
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
    echo "Texture frame FAIL: $1 at ($2,$3) expected $4, got $actual" >&2
    exit 1
  fi
  echo "Texture frame: $1 ($2,$3)=$actual"
}

expect_pixel background 100 100 081018
expect_pixel red-quadrant 300 160 ff0000
expect_pixel green-quadrant 660 160 00ff00
expect_pixel blue-quadrant 300 380 0000ff
expect_pixel yellow-quadrant 660 380 ffff00
expect_pixel left-outside 180 272 081018
expect_pixel right-outside 780 272 081018
echo "GU RGBA8888 texture framebuffer PASS"
