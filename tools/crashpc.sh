#!/usr/bin/env bash
# Re-runs an emu.sh test directory under gdb and reports the eZ80 registers + function at the first NMI.
# usage: tools/crashpc.sh <testdir>     (needs bin/RAILDASH.obj from the same build)
. "$(cd "$(dirname "$0")" && pwd)/env.sh"
[ -x "$AUTOTESTER" ] || { echo "cemu-autotester not found: put it on PATH or set AUTOTESTER" >&2; exit 1; }
dir="$(realpath "$1")"; root="$(cd "$(dirname "$0")/.." && pwd)"
cat > "$dir/gdbcmds" <<G
set pagination off
break cpu_nmi
run -d $dir/test.json > /dev/null
x/14wx &cpu
quit
G
out=$(cd "$dir" && timeout 120 gdb -q -batch -x gdbcmds "$AUTOTESTER" 2>&1 | grep "<cpu")
[ -z "$out" ] && { echo "no NMI"; exit 0; }
echo "$out"
pc=$(echo "$out" | grep 'cpu+48' | awk '{print $3}' | sed 's/^0x00//')
"$OBJDUMP" -d -m ez80-adl "${OBJ:-$root/bin/RAILDASH.obj}" > "$dir/dis.txt"
n=$(grep -n "^  $pc:" "$dir/dis.txt" | cut -d: -f1)
echo "PC=$pc in $(awk -v n=$n 'NR<=n && /^[0-9a-f]+ </ {l=$2} NR==n {print l; exit}' "$dir/dis.txt")"
sed -n "$((n-12)),$((n+1))p" "$dir/dis.txt" | cut -c1-72
