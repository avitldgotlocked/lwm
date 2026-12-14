#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SIZE=1280x800
CONFIG="$ROOT/data/init.lua"
CLIENTS=2
MONITORS=1
DEBUG=0
VERBOSE=0
MODKEY=""
WRAP=()
CLIENT="${LWM_TEST_CLIENT:-xterm}"

usage() {
	cat <<'USAGE'
Run lwm nested inside Xephyr for testing.

  scripts/xephyr.sh [options]

  -s, --size WxH       Xephyr screen size (default 1280x800)
  -c, --config FILE    lwm config (default: ./data/init.lua)
  -n, --clients N      number of test terminals to open (default 2)
  -m, --monitors N     split the screen into N side-by-side fake monitors
                       (xrandr --setmonitor), to test multi-monitor setups
  -a, --alt            use Alt (Mod1) as the modifier instead of Super, handy
                       when the host desktop swallows the Super key
  -S, --super          use Super (Mod4) as the modifier (the default)
  -d, --debug          build and run ./lwm-debug (sanitizers if available)
  -v, --verbose        pass -d to lwm (debug logging)
      --gdb            run lwm under gdb
      --valgrind       run lwm under valgrind
  -h, --help           show this help

Environment: LWM_TEST_CLIENT (default: xterm) is the program launched as a
test window. Inside Xephyr, Ctrl+Shift grabs/releases keyboard and mouse.
USAGE
}

while [ $# -gt 0 ]; do
	case "$1" in
	-s|--size)    SIZE="$2"; shift 2 ;;
	-c|--config)  CONFIG="$2"; shift 2 ;;
	-n|--clients) CLIENTS="$2"; shift 2 ;;
	-m|--monitors) MONITORS="$2"; shift 2 ;;
	-a|--alt)     MODKEY=Mod1; shift ;;
	-S|--super)   MODKEY=Mod4; shift ;;
	-d|--debug)   DEBUG=1; shift ;;
	-v|--verbose) VERBOSE=1; shift ;;
	--gdb)        WRAP=(gdb -q -ex run --args); shift ;;
	--valgrind)   WRAP=(valgrind --leak-check=full --track-origins=yes); shift ;;
	-h|--help)    usage; exit 0 ;;
	*)            echo "unknown option: $1" >&2; usage >&2; exit 1 ;;
	esac
done

command -v Xephyr >/dev/null || {
	echo "Xephyr not found. Install it (Fedora: xorg-x11-server-Xephyr, Debian: xserver-xephyr, Arch: xorg-server-xephyr)." >&2
	exit 1
}

if [ "$DEBUG" -eq 1 ]; then
	make -C "$ROOT" -s debug
	BIN="$ROOT/lwm-debug"
else
	make -C "$ROOT" -s
	BIN="$ROOT/lwm"
fi

D=1
while [ -e "/tmp/.X11-unix/X$D" ] || [ -e "/tmp/.X$D-lock" ]; do
	D=$((D + 1))
done

Xephyr ":$D" -ac -br -noreset -resizeable -screen "$SIZE" -title "lwm test (:$D)" \
	>/dev/null 2>&1 &
XEPHYR_PID=$!

cleanup() {
	kill "$XEPHYR_PID" 2>/dev/null || true
	wait "$XEPHYR_PID" 2>/dev/null || true
}
trap cleanup EXIT INT TERM

for _ in $(seq 50); do
	[ -e "/tmp/.X11-unix/X$D" ] && break
	sleep 0.1
done
if [ ! -e "/tmp/.X11-unix/X$D" ]; then
	echo "Xephyr failed to start on :$D" >&2
	exit 1
fi

export DISPLAY=":$D"
ARGS=(-c "$CONFIG")
[ -n "$MODKEY" ] && export LWM_MODKEY="$MODKEY"
[ "$VERBOSE" -eq 1 ] && ARGS+=(-d)

if [ "$MONITORS" -gt 1 ]; then
	command -v xrandr >/dev/null || { echo "-m needs xrandr" >&2; exit 1; }
	(
		sleep 0.4
		W=${SIZE%x*}; H=${SIZE#*x}; MW=$((W / MONITORS))
		for i in $(seq 0 $((MONITORS - 1))); do
			OUT=none; [ "$i" -eq 0 ] && OUT=default
			xrandr --setmonitor "fake$i" "$MW/$((MW * 254 / 960))x$H/$((H * 254 / 960))+$((i * MW))+0" "$OUT" 2>/dev/null
		done
	) &
fi

if [ "$CLIENTS" -gt 0 ] && command -v "$CLIENT" >/dev/null; then
	(
		sleep 0.5
		for i in $(seq "$CLIENTS"); do
			if [ "$(basename "$CLIENT")" = xterm ]; then
				"$CLIENT" -title "test window $i" >/dev/null 2>&1 &
			else
				"$CLIENT" >/dev/null 2>&1 &
			fi
			sleep 0.2
		done
	) &
fi

MOD="${MODKEY:-Mod4}"
cat <<EOF
lwm running on DISPLAY=:$D (Mod = $MOD, $MONITORS monitor(s))
  Mod+Shift+Return terminal    Mod+q        close
  Mod+Tab     next window      Mod+m        maximize
  Mod+n       iconify          Mod+s        shade
  Mod+Shift+r reload config    Mod+Shift+e  quit
  Drag title to move, drag border to resize, Mod+drag anywhere.
  Run 'DISPLAY=:$D $ROOT/lwm -r' to reload from outside.
EOF

set +e
"${WRAP[@]}" "$BIN" "${ARGS[@]}"
STATUS=$?
echo "lwm exited with status $STATUS"
exit "$STATUS"
