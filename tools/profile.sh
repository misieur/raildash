#!/usr/bin/env bash
# Statistical profiler: runs an emu.sh test directory under gdb and samples the emulated
# eZ80 PC on CEmu's LCD panel events (regular in emulated time), then maps samples to
# program functions. Samples before `start` panel events are discarded.
# usage: tools/profile.sh <testdir> <program.obj> [every_n_events] [skip_events]
. "$(cd "$(dirname "$0")" && pwd)/env.sh"
[ -x "$AUTOTESTER" ] || { echo "cemu-autotester not found: put it on PATH or set AUTOTESTER" >&2; exit 1; }
EVT="${EVT:-lcd_event}"; dir="$(realpath "$1")"; obj="$(realpath "$2")"; every="${3:-7}"; skip="${4:-0}"
cat > "$dir/prof.py" <<PY
import gdb
gdb.execute("set pagination off")
out = open("$dir/samples.txt", "w")
class BP(gdb.Breakpoint):
    k = 0
    def stop(self):
        BP.k += 1
        if BP.k > $skip and BP.k % $every == 0:
            pc = int(gdb.parse_and_eval("*(unsigned int*)((char*)&cpu + 48)")) & 0xFFFFFF
            out.write("%x\n" % pc)
        return False
BP("'$EVT'", internal=True)
gdb.execute("run -d $dir/test.json > /dev/null 2>&1")
out.close()
PY
(cd "$dir" && timeout 3000 gdb -q -batch -x prof.py "$AUTOTESTER" >/dev/null 2>&1)
"$NM" -n "$obj" | awk '$2 ~ /[tT]/ {print $1, $3}' > "$dir/syms.txt"
python3 - "$dir" <<'PY'
import sys, bisect, collections
d = sys.argv[1]
syms = [(int(a, 16), n) for a, n in (l.split() for l in open(d + "/syms.txt"))]
addrs = [a for a, _ in syms]
tot = collections.Counter(); all_ = 0
for l in open(d + "/samples.txt"):
    pc = int(l, 16) & 0xFFFFFF; all_ += 1
    i = bisect.bisect_right(addrs, pc) - 1
    if 0xD1A000 <= pc < 0xD40000 and i >= 0: name = syms[i][1]
    elif pc < 0x400000: name = "flash %02xxxxx" % (pc >> 16)
    else: name = "RAM %06x" % pc
    tot[name] += 1
print(all_, "samples")
for n, c in tot.most_common(30): print("%5.1f%% %s" % (100 * c / max(all_, 1), n))
PY
