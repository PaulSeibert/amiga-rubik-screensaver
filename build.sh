#!/bin/bash
# Build Rubik (AmigaOS 1.3+, 68000) into build/:
#   build/rubik           the program          build/rubik.info       its Workbench icon
#   build/rubik.adf       bootable disk: boots straight into the cube (the "just run it" disk)
#   build/rubik-test.adf  bootable test disk: self-test + benchmark to Work:, then the cube
# Needs Docker (amigadev/crosstools:m68k-amigaos: bebbo GCC + xdftool) and Python 3.
# Results are copied to $RUBIK_SHARE (default /mnt/j/amiga/share = the emulator's Work: folder).
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build
python3 tools/mkicon.py art/icon.txt build/rubik.info 8192
python3 tools/mksin.py build/sintab.c
docker run --rm -u "$(id -u):$(id -g)" -v "$PWD:/src" -w /src \
  "${AGK_TOOLCHAIN_IMAGE:-amigadev/crosstools:m68k-amigaos}" sh -euc '
  vasmm68k_mot -quiet -Fhunk -m68000 -x -o build/fill.o src/fill.s      # the polygon filler
  vasmm68k_mot -quiet -Fhunk -m68000 -x -o build/blitfill.o src/blitfill.s   # the full-screen blitter filler
  m68k-amigaos-gcc -mcrt=nix13 -m68000 -O2 -Wall -Wextra -Wno-unused-parameter -s -Isrc \
    -o build/rubik src/main.c src/model.c src/render.c build/sintab.c build/fill.o build/blitfill.o
  # AmigaDOS 1.3: redirection must come right after the command name
  printf "rubik\n" > build/startup-sequence
  printf "rubik >Work:rubik-report.txt REPORT\nrubik >Work:rubik-bench.txt BENCH\nrubik >Work:rubik-flicker.txt FLICKER\nrubik >Work:rubik-flicker-cpu.txt FLICKER NOBLIT\nrubik\n" > build/startup-test
  printf "rubik FULL\n" > build/startup-full
  rm -f build/rubik.adf build/rubik-test.adf build/rubik-full.adf
  for v in rubik rubik-test rubik-full; do
    seq=build/startup-sequence; [ $v = rubik-test ] && seq=build/startup-test
    [ $v = rubik-full ] && seq=build/startup-full
    out=$(xdftool build/$v.adf format Rubik ofs + boot install + write build/rubik rubik \
      + write build/rubik.info rubik.info + makedir s + write $seq s/startup-sequence 2>&1) \
      || { echo "$out"; exit 1; }
  done'
SHARE=${RUBIK_SHARE:-/mnt/j/amiga/share}
[ -d "$SHARE" ] && cp build/rubik build/rubik.info build/rubik.adf build/rubik-test.adf build/rubik-full.adf "$SHARE/"
ls -l build/rubik build/rubik.info build/rubik.adf build/rubik-test.adf
