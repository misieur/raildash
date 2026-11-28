#!/usr/bin/env bash
# Runs a SHOW_FPS build for <seconds> of emulated time, dumps its dbg_stats block and
# prints the frame-time histogram summary. usage: tools/fpsstat.sh <program.8xp> <outdir> <seconds>
here="$(cd "$(dirname "$0")" && pwd)"; . "$here/env.sh"
prg="$(realpath "$1")"; out=$2; secs=$3
map="${prg%.8xp}.map"
addr=$(awk '/^ +0x[0-9a-f]+ +_dbg_stats$/ {print $1}' "$map")
[ -z "$addr" ] && { echo "no _dbg_stats in $map"; exit 1; }
args=(); for i in $(seq 1 $((secs / 2))); do args+=("delay|2000"); done
rm -rf "$out"; NOSHOT=1 "$here/emu.sh" "$prg" "$out" "delay|3000" "${args[@]}" shot >/dev/null 2>&1
python3 - "$out/test.json" "$addr" <<'PY'
import json, sys
t = json.load(open(sys.argv[1]))
t['sequence'].append('hash|990')
t['hashes']['990'] = {"description": "dbg", "start": sys.argv[2], "size": "182", "expected_CRCs": ["00000000"]}
json.dump(t, open(sys.argv[1], 'w'))
PY
cd "$out" && rm -f failure_hash*; "$AUTOTESTER" -d "$out/test.json" >/dev/null 2>&1
python3 - "$out" <<'PY'
import glob, struct, sys
f = glob.glob(sys.argv[1] + '/failure_hash990_*')[0]
d = open(f, 'rb').read()
v = struct.unpack('<64H2H6H6HH6I', d[:182])
hist, worst_ms, worst_pd, wst, ast = v[:64], v[64], v[65], v[66:72], v[72:78]
slow_n, slow = v[78], v[79:85]
n = sum(hist)
tot = sum(ms * c for ms, c in enumerate(hist))
print("frames %d  avg %.1f fps (%.1f ms)" % (n, 1000 * n / max(tot, 1), tot / max(n, 1)))
for lim in (33, 40, 50):
    over = sum(c for ms, c in enumerate(hist) if ms > lim)
    print("  > %d ms: %d (%.1f%%)" % (lim, over, 100 * over / max(n, 1)))
print("worst %d ms at d=%d  stages(0.1ms logic/wait/restore/objs/player/hud) %s" % (worst_ms, worst_pd, wst))
print("last-window stage averages (0.1 ms):", ast)
print("frames > 40 ms: %d, mean stages (0.1 ms):" % slow_n, [x // max(slow_n, 1) for x in slow])
print("hist:", ' '.join('%d:%d' % (ms, c) for ms, c in enumerate(hist) if c))
PY
