#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
FRAME=${1:-$ROOT/ge-gu-blend-fix.ppm}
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
    echo "Blend fix frame FAIL: $1 at ($2,$3) expected $4, got $actual" >&2
    exit 1
  fi
  echo "Blend fix frame: $1 ($2,$3)=$actual"
}

expect_pixel background 40 40 081018
# Additive ONE/ONE: green over blue is exact cyan.
expect_pixel fix-one-additive 320 260 00ffff
# Untouched blue strip between the two blended sprites.
expect_pixel base-blue 480 260 0000ff
# ONE/ZERO: the blender replaces blue with pure red.
expect_pixel fix-zero-replace 640 260 ff0000
expect_pixel far-background 900 270 081018
echo "GU blend fix framebuffer PASS"
