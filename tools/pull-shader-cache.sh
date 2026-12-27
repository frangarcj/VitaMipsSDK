#!/bin/sh
# Copies the shaders the console has compiled into runner/vita/shadercache, where the VPK
# picks them up, so a fresh install needs no compiler. Run the samples first: only variants
# that have been drawn exist. One FTP connection at a time.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
IP=${VITA_IP:?Set VITA_IP to the address of your PS Vita}
BASE="ftp://$IP:1337/ux0:/data/VitaMips/shadercache"
OUT="$ROOT/runner/vita/shadercache"
mkdir -p "$OUT"
rm -f "$OUT"/*.gxpc
for name in $(curl -s -m 15 --list-only "$BASE/" | tr -d '\r' | grep '\.gxpc$'); do
  curl -s -m 20 -o "$OUT/$name" "$BASE/$name"
done
ls "$OUT" | wc -l
