#!/bin/sh
set -eu

: "${VITASDK:?Set VITASDK to the VitaSDK directory}"
: "${PSPDEV:?Set PSPDEV to the PSP toolchain directory}"

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
SAMPLE=${VITAMIPS_SAMPLE:-triangle}
MSFS_TRUSTED=${VITAMIPS_MSFS_TRUSTED:-0}
GE_ZERO_COPY=${VITAMIPS_GE_ZERO_COPY:-1}
GE_FORMAT_PROBE=${VITAMIPS_GE_FORMAT_PROBE:-0}
PAYLOAD_FROM_FILE=${VITAMIPS_PAYLOAD_FROM_FILE:-0}
RUN_SECONDS=${VITAMIPS_RUN_SECONDS:-0}
PAYLOAD_ONLY=${VITAMIPS_PAYLOAD_ONLY:-0}
# Each sample directory carries a sample.mk manifest; its presence is the
# allowlist and its keys drive the rest of this script.
MANIFEST="$ROOT/samples/$SAMPLE/sample.mk"
if [ ! -f "$MANIFEST" ]; then
  echo "Unknown VITAMIPS_SAMPLE=$SAMPLE; valid samples:" >&2
  for m in "$ROOT"/samples/*/sample.mk; do
    printf '  %s\n' "$(basename "$(dirname "$m")")" >&2
  done
  exit 2
fi
manifest_get()
{
  sed -n "s/^$1[[:space:]]*:=[[:space:]]*//p" "$MANIFEST"
}
NAME=$(manifest_get SAMPLE_NAME)
FEATURES=$(manifest_get SAMPLE_FEATURES)
CHECKS=$(manifest_get SAMPLE_CHECKS)
if [ -z "$NAME" ]; then
  echo "$MANIFEST must define SAMPLE_NAME" >&2
  exit 2
fi
case "$MSFS_TRUSTED" in
  0|1) ;;
  *) echo "VITAMIPS_MSFS_TRUSTED must be 0 or 1" >&2; exit 2 ;;
esac
case "$GE_ZERO_COPY" in
  0|1) ;;
  *) echo "VITAMIPS_GE_ZERO_COPY must be 0 or 1" >&2; exit 2 ;;
esac
case "$GE_FORMAT_PROBE" in
  0|1) ;;
  *) echo "VITAMIPS_GE_FORMAT_PROBE must be 0 or 1" >&2; exit 2 ;;
esac
case "$PAYLOAD_FROM_FILE" in
  0|1) ;;
  *) echo "VITAMIPS_PAYLOAD_FROM_FILE must be 0 or 1" >&2; exit 2 ;;
esac
case "$PAYLOAD_ONLY" in
  0|1) ;;
  *) echo "VITAMIPS_PAYLOAD_ONLY must be 0 or 1" >&2; exit 2 ;;
esac

make -C "$ROOT" test mips
make -C "$ROOT/tools/pcbctool" clean all
make -C "$ROOT/runner/mips" clean SAMPLE="$SAMPLE" \
  MSFS_TRUSTED="$MSFS_TRUSTED"
make -C "$ROOT/runner/mips" check-payload SAMPLE="$SAMPLE" \
  MSFS_TRUSTED="$MSFS_TRUSTED"
for CHECK in $CHECKS; do
  make -C "$ROOT/runner/mips" "$CHECK" SAMPLE="$SAMPLE" \
    MSFS_TRUSTED="$MSFS_TRUSTED"
done
make -C "$ROOT/runner/mips" all SAMPLE="$SAMPLE" \
  MSFS_TRUSTED="$MSFS_TRUSTED"
PAYLOAD="$ROOT/runner/mips/payload.bin"
PAYLOAD_SIZE=$(wc -c < "$PAYLOAD" | tr -d ' ')
if [ "$PAYLOAD_SIZE" -gt 1966080 ]; then
  echo "MIPS payload is $PAYLOAD_SIZE bytes; window limit is 0x1e0000" >&2
  exit 1
fi
"$ROOT/tools/pcbctool/pcbctool" -e "$PAYLOAD"
# Payload-only mode: the encrypted artifact is the deliverable. A runner
# built with VITAMIPS_PAYLOAD_FROM_FILE loads it from ux0:data/VitaMips/,
# so MIPS iteration needs no CMake/VPK stage at all.
if [ "$PAYLOAD_ONLY" = 1 ]; then
  mkdir -p "$ROOT/dist"
  cp "$PAYLOAD" "$ROOT/dist/$NAME-payload.bin"
  echo "Built $ROOT/dist/$NAME-payload.bin (sample=$SAMPLE, payload only)"
  exit 0
fi
cp "$PAYLOAD" "$ROOT/runner/vita/res/payload.bin"
cmake -S "$ROOT/runner/vita" -B "$ROOT/build/vita" \
  -DCMAKE_BUILD_TYPE=Release -DVITAMIPS_SAMPLE="$SAMPLE" \
  -DVITAMIPS_FEATURES="$FEATURES" \
  -DVITAMIPS_MSFS_TRUSTED="$MSFS_TRUSTED" \
  -DVITAMIPS_GE_ZERO_COPY="$GE_ZERO_COPY" \
  -DVITAMIPS_GE_FORMAT_PROBE="$GE_FORMAT_PROBE" \
  -DVITAMIPS_PAYLOAD_FROM_FILE="$PAYLOAD_FROM_FILE" \
  -DVITAMIPS_RUN_SECONDS="$RUN_SECONDS" \
  -DVITAMIPS_RAZOR="${VITAMIPS_RAZOR:-}"
cmake --build "$ROOT/build/vita" --parallel
mkdir -p "$ROOT/dist"
cp "$ROOT/build/vita/VitaMips.vpk" "$ROOT/dist/$NAME.vpk"
shasum -a 256 "$ROOT/dist/$NAME.vpk" > "$ROOT/dist/$NAME.vpk.sha256"
echo "Built $ROOT/dist/$NAME.vpk (sample=$SAMPLE)"
