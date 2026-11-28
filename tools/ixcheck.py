#!/usr/bin/env python3
"""Scans an objdump of the program for the ez80-clang miscompile where IX (frame pointer)
is popped from an arbitrary value mid-function. usage: ixcheck.py dis.txt"""
import re
import sys

lines = open(sys.argv[1]).read().split('\n')
func, fp, bad = None, False, []
for i, l in enumerate(lines):
    m = re.match(r'^[0-9a-f]+ <(\w+)>:', l)
    if m:
        func, fp = m.group(1), False
        continue
    ins = l.split('\t')[-1].strip() if '\t' in l else ''
    if ins.startswith('add ix,sp'):
        fp = True
    if fp and ins == 'pop ix':
        prev = lines[i - 1].split('\t')[-1].strip() if '\t' in lines[i - 1] else ''
        # the miscompile shape: "push hl/de/bc ; pop ix" while IX is the frame pointer
        if prev in ('push hl', 'push de', 'push bc', 'push iy'):
            bad.append(func)
print("suspicious:", sorted(set(bad)) or "none")
sys.exit(1 if bad else 0)
