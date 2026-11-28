# Sourced by the tool scripts: locates the CE C toolchain and the emulator.
# Override with CEDEV=<toolchain prefix> and AUTOTESTER=<path to cemu-autotester>.
CEDEV="${CEDEV:-$(cedev-config --prefix 2>/dev/null)}"
if [ -z "$CEDEV" ] || [ ! -d "$CEDEV" ]; then
  echo "CE toolchain not found: put its bin/ directory on PATH or set CEDEV" >&2; exit 1
fi
CEDEV="${CEDEV%/}"
export PATH="$CEDEV/bin:$PATH"
OBJDUMP="$CEDEV/binutils/bin/z80-none-elf-objdump"
NM="$CEDEV/binutils/bin/z80-none-elf-nm"
AUTOTESTER="${AUTOTESTER:-$(command -v cemu-autotester)}"
