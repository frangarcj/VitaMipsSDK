#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
FRAME=${1:-$ROOT/ge-gum-normal-matrix.ppm}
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
    echo "Normal matrix FAIL: $1 at ($2,$3) expected $4, got $actual" >&2
    exit 1
  fi
  echo "Normal matrix: $1 ($2,$3)=$actual"
}

expect_pixel background 10 10 081018
expect_pixel baseline-sqrt-half 310 272 b50000
expect_pixel nonuniform-two-over-sqrt-five 480 272 e70000
expect_pixel textured-nonuniform 650 272 180000
expect_pixel left-gap 375 272 081018
expect_pixel right-gap 565 272 081018
echo "GUM inverse-transpose normal matrix framebuffer PASS"
