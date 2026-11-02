#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
FRAME=${1:-$ROOT/ge-gum-spot-light.ppm}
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
    echo "Spot light frame FAIL: $1 at ($2,$3) expected $4, got $actual" >&2
    exit 1
  fi
  echo "Spot light frame: $1 ($2,$3)=$actual"
}

expect_pixel background 40 40 081018
expect_pixel exponent-zero-full 140 272 d61010
# The GE's piecewise pow, interpolated between the panel's vertices.
expect_pixel exponent-two-left 460 272 7b1010
expect_pixel exponent-two-center 480 272 731010
expect_pixel exponent-two-right 500 272 6b1010
expect_pixel cutoff-rejected 718 272 101010
expect_pixel first-gap 300 272 081018
expect_pixel second-gap 600 272 081018
expect_pixel right-background 850 272 081018
echo "GUM spotlight exponent/cutoff framebuffer PASS"
