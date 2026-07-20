#!/bin/sh
set -eu

# Safe VitaMips deploy loop. Every network child is tracked and terminated by
# cleanup, and a lock prevents concurrent FTP/debug sessions.
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
VITA_IP=${VITA_IP:-192.168.0.30}
TITLE_ID=${TITLE_ID:-VITAMIPS0}
FTP_PORT=${FTP_PORT:-1337}
COMPANION_PORT=${COMPANION_PORT:-1338}
DEBUG_PORT=${DEBUG_PORT:-8080}
CAPTURE_SECONDS=${CAPTURE_SECONDS:-15}
PRELAUNCH_SECONDS=${PRELAUNCH_SECONDS:-12}
POST_UPLOAD_SECONDS=${POST_UPLOAD_SECONDS:-3}
BUILD=${BUILD:-1}
LAUNCH=${LAUNCH:-1}
STOP_FIRST=${STOP_FIRST:-1}
SAMPLE=${1:-${VITAMIPS_SAMPLE:-triangle}}
EBOOT=${EBOOT:-$ROOT/build/vita/eboot.bin}
LOG=${LOG:-$ROOT/vita-debug.log}
LOCK_DIR=${TMPDIR:-/tmp}/vitamips-deploy.lock

FTP_PID=
LISTENER_PID=
CMD_PID=

if [ "$#" -gt 1 ]; then
  echo "usage: $0 [sample-name]" >&2
  exit 2
fi
case "$SAMPLE" in
  triangle|01-hello-libc|02-libc-heap|03-timer-probe|04-pspsdk-template|05-controller|06-display-vblank|07-vita-native-display|08-msfs|09-kermit-basic|10-upstream-interrupt|11-wavegen|12-threadman|13-audiolib|14-audio-audible|15-gu-triangle|16-gum-indexed|17-gum-perspective|18-gu-primitives|19-gum-screen-primitives|20-gu-composite-layout|21-gu-texture|22-gu-texture-formats|23-gu-lena|24-gu-texture-extended|25-mmu-probe|26-ku1-fault-probe|27-memory-alias-probe|28-cdram-region-lifecycle|29-gu-texture-swizzle|30-gu-texture-mipmap|31-gum-texture-3d|32-gu-alpha-blend|33-gu-alpha-mask|34-gu-stencil|35-gu-call-list|36-gu-signal-stream|37-ge-queue|38-gu-blend-fix|39-service-echo|40-suspend-resume|41-allegrex-clock|42-host-contract) ;;
  *)
    echo "Unknown sample '$SAMPLE'; pass a sample name, not a VPK path." >&2
    exit 2
    ;;
esac

cleanup()
{
  trap - EXIT
  for pid in "$FTP_PID" "$CMD_PID" "$LISTENER_PID"; do
    [ -n "$pid" ] || continue
    kill -TERM "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true
  done
  rm -rf "$LOCK_DIR"
}
on_signal()
{
  exit 130
}
trap cleanup EXIT
trap on_signal HUP INT TERM

if ! mkdir "$LOCK_DIR" 2>/dev/null; then
  old_pid=$(sed -n '1p' "$LOCK_DIR/pid" 2>/dev/null || true)
  if [ -n "$old_pid" ] && kill -0 "$old_pid" 2>/dev/null; then
    echo "Another VitaMips deployment (pid $old_pid) owns $LOCK_DIR" >&2
    exit 1
  fi
  rm -rf "$LOCK_DIR"
  if ! mkdir "$LOCK_DIR" 2>/dev/null; then
    echo "Could not acquire deployment lock $LOCK_DIR" >&2
    exit 1
  fi
fi
echo $$ > "$LOCK_DIR/pid"

if [ "$BUILD" = 1 ]; then
  : "${VITASDK:=/usr/local/vitasdk}"
  : "${PSPDEV:=$HOME/pspdev}"
  export VITASDK PSPDEV
  echo "Building sample $SAMPLE..."
  VITAMIPS_SAMPLE="$SAMPLE" "$ROOT/build.sh"
fi

if [ ! -f "$EBOOT" ]; then
  echo "Missing eboot: $EBOOT" >&2
  exit 1
fi

if [ "$LAUNCH" = 1 ] && [ "$STOP_FIRST" = 1 ]; then
  echo "Stopping only $TITLE_ID..."
  printf 'kill %s\n' "$TITLE_ID" | \
    nc -w 5 "$VITA_IP" "$COMPANION_PORT" >/dev/null &
  CMD_PID=$!
  if ! wait "$CMD_PID"; then
    CMD_PID=
    echo "VitaCompanion kill command failed; upload cancelled." >&2
    exit 1
  fi
  CMD_PID=
  echo "Waiting $PRELAUNCH_SECONDS seconds for SceCompat teardown..."
  sleep "$PRELAUNCH_SECONDS"
fi

echo "Uploading $(wc -c < "$EBOOT" | tr -d ' ') bytes to $VITA_IP..."
# One FTP connection only. No probes, listings, downloads, or retries: the
# Vita FTP service is serial and a stuck auxiliary connection can block it.
curl --fail --show-error --silent \
  --ftp-method nocwd \
  --connect-timeout 5 --max-time 30 \
  -T "$EBOOT" \
  "ftp://$VITA_IP:$FTP_PORT//ux0:/app/$TITLE_ID/eboot.bin" &
FTP_PID=$!
if ! wait "$FTP_PID"; then
  FTP_PID=
  echo "Upload failed or timed out; nothing will be launched." >&2
  exit 1
fi
FTP_PID=
echo "Upload completed."

# Give AppMgr/FTP time to close the replaced SELF before launch. Without this,
# the next start can observe the previous executable generation.
sleep "$POST_UPLOAD_SECONDS"

if [ "$LAUNCH" != 1 ]; then
  exit 0
fi

: > "$LOG"
# Keep the one managed listener alive across the old CatLog disconnect and the
# newly launched process connecting. cleanup still owns and terminates it.
nc -k -l "$DEBUG_PORT" > "$LOG" 2>&1 &
LISTENER_PID=$!
sleep 1
if ! kill -0 "$LISTENER_PID" 2>/dev/null; then
  echo "Could not start debug listener on port $DEBUG_PORT." >&2
  exit 1
fi

echo "Debug listener ready on $DEBUG_PORT; launching $TITLE_ID..."
printf 'launch %s\n' "$TITLE_ID" | \
  nc -w 5 "$VITA_IP" "$COMPANION_PORT" &
CMD_PID=$!
if ! wait "$CMD_PID"; then
  CMD_PID=
  echo "VitaCompanion launch command failed." >&2
  exit 1
fi
CMD_PID=

echo "Capturing debug output for $CAPTURE_SECONDS seconds..."
sleep "$CAPTURE_SECONDS"
kill -TERM "$LISTENER_PID" 2>/dev/null || true
wait "$LISTENER_PID" 2>/dev/null || true
LISTENER_PID=

echo "Debug log: $LOG"
if ! rg -a '\[VitaMips\]|\[MIPS\]' "$LOG" 2>/dev/null; then
  echo "WARNING: launch was accepted, but no VitaMips diagnostics were captured." >&2
  exit 2
fi

# Samples with a deterministic hardware assertion must not be reported as a
# successful deployment merely because the process produced some output.
case "$SAMPLE" in
  04-pspsdk-template)
    EXPECTED='\[MIPS\] Hello World'
    ;;
  06-display-vblank)
    EXPECTED='\[MIPS\] vblank .* PASS'
    ;;
  08-msfs)
    EXPECTED='\[MIPS\] MSFS round trip PASS:'
    ;;
  09-kermit-basic)
    EXPECTED='\[MIPS\] Kermit ping PASS'
    ;;
  10-upstream-interrupt)
    EXPECTED='\[MIPS\] upstream interrupt PASS'
    ;;
  11-wavegen)
    EXPECTED='\[MIPS\] wavegen audio PASS'
    ;;
  12-threadman)
    EXPECTED='\[MIPS\] events=.* PASS'
    ;;
  13-audiolib)
    EXPECTED='\[MIPS\] src=.* PASS'
    ;;
  14-audio-audible)
    EXPECTED='\[MIPS\] callbacks=.* audible audio PASS'
    ;;
  15-gu-triangle)
    EXPECTED='\[MIPS\] GU list bytes=.* PASS'
    ;;
  16-gum-indexed)
    EXPECTED='\[MIPS\] GUM indexed list bytes=.* PASS'
    ;;
  17-gum-perspective)
    EXPECTED='\[MIPS\] GUM perspective list bytes=.* PASS'
    ;;
  18-gu-primitives)
    EXPECTED='\[MIPS\] GU primitive gallery bytes=.* PASS'
    ;;
  19-gum-screen-primitives)
    EXPECTED='\[MIPS\] GUM projected primitives bytes=.* PASS'
    ;;
  20-gu-composite-layout)
    EXPECTED='\[MIPS\] GU composite layout bytes=.* PASS'
    ;;
  21-gu-texture)
    EXPECTED='\[MIPS\] GU texture bytes=.* PASS'
    ;;
  22-gu-texture-formats)
    EXPECTED='\[MIPS\] GU texture formats bytes=.* PASS'
    ;;
  23-gu-lena)
    EXPECTED='\[MIPS\] GU Lena bytes=.* PASS'
    ;;
  24-gu-texture-extended)
    EXPECTED='\[MIPS\] GU extended texture formats bytes=.* PASS'
    ;;
  25-mmu-probe)
    EXPECTED='\[MIPS\] no programmable TLB PASS'
    ;;
  26-ku1-fault-probe)
    EXPECTED='\[VitaMips\] MIPS exception: count=1 code=7 cause=0000001c epc=[0-9a-f]+ badvaddr=[0-9a-f]+'
    ;;
  27-memory-alias-probe)
    EXPECTED='\[MIPS\] memory aliases and rollback PASS'
    ;;
  28-cdram-region-lifecycle)
    EXPECTED='\[MIPS\] CDRAM overlapping region lifecycle PASS'
    ;;
  29-gu-texture-swizzle)
    EXPECTED='\[MIPS\] GU swizzled texture bytes=.* PASS'
    ;;
  30-gu-texture-mipmap)
    EXPECTED='\[MIPS\] GU mipmap bytes=.* PASS'
    ;;
  31-gum-texture-3d)
    EXPECTED='\[MIPS\] GUM 3D texture bytes=.* PASS'
    ;;
  32-gu-alpha-blend)
    EXPECTED='\[MIPS\] GU alpha/blend bytes=.* PASS'
    ;;
  33-gu-alpha-mask)
    EXPECTED='\[MIPS\] GU alpha mask bytes=.* PASS'
    ;;
  34-gu-stencil)
    EXPECTED='\[MIPS\] GU stencil bytes=.* PASS'
    ;;
  35-gu-call-list)
    EXPECTED='\[MIPS\] GU call list bytes=.* PASS'
    ;;
  36-gu-signal-stream)
    EXPECTED='\[MIPS\] GU signal stream bytes=.* PASS'
    ;;
  37-ge-queue)
    EXPECTED='\[MIPS\] GE queue order=.* PASS'
    ;;
  38-gu-blend-fix)
    EXPECTED='\[MIPS\] GU blend fix bytes=.* PASS'
    ;;
  39-service-echo)
    EXPECTED='\[MIPS\] service echo mode=.* PASS'
    ;;
  40-suspend-resume)
    EXPECTED='\[MIPS\] suspend/resume .* PASS'
    ;;
  41-allegrex-clock)
    EXPECTED='\[MIPS\] allegrex clock probe start'
    ;;
  42-host-contract)
    EXPECTED='\[MIPS\] host contract counter mode=.* PASS'
    ;;
  *)
    EXPECTED=
    ;;
esac
if [ -n "$EXPECTED" ] && ! rg -a "$EXPECTED" "$LOG" >/dev/null; then
  echo "Hardware regression failed for sample $SAMPLE." >&2
  exit 3
fi
if [ "$SAMPLE" = 24-gu-texture-extended ] &&
   ! rg -a '\[VitaMips\] GE texture cache: hits=4 misses=6 resets=0' \
      "$LOG" >/dev/null; then
  echo "Hardware texture-cache regression failed for sample $SAMPLE." >&2
  exit 3
fi
