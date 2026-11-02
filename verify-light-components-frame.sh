#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
FRAME=${1:-$ROOT/ge-gum-light-components.ppm}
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
    echo "Light components FAIL: $1 at ($2,$3) expected $4, got $actual" >&2
    exit 1
  fi
  echo "Light components: $1 ($2,$3)=$actual"
}

expect_pixel background 10 10 081018
expect_pixel per-light-ambient 250 272 0000ff
expect_pixel ordinary-diffuse 400 272 b50000
# 0.7071 squared is 0.457 with the GE's piecewise pow, not 0.5.
expect_pixel powered-diffuse 550 272 730000
expect_pixel textured-powered-diffuse 700 272 080000
expect_pixel left-gap 330 272 081018
expect_pixel right-gap 630 272 081018
echo "GUM per-light ambient and powered-diffuse framebuffer PASS"
