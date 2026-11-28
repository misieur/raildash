# Notes for AI coding agents

Read [README.md](README.md) first for the build, debug flags and test tools. This file adds the
rules and hard-won facts that matter when an agent changes the code.

## Ground rules

- **Keep everything original.** Rail Dash is an original game in the endless-runner genre. Its
  mechanics and timings are documented in `docs/movement.md` and `docs/worldgen.md`. Don't add
  names, characters, art, music, level layouts or code from any existing commercial game. The
  chunk layouts in `src/chunks.c` and all sprites are original. Keep them that way.
- `src/gfx.c` and `src/gfx.h` are generated. Edit `tools/mkgfx.py` or `tools/palette.py` and
  rerun `python3 tools/mkgfx.py`.
- Don't hardcode machine-specific paths in tools or docs. Scripts get the toolchain from
  `tools/env.sh` (`cedev-config` or `$CEDEV`) and the ROM from `$ROM`.

## Before you report a change as done

1. `make clean` and then the build. The makefile doesn't track `CFLAGS`, and mixed objects
   produce fake crashes, such as an NMI with the PC inside the OS.
2. `tools/ixcheck.sh` (and `tools/ixcheck.sh bin/<NAME>.obj` for every other variant you
   built) must print `suspicious: none`. See "Compiler caveat" in the README.
3. Run it in the emulator when a ROM is available. Use an `AUTOPLAY` or `TESTSCENE` build with
   `tools/emu.sh` or `tools/scene.sh`, and look at the screenshots. If it crashes, run
   `tools/crashpc.sh` on the test directory.
4. Measure performance claims with `tools/fpsstat.sh` on a `-DSHOW_FPS -DAUTOPLAY -DNO_OVERLAY`
   build. The run is deterministic, so compare before and after on the same number of seconds.
   The target is a 30 FPS average with no frame under 25 FPS. Today it's about 28 FPS average,
   with about 12% of frames under 25.

## Toolchain pitfalls (CE C toolchain v15)

- **IX miscompile:** at `-O2`/`-O3`, ez80 clang can emit `push hl ; pop ix` while IX is the
  frame pointer, which resets the calculator. Fix it with `__attribute__((minsize))` on the
  function, or `minsize, noinline` on a static helper that gets inlined. ixcheck reports
  inlined helpers under the function before them.
- **graphx:** `gfx_FillEllipse` and `gfx_FillCircle` clobber IX in this library build. The game
  has its own ellipse fill, so use that. `gfx_FillTriangle` is extremely slow on large
  off-screen triangles.
- **Types:** `int` is 24-bit. `int16_t` is 2-byte aligned while `int` is 1-byte aligned, so put
  `int16_t` struct members first to avoid padding.
- **Shifts:** `>> 8` on a negative int rounds toward -inf. Make sure computed `memset` lengths
  can never go negative. A length of -1 once wiped RAM.
- **Text:** `gfx_PrintStringXY` costs about 4–7 ms per HUD. Pre-render glyphs with
  `gfx_GetSprite` and copy them with `gfx_Sprite_NoClip`.

## eZ80 cost model

- `>>`, `/`, `%` and 32-bit math are library calls. Division is about 1300 cycles. Use
  `shr8()` and reciprocal tables in hot code.
- Every code byte is fetched from RAM, at about 4 cycles each.
- Measured fill costs: LDIR into VRAM is about 7 cycles/byte, a push-fill 5.6, and an unrolled
  ×4 column fill (`ld (hl),a ; add hl,de`) 13.7 per pixel. `ld (hl),bc` writes 3 pixels at once.
- A compiled C loop iteration costs about 1000+ cycles. In render code, the overhead per row or
  per column usually outweighs the cost per pixel.
- Thin diagonal bands are cheaper to fill by columns. Big faces are cheaper by rows, but only
  when the row loop needs no clamping.

## Memory limits

- BSS is nearly full (limit `0xed12`, only a few hundred bytes to ~2 KB free). Check
  `bin/RAILDASH.map` before you add buffers, and find savings elsewhere first.
- The temporary background appvar `RDASHBG` is 52 KB. A 63 KB version failed to allocate in
  the emulator, so don't grow it.

## Emulator harness details

- `cemu-autotester -d <absolute path>/test.json`: in debug mode, a failing `hash` step dumps
  memory to `failure_hashN_numN_dump.bin`. `tools/emu.sh` uses fake CRCs over `vram_start`
  (153600 bytes) to take screenshots. It also dumps `0xE30200` (the 512-byte LCD palette) and
  `0xE30010` (the LCD base address) to see which buffer was showing.
- Any address can be dumped, including a BSS symbol taken from the `.map` file. That's how
  `tools/fpsstat.sh` reads `_dbg_stats`.
- In `tools/crashpc.sh` and `tools/profile.sh`, the emulated PC is the uint32 at
  `(char*)&cpu + 48`, read under gdb on `cpu_nmi` or `lcd_event`. When profiling, count code
  above `___data_high` as relocated libraries such as graphx, not as the last program symbol.
- The emulated LCD runs at about 61 Hz: one `gfx_SwapDraw` + `gfx_Wait` per frame.
- `key|...` steps can stall the program, and single delays over about 3000 ms can trip an
  assert. Use self-starting builds and chain shorter delays.
