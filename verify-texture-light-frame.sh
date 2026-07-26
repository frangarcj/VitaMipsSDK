#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
FRAME=${1:-$ROOT/ge-gum-texture-light.ppm}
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
    echo "Texture light frame FAIL: $1 at ($2,$3) expected $4, got $actual" >&2
    exit 1
  fi
  echo "Texture light frame: $1 ($2,$3)=$actual"
}

expect_pixel background 10 10 081018
expect_pixel lit-blue 300 220 0000e7
expect_pixel lit-yellow 400 220 e7e300
expect_pixel lit-red 300 320 e70000
expect_pixel lit-green 400 320 00e300
expect_pixel ambient-blue 560 220 000021
expect_pixel ambient-yellow 660 220 212000
expect_pixel ambient-red 560 320 210000
expect_pixel ambient-green 660 320 002000
expect_pixel center-gap 480 272 081018
echo "GUM texture + directional lighting framebuffer PASS"
