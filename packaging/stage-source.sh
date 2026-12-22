#!/bin/sh
# Copies what a game with its own C code builds against into a program folder's source/:
# the top CMakeLists.txt, the license and engine/ without its tests. The editor finds it
# there (New project > C game code). packaging/windows/build.sh and linux/stage.sh use it.
#
#     packaging/stage-source.sh <program folder>
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
rm -rf "$1/source"
mkdir -p "$1/source/engine"
cp "$ROOT/CMakeLists.txt" "$ROOT/LICENSE" "$1/source/"
for f in "$ROOT"/engine/*; do
    [ "$(basename "$f")" = tests ] || cp -r "$f" "$1/source/engine/"
done
