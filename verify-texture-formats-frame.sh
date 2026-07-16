#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
FRAME=${1:-$ROOT/ge-gu-texture-formats.ppm}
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
    echo "Texture formats FAIL: $1 at ($2,$3) expected $4, got $actual" >&2
    exit 1
  fi
  echo "Texture formats: $1 ($2,$3)=$actual"
}

expect_panel()
{
  expect_pixel "$1-red" "$2" 200 ff0000
  expect_pixel "$1-green" "$3" 200 00ff00
  expect_pixel "$1-blue" "$2" 350 0000ff
  expect_pixel "$1-yellow" "$3" 350 ffff00
}

expect_pixel background 10 10 081018
expect_panel 5650 60 150
expect_panel 5551 250 350
expect_panel 4444 440 540
expect_panel T4 630 730
expect_panel T8 820 920
echo "GU direct and CLUT texture formats framebuffer PASS"
