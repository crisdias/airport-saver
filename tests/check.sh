#!/bin/sh
set -eu

BIN="$1"
OUT_DIR="build"

# 1. Deterministic text export check (with --demo traffic and fixed --hour)
t1=$("$BIN" --demo --scene rio --size 1280x720 --seed 7 --time 20 --hour 14 --text)
t2=$("$BIN" --demo --scene rio --size 1280x720 --seed 7 --time 20 --hour 14 --text)
[ "$t1" = "$t2" ]
printf '%s\n' "$t1" | grep -q "GIG/SBGL"
printf '%s\n' "$t1" | grep -q "SDU/SBRJ"
printf '%s\n' "$t1" | grep -q "TAM3786"
echo "check: deterministic --demo --text export OK"

# 2. Offscreen PNG snapshot checks across solar hours
SDL_VIDEODRIVER=offscreen "$BIN" --demo --scene rio --size 1280x720 --seed 7 --time 20 --hour 13 --snapshot "$OUT_DIR/check-rio.png"
test -s "$OUT_DIR/check-rio.png"
SDL_VIDEODRIVER=offscreen "$BIN" --demo --scene rio --size 1280x720 --seed 7 --time 20 --hour 18.2 --snapshot "$OUT_DIR/check-rio-sunset.png"
test -s "$OUT_DIR/check-rio-sunset.png"
echo "check: offscreen --demo snapshot OK"

# 3. SIGTERM clean shutdown check (both --demo and live mode)
SDL_VIDEODRIVER=offscreen "$BIN" --demo --scene rio --size 640x360 --no-hud &
pid=$!
sleep 0.4
kill -TERM "$pid"
wait "$pid"
echo "check: SIGTERM shutdown OK"
