#!/bin/bash
# Fill test (TDD): src/fill.s against the C filler, on the 68000, headless under vamos
# (amitools, in the toolchain image). Also checks the `rubik BENCH` checksums.
#   tests/run_fill_test.sh [QUADS]          QUADS per buffer size (default 20000)
#   FILL_C=1 tests/run_fill_test.sh         the C-only renderer: must FAIL (red test)
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
python3 tools/mksin.py build/sintab.c
DEF=""; [ "${FILL_C:-}" = 1 ] && DEF="-DFILL_C"
docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/src" -w /src \
  "${AGK_TOOLCHAIN_IMAGE:-amigadev/crosstools:m68k-amigaos}" sh -euc "
  vasmm68k_mot -quiet -Fhunk -m68000 -x -DFILLSTATS=1 -o build/fill_stats.o src/fill.s
  vasmm68k_mot -quiet -Fhunk -m68000 -x -o build/blitfill_test.o src/blitfill.s   # linked, never run (vamos has no blitter)
  m68k-amigaos-gcc -mcrt=nix13 -m68000 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function \
    $DEF -Isrc -o build/fill_test tests/fill_test.c src/model.c build/sintab.c \
    \$( [ -z '$DEF' ] && echo build/fill_stats.o ) build/blitfill_test.o
  vamos -C 68000 -m 4096 -H disable -s 64 build/fill_test ${1:-20000}"
