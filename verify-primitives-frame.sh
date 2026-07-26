#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
FRAME=${1:-$ROOT/ge-gu-primitives.ppm}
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
    echo "Primitive frame FAIL: $1 at ($2,$3) expected $4, got $actual" >&2
    exit 1
  fi
  echo "Primitive frame: $1 ($2,$3)=$actual"
}

expect_pixel background 10 10 081018
expect_pixel point 40 40 ffffff
expect_pixel point-outside 42 42 081018
expect_pixel horizontal-line 100 80 ffff00
expect_pixel line-outside 100 82 081018
expect_pixel line-strip 440 70 0082ff
expect_pixel triangle-strip 200 340 00ff00
expect_pixel triangle-fan 530 340 0000ff
expect_pixel sprite-second-color 820 340 ff00ff
echo "GU primitive gallery framebuffer PASS"
