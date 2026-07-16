#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
FRAME=${1:-$ROOT/ge-gum-texture-3d.ppm}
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
    echo "3D texture frame FAIL: $1 at ($2,$3) expected $4, got $actual" >&2
    exit 1
  fi
  echo "3D texture frame: $1 ($2,$3)=$actual"
}

expect_pixel background 10 10 081018
expect_pixel direct-blue 300 190 0000ff
expect_pixel direct-yellow 400 190 ffff00
expect_pixel direct-red 300 340 ff0000
expect_pixel direct-green 400 340 00ff00
expect_pixel matrix-blue 550 190 0000ff
expect_pixel matrix-yellow 660 190 ffff00
expect_pixel matrix-red 550 340 ff0000
expect_pixel matrix-green 660 340 00ff00
expect_pixel center-gap 480 272 081018
echo "GUM 3D direct/matrix texture framebuffer PASS"
