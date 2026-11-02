#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
FRAME=${1:-$ROOT/ge-gum-texture-fog.ppm}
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
    echo "Texture fog frame FAIL: $1 at ($2,$3) expected $4, got $actual" >&2
    exit 1
  fi
  echo "Texture fog frame: $1 ($2,$3)=$actual"
}

# Half of 255 is 127.5, on the edge between two 5-bit values, so which one lands
# depends on shader rounding: both are this mix.
expect_pixel background 40 40 081018
expect_pixel near-blue 210 230 0000ff
expect_pixel near-yellow 260 230 ffff00
expect_pixel near-red 210 310 ff0000
expect_pixel near-green 260 310 00ff00
# The GE quantises fog per vertex: floor(256 * 0.49999) = 127, never a tie.
expect_pixel midpoint-yellow-blue 505 230 7b7d84
expect_pixel midpoint-red-blue 450 310 7b0084
expect_pixel midpoint-green-blue 505 310 007d84
expect_pixel far-top 720 230 0000ff
expect_pixel far-bottom 720 310 0000ff
echo "GUM textured linear fog framebuffer PASS"
