#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
FRAME=${1:-$ROOT/ge-gum-screen-primitives.ppm}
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
    echo "Projected primitive FAIL: $1 at ($2,$3) expected $4, got $actual" >&2
    exit 1
  fi
  echo "Projected primitive: $1 ($2,$3)=$actual"
}

expect_pixel background 10 10 081018
expect_pixel projected-line 350 171 ffff00
expect_pixel line-outside 350 173 081018
expect_pixel projected-line-strip 512 162 0080ff
expect_pixel projected-point 340 375 ffffff
expect_pixel point-outside 341 376 081018
expect_pixel sprite-outside 500 300 081018
expect_pixel projected-sprite 600 300 ff00ff
expect_pixel sprite-far-corner 704 389 ff00ff
expect_pixel sprite-corner-outside 706 390 081018
echo "GUM projected primitive framebuffer PASS"
