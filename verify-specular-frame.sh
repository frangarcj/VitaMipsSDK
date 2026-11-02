#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
FRAME=${1:-$ROOT/ge-gum-specular.ppm}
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
    echo "Specular frame FAIL: $1 at ($2,$3) expected $4, got $actual" >&2
    exit 1
  fi
  echo "Specular frame: $1 ($2,$3)=$actual"
}

# Half of 255 is 127.5, on the edge between two 5-bit values, so which one lands
# depends on shader rounding: both are this mix.
expect_half()
{
  actual=$(pixel "$2" "$3")
  if [ "$actual" != "$4" ] && [ "$actual" != "$5" ]; then
    echo "Specular frame FAIL: $1 at ($2,$3) expected $4 or $5, got $actual" >&2
    exit 1
  fi
  echo "Specular frame: $1 ($2,$3)=$actual"
}

expect_pixel background 10 10 081018
# N.H 0.7071 squared is 0.457 with the GE's piecewise pow, not 0.5.
expect_pixel untextured-half-power 250 272 730000
expect_pixel modulated-full 400 272 210000
expect_pixel separate-full 550 272 ff0000
expect_pixel separate-half-power 700 272 730000
expect_pixel left-gap 330 272 081018
expect_pixel right-gap 630 272 081018
echo "GUM specular and separate-specular framebuffer PASS"
