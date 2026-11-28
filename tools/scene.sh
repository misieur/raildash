#!/usr/bin/env bash
# Builds TESTSCENE=<n> with SHOW_FPS, runs it ~8 s and screenshots both buffers to
# <outdir>/shot1_{a,b}.png (+ g.png side by side). usage: tools/scene.sh <n> <outdir> [cflags]
here="$(cd "$(dirname "$0")" && pwd)"; cd "$here/.."
. tools/env.sh
make clean >/dev/null; make NAME=RDTEST CFLAGS="-Wall -Wextra -O2 -DSHOW_FPS -DTESTSCENE=$1 $3" 2>&1 | grep -E "error|success"
rm -rf "$2"; tools/emu.sh bin/RDTEST.8xp "$2" "delay|3000" "delay|2500" "delay|2500" shot >/dev/null 2>&1
ffmpeg -v error -y -i "$2/shot1_a.png" -i "$2/shot1_b.png" -filter_complex hstack "$2/g.png"
