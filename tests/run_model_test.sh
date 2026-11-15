#!/bin/bash
# Model test (TDD): C model vs the real rubik.py model after 2000 pseudo-random twists.
set -euo pipefail
cd "$(dirname "$0")/.."
RUBIK_PY=${RUBIK_PY:-/mnt/c/Users/Public/claude-code/rubik.py}
mkdir -p build
python3 tools/ref_model.py "$RUBIK_PY" gen 2000 > build/moves.txt
python3 tools/ref_model.py "$RUBIK_PY" run < build/moves.txt > build/ref.txt
gcc -Wall -Wextra -o build/test_model tests/test_model.c src/model.c
build/test_model < build/moves.txt > build/c.txt
diff build/ref.txt build/c.txt && echo "model test PASS (2000 twists identical to rubik.py)"
