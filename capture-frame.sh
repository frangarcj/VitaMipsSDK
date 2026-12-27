#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
VITA_IP=${VITA_IP:?Set VITA_IP to the address of your PS Vita}
FTP_PORT=${FTP_PORT:-1337}
REMOTE=${REMOTE:-/ux0:/data/VitaMips/ge-frame.ppm}
OUTPUT=${1:-$ROOT/ge-frame.ppm}
VERIFY=${VERIFY:-$ROOT/verify-ge-frame.sh}
TEMP=$OUTPUT.tmp

cleanup()
{
  rm -f "$TEMP"
}
trap cleanup EXIT HUP INT TERM

# One bounded FTP connection, intended after the runner has stopped.
curl --fail --show-error --silent \
  --ftp-method nocwd \
  --connect-timeout 5 --max-time 30 \
  -o "$TEMP" \
  "ftp://$VITA_IP:$FTP_PORT/$REMOTE"

if [ "$(wc -c < "$TEMP" | tr -d ' ')" -ne 1566735 ] ||
   [ "$(dd if="$TEMP" bs=1 count=2 2>/dev/null)" != P6 ]; then
  echo "Invalid 960x544 PPM capture" >&2
  exit 1
fi
mv "$TEMP" "$OUTPUT"
trap - EXIT HUP INT TERM
echo "Captured $OUTPUT"
shasum -a 256 "$OUTPUT"
if [ "$VERIFY" != 0 ]; then
  "$VERIFY" "$OUTPUT"
fi
