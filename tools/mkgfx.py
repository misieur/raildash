#!/usr/bin/env python3
"""Generates src/gfx.c and src/gfx.h: the palette and all sprites (original pixel art).

Sprites are written as ASCII art below; each character maps to a palette index.
Run from the project root:  python3 tools/mkgfx.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from palette import PALETTE, NAMES, GROUPS  # noqa: E402

KEY = {
    '.': 'TRANSP', 'K': 'BLACK', 'W': 'SHOE', 'w': 'SHOE_DK',
    'H': 'HAT', 'h': 'HAT_DK', 'R': 'HAIR', 'S': 'SKIN', 's': 'SKIN_DK',
    'J': 'JACK', 'j': 'JACK_DK', 'B': 'PACK', 'b': 'PACK_DK',
    'P': 'JEANS', 'p': 'JEANS_DK',
    'D': 'DRONE', 'd': 'DRONE_DK', 'E': 'DRONE_EYE', 'L': 'LAMP',
    'M': 'MAGNET', 'g': 'METAL', 'C': 'BOOTS', 'c': 'BOOTS_DK',
    'U': 'MULT', 'u': 'MULT_LT', 'Q': 'SHIELD', 'q': 'SHIELD_LT',
    'Y': 'COIN', 'y': 'COIN_LT', 'o': 'COIN_DK', 'X': 'WHITE',
}

# --- Player: "Pip", a courier kid in an orange beanie, seen from behind. 16x24.
RUN0 = [
    "......KKKK......",
    ".....KHHHHK.....",
    "....KHHhHHHK....",
    "....KHHHHHhK....",
    "....KhhhhhhK....",
    "....KRRRRRRK....",
    "....KRRRRRRK....",
    ".....KSRRSK.....",
    "...KKJJJJJJKK...",
    "..KJJBBBBBBJJK..",
    "..KJJBbBBbBJJK..",
    ".KJjJBBBBBBJjJK.",
    ".KjKJBbbbbBJKjK.",
    ".KSKJBBBBBBJKSK.",
    "..K.KjBBBBjK.K..",
    "....KjjjjjjK....",
    "....KPPPpPPPK...",
    "....KPPPKPPPK...",
    "....KPPK.KPPK...",
    "....KPPK.KwwK...",
    "....KPPK..KK....",
    "...KWWWK........",
    "...KWwwK........",
    "....KKK.........",
]
RUN1 = [
    "......KKKK......",
    ".....KHHHHK.....",
    "....KHHhHHHK....",
    "....KHHHHHhK....",
    "....KhhhhhhK....",
    "....KRRRRRRK....",
    "....KRRRRRRK....",
    ".....KSRRSK.....",
    "...KKJJJJJJKK...",
    "..KJJBBBBBBJJK..",
    "..KJJBbBBbBJJK..",
    ".KJjJBBBBBBJjJK.",
    ".KjKJBbbbbBJKjK.",
    ".KSKJBBBBBBJKSK.",
    "..K.KjBBBBjK.K..",
    "....KjjjjjjK....",
    "....KPPPpPPPK...",
    "....KPPPKPPPK...",
    "....KPPPKPPPK...",
    "....KPPK.KPPK...",
    "....KPPK.KPPK...",
    "...KWWWK.KWWWK..",
    "...KWwwK.KwwWK..",
    "....KKK...KKK...",
]
JUMP = [
    "......KKKK......",
    ".....KHHHHK.....",
    "....KHHhHHHK....",
    "....KHHHHHhK....",
    ".KK.KhhhhhhK.KK.",
    "KSSKKRRRRRRKKSSK",
    "KjJK.KRRRRK.KJjK",
    ".KJJKKSRRSKKJJK.",
    "..KJJJJJJJJJJK..",
    "...KJBBBBBBJK...",
    "...KJBbBBbBJK...",
    "...KJBBBBBBJK...",
    "...KJBbbbbBJK...",
    "...KJBBBBBBJK...",
    "...KjjjjjjjjK...",
    "...KPPPPPPPPK...",
    "..KPPPpKKpPPPK..",
    "..KPPK....KPPK..",
    "..KWWK....KWWK..",
    "..KwwK....KwwK..",
    "...KK......KK...",
    "................",
    "................",
    "................",
]
ROLL = [
    "................",
    "................",
    "................",
    "................",
    "................",
    "................",
    "................",
    "................",
    ".....KKKKKK.....",
    "...KKHHHHHHKK...",
    "..KHHHHhHHHHHK..",
    ".KJhhhhhhhhhhJK.",
    ".KJBBBBBBBBBBJK.",
    "KJBBbBBBBBBbBBJK",
    "KJBBBBBBBBBBBBJK",
    "KJBBBbbbbbbBBBJK",
    "KJjBBBBBBBBBBjJK",
    "KJjjBBBBBBBBjjJK",
    ".KJjjjPPPPjjjJK.",
    ".KPPPPPPPPPPPPK.",
    "..KWWPPPPPPWWK..",
    "...KKwwKKwwKK...",
    ".....KKKKKK.....",
    "................",
]
# --- Chaser: a hovering patrol drone. 24x12.
DRONE = [
    "KKKKKKK..........KKKKKKK",
    "...KK..............KK...",
    "...KK.....KKKK.....KK...",
    "...KKKKKKKddddKKKKKKK...",
    "......KDDDDDDDDDDDK.....",
    ".....KDDdddddddddDDK....",
    ".....KDdKKKKKKKKKKdDK...",
    ".....KDdKLEEEEEELKdDK...",
    ".....KDdKKKKKKKKKKdDK...",
    "......KDDDDDDDDDDDDK....",
    ".......KKdK....KdKK.....",
    "........KK......KK......",
]
# --- Power-up icons, 12x12.
MAGNET = [
    "............",
    ".KKKK..KKKK.",
    ".KggK..KggK.",
    ".KggK..KggK.",
    ".KMMK..KMMK.",
    ".KMMK..KMMK.",
    ".KMMK..KMMK.",
    ".KMMKKKKMMK.",
    ".KMMMMMMMMK.",
    "..KMMMMMMK..",
    "...KKKKKK...",
    "............",
]
BOOTS = [
    "............",
    "...KKK......",
    "..KCCCK..KK.",
    "..KCCCK.KXK.",
    "..KCcCKKXXK.",
    "..KCCCKXXK..",
    "..KCCCCKK...",
    ".KCCCCCCCKK.",
    ".KCCcCCCCCCK",
    ".KWWWWWWWWWK",
    "..KKKKKKKKK.",
    "............",
]
MULT = [
    ".....KK.....",
    "....KuuK....",
    "....KuUK....",
    "KKKKKUUKKKKK",
    "KuUUUUUUUUUK",
    ".KUUKUUKUUK.",
    "..KUUKKUUK..",
    "..KUUKKUUK..",
    ".KUUUUUUUUK.",
    ".KUUKKKKUUK.",
    "KUUK....KUUK",
    "KKK......KKK",
]
SHIELD = [
    "..KKKKKKKK..",
    ".KqqqqqqQQK.",
    "KqqQQQQQQQQK",
    "KqQQQXXQQQQK",
    "KqQQQXXQQQQK",
    "KqQXXXXXXQQK",
    "KqQXXXXXXQQK",
    ".KQQQXXQQQK.",
    ".KQQQXXQQQK.",
    "..KQQQQQQK..",
    "...KQQQQK...",
    "....KKKK....",
]
COIN = [
    "...KKKK...",
    "..KYYYYK..",
    ".KYyYYYYK.",
    "KYyYYYYYoK",
    "KYyYYYYYoK",
    "KYyYYYYYoK",
    "KYYYYYYYoK",
    ".KYYYYYoK.",
    "..KooooK..",
    "...KKKK...",
]

SPRITES = [
    ("spr_run0", RUN0), ("spr_run1", RUN1), ("spr_jump", JUMP), ("spr_roll", ROLL),
    ("spr_drone", DRONE), ("spr_magnet", MAGNET), ("spr_boots", BOOTS),
    ("spr_mult", MULT), ("spr_shield", SHIELD), ("spr_coin", COIN),
]


def mirror(art):
    return [row[::-1] for row in art]


def encode(name, art):
    w = len(art[0])
    for i, row in enumerate(art):
        if len(row) != w:
            sys.exit(f"{name}: row {i} has width {len(row)}, expected {w}")
    data = [w, len(art)]
    for row in art:
        for ch in row:
            if ch not in KEY:
                sys.exit(f"{name}: unknown pixel char {ch!r}")
            data.append(NAMES[KEY[ch]])
    return data


def rgb1555(r, g, b):
    return ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3)


def main():
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src")
    sprites = list(SPRITES) + [("spr_roll1", mirror(ROLL))]
    h = ["/* Generated by tools/mkgfx.py - do not edit */",
         "#ifndef GFX_H", "#define GFX_H", "#include <graphx.h>", ""]
    for i, (n, _) in enumerate(PALETTE):
        h.append(f"#define C_{n} {i}")
    h.append(f"#define PALETTE_COUNT {len(PALETTE)}")
    assert len(PALETTE) <= GROUPS[0][1]
    for gname, base, n, _ in GROUPS:
        h.append(f"#define G_{gname} {base}")
        h.append(f"#define G_{gname}_N {n}")
    h.append("extern const uint16_t game_palette[PALETTE_COUNT];")
    c = ["/* Generated by tools/mkgfx.py - do not edit */", '#include "gfx.h"', ""]
    c.append("const uint16_t game_palette[PALETTE_COUNT] = {")
    c.append(",".join(f"0x{rgb1555(*rgb):04X}" for _, rgb in PALETTE))
    c.append("};")
    for name, art in sprites:
        data = encode(name, art)
        h.append(f"extern const uint8_t {name}_data[{len(data)}];")
        h.append(f"#define {name} ((gfx_sprite_t*){name}_data)")
        h.append(f"#define {name}_width {data[0]}")
        h.append(f"#define {name}_height {data[1]}")
        c.append(f"const uint8_t {name}_data[{len(data)}] = {{")
        for i in range(0, len(data), 24):
            c.append("    " + ",".join(str(v) for v in data[i:i + 24]) + ",")
        c.append("};")
    h += ["", "#endif", ""]
    with open(os.path.join(root, "gfx.h"), "w") as f:
        f.write("\n".join(h))
    with open(os.path.join(root, "gfx.c"), "w") as f:
        f.write("\n".join(c) + "\n")
    print(f"wrote {len(sprites)} sprites, {len(PALETTE)} colors")


if __name__ == "__main__":
    main()
