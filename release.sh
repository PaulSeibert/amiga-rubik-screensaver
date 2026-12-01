#!/bin/bash
# Build the release archive dist/Rubik.lha (runs ./build.sh first):
#   Rubik.info               drawer icon
#   Rubik/Rubik              the program        Rubik/Rubik.info         its icon
#   Rubik/Rubik.readme       Aminet readme      Rubik/Rubik.readme.info  opens it with More
# Also puts Rubik.readme (Aminet wants it next to the archive) and rubik.adf in dist/.
# (On Aminet the archive is uploaded as rubiksaver.lha: "Rubik" is taken by game/think.)
set -euo pipefail
cd "$(dirname "$0")"
./build.sh >/dev/null
rm -rf dist
mkdir -p dist/Rubik
cp build/rubik dist/Rubik/Rubik
cp build/rubik.info dist/Rubik/Rubik.info
cp Rubik.readme dist/Rubik/Rubik.readme
python3 tools/mkicon.py --drawer art/drawer.txt dist/Rubik.info
python3 tools/mkicon.py --project SYS:Utilities/More art/readme-icon.txt dist/Rubik/Rubik.readme.info
docker run --rm -u "$(id -u):$(id -g)" -v "$PWD/dist:/dist" -w /dist \
  "${AGK_TOOLCHAIN_IMAGE:-amigadev/crosstools:m68k-amigaos}" sh -euc '
  lha -aq Rubik.lha Rubik.info Rubik/Rubik Rubik/Rubik.info Rubik/Rubik.readme Rubik/Rubik.readme.info
  lha -l Rubik.lha'
rm -rf dist/Rubik dist/Rubik.info
cp Rubik.readme dist/
cp build/rubik.adf dist/rubik.adf
echo "Short: length $(awk '/^Short:/{sub(/^Short: */,""); print length}' Rubik.readme) (max 40)"
SHARE=${RUBIK_SHARE:-/mnt/j/amiga/share}
[ -d "$SHARE" ] && cp dist/Rubik.lha "$SHARE/"
ls -l dist
