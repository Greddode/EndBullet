#!/bin/sh
# Builds with Microsoft's compiler (MSVC) under Wine, as CI's "Windows MSVC" jobs do, so
# MSVC-only warnings and link errors show up before a push:
#
#     packaging/windows/build-msvc.sh [Debug|Release] [gl|d3d11] [--test]
#
# Needs msvc-wine (the AUR package msvc-wine-git, which installs to /opt/msvc), wine, cmake
# and llvm-nm (llvm), which CMake runs on Linux to list what ebengine.dll exports. The
# tests run with the debug runtime from msvc-wine. Builds into build-msvc-<gfx>-<config>/
# with warnings as errors and -k, so one run lists every file that fails. --test also runs
# the tests under Wine.
set -eu

CONFIG=${1:-Debug}
GFX=${2:-d3d11}
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
TOOLCHAIN=${MSVC_TOOLCHAIN:-/opt/msvc/cmake/toolchain-x64.cmake}
OUT=$ROOT/build-msvc-$GFX-$CONFIG
JOBS=${JOBS:-$(nproc 2>/dev/null || echo 4)}

[ -f "$TOOLCHAIN" ] || { echo "error: no $TOOLCHAIN: install msvc-wine-git (AUR)" >&2; exit 1; }
export WINEDEBUG=${WINEDEBUG:--all}

# The bindings generator runs during the build: built for this machine, it needs no Wine
mkdir -p "$OUT"
${HOST_CC:-cc} -std=c11 -O2 -o "$OUT/host-bindgen" "$ROOT/engine/tools/bindgen/bindgen.c"

cmake -S "$ROOT" -B "$OUT" -G "Unix Makefiles" \
    -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" -DCMAKE_CROSSCOMPILING_EMULATOR=wine \
    -DCMAKE_BUILD_TYPE="$CONFIG" -DEB_GFX="$GFX" -DEB_BINDGEN="$OUT/host-bindgen" \
    -DCMAKE_COMPILE_WARNING_AS_ERROR=ON -DCMAKE_NM="${NM:-$(command -v llvm-nm || echo nm)}"
cmake --build "$OUT" -j "$JOBS" -- -k

if [ "${3:-}" = "--test" ]; then
    # Debug programs need Microsoft's debug runtime, which Wine does not have: from msvc-wine
    MSVC_ROOT=$(dirname "$(dirname "$TOOLCHAIN")")
    for dll in ucrtbased.dll vcruntime140d.dll; do
        f=$(find "$MSVC_ROOT" -iname "$dll" -path '*x64*' ! -path '*onecore*' 2>/dev/null | head -n 1)
        [ -n "$f" ] && WINEPATH="${WINEPATH:+$WINEPATH;}Z:$(dirname "$f")"
    done
    export WINEPATH="${WINEPATH:-}"
    ctest --test-dir "$OUT" --output-on-failure -j "$JOBS"
fi
