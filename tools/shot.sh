#!/bin/sh
# shot.sh OUT_DIR SECONDS... : run the dev build under XWayland and save a capture of the game window at
# each listed time (seconds since launch) as OUT_DIR/shot_<t>.png. Window focus doesn't matter.
# SUPERMAN64_INPUT_SCRIPT is passed through, so scripted input can drive the game to a scene.
cd "$(dirname "$0")/.." || exit 1
out="$1"; shift
mkdir -p "$out"
last=0
for t in "$@"; do last=$t; done
SDL_VIDEODRIVER=x11 timeout $((last + 5)) ./build/Superman64Recompiled roms/baserom.eu.z64 > build/run.log 2>&1 &
start=$(date +%s)
sleep 3
win=$(grep -o '^X11 window: 0x[0-9a-f]*' build/run.log | awk '{print $3}')
[ -n "$win" ] || { echo "no X11 window id in build/run.log"; exit 1; }
for t in "$@"; do
    now=$(date +%s)
    [ $((start + t)) -gt "$now" ] && sleep $((start + t - now))
    import -window "$win" "$out/shot_$t.png" 2>/dev/null && echo "$out/shot_$t.png"
done
wait
