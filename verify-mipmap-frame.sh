#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
FRAME=${1:-$ROOT/ge-gu-texture-mipmap.ppm}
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
    echo "Mipmap frame FAIL: $1 at ($2,$3) expected $4, got $actual" >&2
    exit 1
  fi
  echo "Mipmap frame: $1 ($2,$3)=$actual"
}

expect_pixel background 40 40 081018
expect_pixel level0-center 280 272 ff0000
expect_pixel level0-left 90 272 ff0000
expect_pixel between-sprites 600 256 081018
expect_pixel level1-center 736 256 00ff00
expect_pixel level1-left 722 256 00ff00
expect_pixel level1-right 750 256 00ff00
expect_pixel right-background 780 256 081018
echo "GU RGBA8888 mipmap framebuffer PASS"
