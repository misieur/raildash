# Rail Dash

An AI-generated version of an endless three-lane runner for the **TI-83 Premium CE**, **TI-83 Premium CE Edition Python**
and **TI-84 Plus CE**, written in C with the [CE C/C++ toolchain](https://github.com/CE-Programming/toolchain).
The project layout is modelled on [oiram](https://github.com/mateoconlechuga/oiram).
Released under the [MIT License](LICENSE).

- [Playing](#playing): install, controls, obstacles, power-ups
- [Development](#development): build, debug builds, emulator testing, code map
- [AGENTS.md](AGENTS.md): working rules for AI coding agents

---

## Playing

### Requirements

- A TI-83 Premium CE / TI-83 Premium CE Edition Python / TI-84 Plus CE.
- The [CE C libraries](https://github.com/CE-Programming/libraries/releases/latest) (`clibs.8xg`).
- On OS 5.5 and later, a way to run native (ASM/C) programs, such as
  [arTIfiCE](https://yvantt.github.io/arTIfiCE/) or a jailbreak like AsmHook.
- Software to send files to the calculator: [TI Connect CE](https://education.ti.com/en/products/computer-software/ti-connect-ce-sw)
  or [TiLP](http://lpg.ticalc.org/prj_tilp/).

### Install

1. Get `RAILDASH.8xp` from the [latest release](../../releases/latest), or [build it](#build).
2. Send `clibs.8xg` and `RAILDASH.8xp` to the calculator.
3. Run `prgmRAILDASH` from the program menu. On OS 5.5 and later, start your native-program
   launcher first.

Your high score and banked coins are saved in the archived appvar `RDASHSAV`. While the game
runs it also needs about 52 KB of free RAM for a temporary appvar, `RDASHBG`.

### Controls

| Key | Action |
| --- | --- |
| ◀ ▶ or `4` `6` | change lane |
| ▲, `8` or `2nd` | jump (tap ▼ in mid-air to slam down into a roll) |
| ▼, `5` or `alpha` | roll |
| `mode` | pause |
| `clear` | quit |

On the French TI-83 Premium CE keypad, `2nd` is `2nde`, `mode` is `mode` / `suppr`, and `clear`
is `annul`.

## Development

### Prerequisites

- Linux (other platforms may work but aren't tested).
- [CE C/C++ toolchain](https://github.com/CE-Programming/toolchain/releases) **v15**. Either put
  its `bin/` directory on your `PATH` (check with `cedev-config --version`), or pass
  `CEDEV=/path/to/CEdev` to `make` and set it in the environment for the tools.
- Python 3, to generate the graphics.
- Optional, for the test tools: `cemu-autotester` from [CEmu](https://github.com/CE-Programming/CEmu),
  a ROM dump of your own calculator, `gdb` for crash reports and profiling, and `ffmpeg` for
  `tools/scene.sh`.

### Build

```sh
git clone https://github.com/misieur/raildash && cd raildash
make                     # -> bin/RAILDASH.8xp   (or: make CEDEV=~/CEdev)
```

`src/gfx.c` and `src/gfx.h` are generated but committed, so a plain build doesn't need Python.
To regenerate them from the ASCII-art sprites and palette:

```sh
python3 tools/mkgfx.py
```

Run `tools/mkgfx.py` again whenever you change sprites or the palette in `tools/mkgfx.py` or
`tools/palette.py`.

Debug builds:

```sh
make CFLAGS="-Wall -Wextra -O2 -DSHOW_FPS"                        # overlay: avg / low / worst FPS, stage times
make NAME=RDAUTO CFLAGS="-Wall -Wextra -O2 -DSHOW_FPS -DAUTOPLAY"  # a bot plays forever (soak test)
make NAME=RDTEST CFLAGS="-Wall -Wextra -O2 -DSHOW_FPS -DTESTSCENE" # frozen, fixed obstacle layout
make NAME=RDTEST CFLAGS="... -DTESTSCENE=2"                        # frozen close-up: gate, pillar, platform
make NAME=RDFORCE CFLAGS="... -DAUTOPLAY -DFORCE_SECTION=8"        # every section after the intro is #8 (tunnel)
```

Test scenes 1–6 are: a mixed layout, a gate close-up, coin lines, rooftops, a passing train,
and a train canyon. More debug flags:

- `-DPROF_OBJ` reports time per object type.
- `-DPROF_TRAIN` reports time per train part.
- `-DFREEZE_SLOW=<ms> -DFREEZE_D=<distance>` stops on the first slow frame, so you can take a
  screenshot.
- `-DNO_OVERLAY` keeps the FPS stats in memory without drawing them.

> [!IMPORTANT]
> The makefile does not track `CFLAGS`. Run `make clean` when you switch between variants.
> Otherwise you get a mix of objects built with different flags, which can crash in confusing ways.

### Compiler caveat: check every build

At `-O2`/`-O3`, toolchain v15's ez80 clang sometimes emits `push hl ; pop ix` while IX is the
frame pointer. This corrupts the stack frame and resets the calculator. For this reason,
`render_player`, `autoplay_input`, `render_init` and its builders, `bb_commit` and the chunk sort
(`flush_chunk`) carry `__attribute__((minsize))` or `__attribute__((minsize, noinline))`.
After changing code, check every build variant you ship or test:

```sh
tools/ixcheck.sh                   # bin/RAILDASH.obj; must print "suspicious: none"
tools/ixcheck.sh bin/RDAUTO.obj    # any other variant
```

If a function is reported, add `__attribute__((minsize, noinline))` to it. The check attributes
inlined static helpers to the function before them, so look at that function's helpers too.

### Headless emulator testing

`tools/emu.sh` drives `cemu-autotester` in debug mode. It starts the native-program launcher
(AsmHook2 from the APPS menu), runs the program, and replays a key sequence. Each `shot` dumps
both VRAM buffers to PNG. `shotN.png` is the buffer the LCD was showing.

```sh
export ROM=/path/to/your/calculator.rom   # required; no ROM is distributed
export CLIBS=/path/to/clibs.8xg           # default: ./clibs.8xg, then ../clibs.8xg

tools/emu.sh bin/RAILDASH.8xp out/ "delay|1500" "key|enter" "delay|1000" shot "key|left" "delay|500" shot
tools/crashpc.sh out/                       # after a crash: eZ80 registers and the function at the first NMI
tools/profile.sh out/ bin/RDAUTO.obj 1 13000 # sampling profiler (emulated PC per LCD event)
```

The tools find the toolchain with `cedev-config` and the emulator on `PATH`. To point them
elsewhere, set `CEDEV=<toolchain prefix>` or `AUTOTESTER=<path to cemu-autotester>`.

Notes:

- The launch sequence in `tools/emu.sh` assumes a French OS with AsmHook2 installed as an
  app. Change the `seq=` line if your ROM is set up differently. The autotester's key names
  follow the TI-84 Plus CE layout, so on the French keypad `2nd` + `cos` opens the APPS menu.
- Key presses can stall the program in the emulator. Builds with `AUTOPLAY` or `TESTSCENE`
  start on their own, so prefer those.
- Single delays longer than about 3000 ms sometimes trip an emulator assert. Chain shorter
  delays instead.

Frame-rate benchmark: build the bot with the stats block and read it back from emulator
memory. The bot decides once per logic step, so every build plays exactly the same run.

```sh
make clean && make NAME=RDAUTO CFLAGS="-Wall -Wextra -O2 -DSHOW_FPS -DAUTOPLAY -DNO_OVERLAY"
tools/fpsstat.sh bin/RDAUTO.8xp bench/ 90   # FPS, frame-time histogram, worst frame and its stages
tools/scene.sh 6 scene/                     # screenshot of TESTSCENE=6 (train canyon)
```

### Continuous integration

`.github/workflows/build.yml` installs toolchain v15 on every push and pull request, checks
that `src/gfx.c` matches `tools/mkgfx.py`, builds, and runs `tools/ixcheck.sh`. The built
`RAILDASH.8xp` is uploaded as a workflow artifact. When you publish a GitHub release, it is
also attached to the release.

### Code map

| File | Role |
| --- | --- |
| `src/main.c` | game states (title, play, pause, crash, game over), HUD, save file, frame pacing |
| `src/defines.h` | world and camera constants, object and player structs |
| `src/game.c` | player physics, collisions, scoring, power-ups, autoplay bot |
| `src/world.c` | route generator: weighted scheduler, sections, chunk resolution with randomizers, pending queue, moving objects |
| `src/chunks.c` | chunk layouts (node trees), section list and the distance-gated scheduler table |
| `src/render.c` | perspective renderer: static background builder and palette scrolling, trains, barriers, coins, player |
| `src/span.s`, `src/side.s`, `src/copyrect.s` | eZ80 assembly: row-span rasteriser, column rasteriser for train sides, rectangle restore |
| `src/gfx.c`, `src/gfx.h` | generated by `tools/mkgfx.py`; don't edit by hand |
| `tools/mkgfx.py`, `tools/palette.py` | palette and sprite generator (original pixel art) |
| `tools/emu.sh`, `tools/shot.py`, `tools/crashpc.sh`, `tools/profile.sh`, `tools/fpsstat.sh`, `tools/scene.sh` | emulator testing, crash reports, profiling and benchmarks |
| `tools/ixcheck.sh`, `tools/ixcheck.py` | check for the IX miscompile |
| `docs/movement.md` | movement model and its timings |
| `docs/worldgen.md` | world generation model |

### How the renderer stays fast

The deterministic 90 s autoplay benchmark runs at about 28 FPS on average. Most frames hit the
30 FPS cap, and about 12% drop below 25 FPS. The slow frames are scenes with large trains right
next to the camera: passing between two trains, three ramps side by side, and rooftops.

- Game logic runs at a fixed 30 Hz. Rendering gets whatever time is left, and up to 2 logic
  steps run per rendered frame, so game speed doesn't depend on screen load.
- The whole environment is one static image built at startup. It is stored in `sky` in BSS,
  plus the 52 KB temporary appvar `RDASHBG` for the rows below the horizon. Everything that
  moves (ties, walkway seams, fence posts, windows) uses palette slots picked by depth. Each
  frame rewrites 128 palette entries, so the scenery scrolls without drawing anything. Slots
  are at most 4 world units long, so the motion stays smooth.
- Dirty rectangles: each buffer restores from the static background only the areas drawn into
  it last time (`src/copyrect.s`). Big overlapping rectangles are merged.
- Roofs, ramps and blocks are filled row by row by `src/span.s`, a two-edge 16.8 fixed-point
  rasteriser with a clamp-free fast loop. Train sides are filled column by column by
  `src/side.s`. It draws four livery bands, window pillars and car gaps in one pass, and on
  wide faces near the camera it writes three columns per step with 24-bit stores.
- A side face hidden behind a centre-lane train is skipped, and only its top strip is drawn.
  Side-by-side ramps are drawn as one. Far coins are dots with their own restore list. The HUD
  repaints only the digits that changed.
- On the eZ80, `>>`, `/` and 32-bit math compile to slow library calls, and every code byte is
  fetched from RAM. Hot code uses `shr8()`, reciprocal tables and unrolled assembly.

### Art

All art is original and generated from ASCII-art sprites in `tools/mkgfx.py`. The scene has:

- a canyon of town houses on both sides, with a wooden fence below, two floors of windows and
  a cornice;
- a cobbled walkway, and purple ballast with wooden ties and steel rails;
- a strip of sky with clouds and distant towers between the walls;
- trains in three liveries (cream and red, teal, yellow and blue), with side windows split by
  pillars, dark gaps between cars, and a front with a windshield and headlights;
- a HUD with a pause badge, a large score with a multiplier badge, and the coin count.
