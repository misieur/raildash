#!/usr/bin/env bash
# Disassembles a build and scans it for the ez80-clang IX miscompile (see ixcheck.py).
# usage: tools/ixcheck.sh [program.obj]   (default: bin/RAILDASH.obj)
here="$(cd "$(dirname "$0")" && pwd)"; . "$here/env.sh"
obj="${1:-$here/../bin/RAILDASH.obj}"
dis="$(mktemp)"; trap 'rm -f "$dis"' EXIT
"$OBJDUMP" -d -m ez80-adl "$obj" > "$dis" && python3 "$here/ixcheck.py" "$dis"
