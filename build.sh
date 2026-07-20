#!/bin/sh
set -eu

: "${VITASDK:?Set VITASDK to the VitaSDK directory}"
: "${PSPDEV:?Set PSPDEV to the PSP toolchain directory}"

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
SAMPLE=${VITAMIPS_SAMPLE:-triangle}
MSFS_TRUSTED=${VITAMIPS_MSFS_TRUSTED:-0}
GE_ZERO_COPY=${VITAMIPS_GE_ZERO_COPY:-1}
GE_FORMAT_PROBE=${VITAMIPS_GE_FORMAT_PROBE:-0}
case "$SAMPLE" in
  triangle|01-hello-libc|02-libc-heap|03-timer-probe|04-pspsdk-template|05-controller|06-display-vblank|07-vita-native-display|08-msfs|09-kermit-basic|10-upstream-interrupt|11-wavegen|12-threadman|13-audiolib|14-audio-audible|15-gu-triangle|16-gum-indexed|17-gum-perspective|18-gu-primitives|19-gum-screen-primitives|20-gu-composite-layout|21-gu-texture|22-gu-texture-formats|23-gu-lena|24-gu-texture-extended|25-mmu-probe|26-ku1-fault-probe|27-memory-alias-probe|28-cdram-region-lifecycle|29-gu-texture-swizzle|30-gu-texture-mipmap|31-gum-texture-3d|32-gu-alpha-blend|33-gu-alpha-mask|34-gu-stencil|35-gu-call-list|36-gu-signal-stream|37-ge-queue|38-gu-blend-fix|39-service-echo|40-suspend-resume|41-allegrex-clock|42-host-contract) ;;
  *) echo "Unknown VITAMIPS_SAMPLE=$SAMPLE" >&2; exit 2 ;;
esac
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

make -C "$ROOT" test mips
make -C "$ROOT/tools/pcbctool" clean all
make -C "$ROOT/runner/mips" clean SAMPLE="$SAMPLE" \
  MSFS_TRUSTED="$MSFS_TRUSTED"
make -C "$ROOT/runner/mips" check-payload SAMPLE="$SAMPLE" \
  MSFS_TRUSTED="$MSFS_TRUSTED"
if [ "$SAMPLE" = 09-kermit-basic ]; then
  make -C "$ROOT/runner/mips" check-kermit-codegen SAMPLE="$SAMPLE" \
    MSFS_TRUSTED="$MSFS_TRUSTED"
fi
if [ "$SAMPLE" = 25-mmu-probe ]; then
  make -C "$ROOT/runner/mips" check-mmu-probe-codegen SAMPLE="$SAMPLE" \
    MSFS_TRUSTED="$MSFS_TRUSTED"
fi
make -C "$ROOT/runner/mips" all SAMPLE="$SAMPLE" \
  MSFS_TRUSTED="$MSFS_TRUSTED"
PAYLOAD="$ROOT/runner/mips/payload.bin"
PAYLOAD_SIZE=$(wc -c < "$PAYLOAD" | tr -d ' ')
if [ "$PAYLOAD_SIZE" -gt 1048576 ]; then
  echo "MIPS payload is $PAYLOAD_SIZE bytes; PCBC limit is 1 MiB" >&2
  exit 1
fi
"$ROOT/tools/pcbctool/pcbctool" -e "$PAYLOAD"
cp "$PAYLOAD" "$ROOT/runner/vita/res/payload.bin"
cmake -S "$ROOT/runner/vita" -B "$ROOT/build/vita" \
  -DCMAKE_BUILD_TYPE=Release -DVITAMIPS_SAMPLE="$SAMPLE" \
  -DVITAMIPS_MSFS_TRUSTED="$MSFS_TRUSTED" \
  -DVITAMIPS_GE_ZERO_COPY="$GE_ZERO_COPY" \
  -DVITAMIPS_GE_FORMAT_PROBE="$GE_FORMAT_PROBE"
cmake --build "$ROOT/build/vita" --parallel
mkdir -p "$ROOT/dist"
case "$SAMPLE" in
  triangle) NAME=VitaMips-GXM ;;
  01-hello-libc) NAME=VitaMips-hello-libc ;;
  02-libc-heap) NAME=VitaMips-libc-heap ;;
  03-timer-probe) NAME=VitaMips-timer-probe ;;
  04-pspsdk-template) NAME=VitaMips-pspsdk-template ;;
  05-controller) NAME=VitaMips-controller ;;
  06-display-vblank) NAME=VitaMips-display-vblank ;;
  07-vita-native-display) NAME=VitaMips-vita-native-display ;;
  08-msfs) NAME=VitaMips-msfs ;;
  09-kermit-basic) NAME=VitaMips-kermit-basic ;;
  10-upstream-interrupt) NAME=VitaMips-upstream-interrupt ;;
  11-wavegen) NAME=VitaMips-wavegen ;;
  12-threadman) NAME=VitaMips-threadman ;;
  13-audiolib) NAME=VitaMips-audiolib ;;
  14-audio-audible) NAME=VitaMips-audio-audible ;;
  15-gu-triangle) NAME=VitaMips-gu-triangle ;;
  16-gum-indexed) NAME=VitaMips-gum-indexed ;;
  17-gum-perspective) NAME=VitaMips-gum-perspective ;;
  18-gu-primitives) NAME=VitaMips-gu-primitives ;;
  19-gum-screen-primitives) NAME=VitaMips-gum-screen-primitives ;;
  20-gu-composite-layout) NAME=VitaMips-gu-composite-layout ;;
  21-gu-texture) NAME=VitaMips-gu-texture ;;
  22-gu-texture-formats) NAME=VitaMips-gu-texture-formats ;;
  23-gu-lena) NAME=VitaMips-gu-lena ;;
  24-gu-texture-extended) NAME=VitaMips-gu-texture-extended ;;
  25-mmu-probe) NAME=VitaMips-mmu-probe ;;
  26-ku1-fault-probe) NAME=VitaMips-ku1-fault-probe ;;
  27-memory-alias-probe) NAME=VitaMips-memory-alias-probe ;;
  28-cdram-region-lifecycle) NAME=VitaMips-cdram-region-lifecycle ;;
  29-gu-texture-swizzle) NAME=VitaMips-gu-texture-swizzle ;;
  30-gu-texture-mipmap) NAME=VitaMips-gu-texture-mipmap ;;
  31-gum-texture-3d) NAME=VitaMips-gum-texture-3d ;;
  32-gu-alpha-blend) NAME=VitaMips-gu-alpha-blend ;;
  33-gu-alpha-mask) NAME=VitaMips-gu-alpha-mask ;;
  34-gu-stencil) NAME=VitaMips-gu-stencil ;;
  35-gu-call-list) NAME=VitaMips-gu-call-list ;;
  36-gu-signal-stream) NAME=VitaMips-gu-signal-stream ;;
  37-ge-queue) NAME=VitaMips-ge-queue ;;
  38-gu-blend-fix) NAME=VitaMips-gu-blend-fix ;;
  39-service-echo) NAME=VitaMips-service-echo ;;
  40-suspend-resume) NAME=VitaMips-suspend-resume ;;
  41-allegrex-clock) NAME=VitaMips-allegrex-clock ;;
  42-host-contract) NAME=VitaMips-host-contract ;;
esac
cp "$ROOT/build/vita/VitaMips.vpk" "$ROOT/dist/$NAME.vpk"
shasum -a 256 "$ROOT/dist/$NAME.vpk" > "$ROOT/dist/$NAME.vpk.sha256"
echo "Built $ROOT/dist/$NAME.vpk (sample=$SAMPLE)"
