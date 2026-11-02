#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
FRAME=${1:-$ROOT/ge-gum-homogeneous-clip.ppm}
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
    echo "Homogeneous clip FAIL: $1 at ($2,$3) expected $4, got $actual" >&2
    exit 1
  fi
  echo "Homogeneous clip: $1 ($2,$3)=$actual"
}

expect_pixel background 10 10 081018
expect_pixel visible-point 120 462 ffffff
expect_pixel clipped-point 192 462 081018
expect_pixel near-clipped-line 300 326 ffff00
expect_pixel line-before-near 200 326 081018
# The GE does not clip rectangles: one with a vertex at w = 0 is dropped whole.
expect_pixel near-dropped-sprite 780 300 081018
expect_pixel mixed-w-valid-sprite 480 272 00ff00
expect_pixel mixed-w-behind-sprite 260 180 081018
echo "GUM near/far/positive-W homogeneous clipping framebuffer PASS"
