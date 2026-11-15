#!/bin/bash
# Host test: the C renderer (src/render.c with stubbed Amiga headers) on the PC must give the
# same two `rubik BENCH` checksums as the Amiga. A quick check of render.c changes without an
# emulator; src/fill.s itself is checked on the 68000 by tests/run_fill_test.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
python3 tools/mksin.py build/sintab.c
gcc -O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Itests/hoststub -Isrc \
  -o build/host_render tests/host_render.c src/model.c build/sintab.c
out=$(build/host_render)
echo "$out"
want=$'checksum 272x136x2: E27F1476\nchecksum 256x160x4: ED0157ED'
[ "$out" = "$want" ] && echo "host render test PASS" || { echo "host render test FAIL"; exit 1; }
