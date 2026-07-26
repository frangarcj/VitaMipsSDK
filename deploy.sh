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
# PAYLOAD_ONLY=1 uploads only the pcbctool-encrypted MIPS payload to
# ux0:data/VitaMips/payload.bin and relaunches; it requires a runner already
# installed from a VITAMIPS_PAYLOAD_FROM_FILE=1 build.
PAYLOAD_ONLY=${PAYLOAD_ONLY:-0}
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
# A sample is valid when its directory carries a sample.mk manifest; the
# manifest also declares the deterministic hardware assertion checked below.
MANIFEST="$ROOT/samples/$SAMPLE/sample.mk"
if [ ! -f "$MANIFEST" ]; then
  echo "Unknown sample '$SAMPLE'; pass a sample name, not a VPK path." >&2
  exit 2
fi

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
  if [ "$PAYLOAD_ONLY" = 1 ]; then
    echo "Building payload for sample $SAMPLE..."
    VITAMIPS_PAYLOAD_ONLY=1 VITAMIPS_SAMPLE="$SAMPLE" "$ROOT/build.sh"
  else
    echo "Building sample $SAMPLE..."
    VITAMIPS_SAMPLE="$SAMPLE" "$ROOT/build.sh"
  fi
fi

if [ "$PAYLOAD_ONLY" = 1 ]; then
  NAME=$(sed -n 's/^SAMPLE_NAME[[:space:]]*:=[[:space:]]*//p' "$MANIFEST")
  UPLOAD_SRC="$ROOT/dist/$NAME-payload.bin"
  UPLOAD_DST="ftp://$VITA_IP:$FTP_PORT//ux0:/data/VitaMips/payload.bin"
else
  UPLOAD_SRC="$EBOOT"
  UPLOAD_DST="ftp://$VITA_IP:$FTP_PORT//ux0:/app/$TITLE_ID/eboot.bin"
fi
if [ ! -f "$UPLOAD_SRC" ]; then
  echo "Missing upload artifact: $UPLOAD_SRC" >&2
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

echo "Uploading $(wc -c < "$UPLOAD_SRC" | tr -d ' ') bytes to $VITA_IP..."
# One FTP connection only. No probes, listings, downloads, or retries: the
# Vita FTP service is serial and a stuck auxiliary connection can block it.
curl --fail --show-error --silent \
  --ftp-method nocwd \
  --connect-timeout 5 --max-time 30 \
  -T "$UPLOAD_SRC" \
  "$UPLOAD_DST" &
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
if ! grep -aE '\[VitaMips\]|\[MIPS\]' "$LOG" 2>/dev/null; then
  echo "WARNING: launch was accepted, but no VitaMips diagnostics were captured." >&2
  exit 2
fi

# Samples with a deterministic hardware assertion must not be reported as a
# successful deployment merely because the process produced some output. The
# assertion regex is the sample.mk SAMPLE_EXPECTED value, taken verbatim.
EXPECTED=$(sed -n 's/^SAMPLE_EXPECTED[[:space:]]*:=[[:space:]]*//p' "$MANIFEST")
if [ -n "$EXPECTED" ] && ! grep -aE "$EXPECTED" "$LOG" >/dev/null; then
  echo "Hardware regression failed for sample $SAMPLE." >&2
  exit 3
fi
# TFLUSH-generation keying (commit ad33c8e): every TFLUSH forces one lookup
# miss, so this sample's ten TFLUSH-then-draw sequences are ten misses, zero
# hits. Validated on hardware 2026-07-26. Misses whose source bytes are
# unchanged are since satisfied by content-hash revalidation instead of a
# full restage; that count is appended as revalidated=N after the pinned
# fields and is deliberately not asserted here until hardware establishes
# the sample's expected value.
if [ "$SAMPLE" = 24-gu-texture-extended ] &&
   ! grep -aE '\[VitaMips\] GE texture cache: hits=0 misses=10 resets=0' \
      "$LOG" >/dev/null; then
  echo "Hardware texture-cache regression failed for sample $SAMPLE." >&2
  exit 3
fi
