#!/usr/bin/env bash
# Headless emulator run: builds a test JSON from a key sequence, runs cemu-autotester in
# debug mode and converts each VRAM dump to PNG.
# usage: tools/emu.sh <program.8xp> <outdir> <seq-item>...   (seq items like "delay|500" "key|up" "shot")
set -e
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/.." && pwd)"
. "$here/env.sh"
[ -x "$AUTOTESTER" ] || { echo "cemu-autotester not found: put it on PATH or set AUTOTESTER" >&2; exit 1; }
prg="$(realpath "$1")"; out="$2"; shift 2
mkdir -p "$out"; out="$(realpath "$out")"
rom="${ROM:?set ROM to your calculator ROM dump}"; rom="$(realpath "$rom")"
clibs="${CLIBS:-$root/clibs.8xg}"; [ -f "$clibs" ] || clibs="$root/../clibs.8xg"
[ -f "$clibs" ] || { echo "clibs.8xg not found: set CLIBS to the CE C libraries bundle" >&2; exit 1; }
seq='"delay|1000","key|clear","key|2nd","key|cos","delay|1200","key|2","delay|1500","key|clear","key|clear","action|launch"'; [ -n "$NOLAUNCH" ] && seq='"delay|100"'
for s in "$@"; do
  if [ "$s" = shot ]; then
    n=$((n+1)); seq="$seq,\"hash|$n\",\"hash|$((n+500))\""
    hashes="$hashes${hashes:+,}\"$n\":{\"description\":\"shot$n\",\"start\":\"vram_start\",\"size\":\"153600\",\"expected_CRCs\":[\"00000000\"]}"
    seq="$seq,\"hash|$((n+800))\""
    hashes="$hashes,\"$((n+800))\":{\"description\":\"lcd$n\",\"start\":\"0xE30010\",\"size\":\"3\",\"expected_CRCs\":[\"00000000\"]}"
    hashes="$hashes,\"$((n+500))\":{\"description\":\"pal$n\",\"start\":\"0xE30200\",\"size\":\"512\",\"expected_CRCs\":[\"00000000\"]}"
  else seq="$seq,\"$s\""; fi
done
name="$(basename "$prg" .8xp)"
cat > "$out/test.json" <<J
{"rom":"$rom","transfer_files":["$(realpath "$clibs")","$prg"],
 "target":{"name":"$name","isASM":false},"sequence":[$seq],"hashes":{$hashes}}
J
cd "$out"; rm -f failure_hash*_dump.bin
"$AUTOTESTER" -d "$out/test.json" 2>&1 | grep -E "Hash|Error|Autotest" | grep -v "did not match" || true
for i in $(seq 1 $n); do
  f=$(ls failure_hash${i}_num*_dump.bin 2>/dev/null | head -1); p=$(ls failure_hash$((i+500))_num*_dump.bin 2>/dev/null | head -1)
  [ -f "$p" ] && mv "$p" "$out/pal$i.bin"
  l=$(ls failure_hash$((i+800))_num*_dump.bin 2>/dev/null | head -1)
  [ -f "$l" ] && mv "$l" "$out/lcd$i.bin"
  [ -f "$f" ] && python3 "$here/shot.py" "$f" "$out/shot$i" "$out/pal$i.bin" && mv "$f" "$out/shot$i.bin"
  # shot$i.png: the buffer the LCD was showing
  if [ -f "$out/lcd$i.bin" ]; then
    b=$(python3 -c "import sys; d=open(sys.argv[1],'rb').read(); print('b' if (d[0]|d[1]<<8|d[2]<<16) != 0xD40000 else 'a')" "$out/lcd$i.bin")
    cp "$out/shot${i}_$b.png" "$out/shot$i.png"
  fi
done
ls "$out"/*.png 2>/dev/null
