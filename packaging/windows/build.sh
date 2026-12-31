#!/bin/sh
# Builds the Windows release of EndBullet on Linux, with MinGW-w64:
#
#     packaging/windows/build.sh [version]          (version: 0.1.0 or v0.1.0; default "dev")
#
# Writes into dist/:
#     EndBullet-<version>-windows-x64.zip           the program folder, to unzip and run
#     EndBullet-<version>-windows-x64-setup.exe     the installer (when makensis is installed)
#     EndBullet-Getting-Started.pdf                 the guide (when a PDF converter is found)
#
# Needs: cmake, a C compiler for this machine (cc), x86_64-w64-mingw32-gcc, zip; optional:
# makensis (NSIS) for the installer, and Chrome/Chromium or LibreOffice for the guide's PDF.
# On Arch: pacman -S mingw-w64-gcc cmake zip; nsis is in the AUR. On Debian/Ubuntu:
# apt install gcc-mingw-w64-x86-64 cmake zip nsis.
#
# The program folder holds the OpenGL build, and the Direct3D 11 build in direct3d/ for
# machines where OpenGL does not work well. Each has the editor, the engine (libebengine.dll),
# the built-in game (ebgame.dll, player/ebplayer.exe) and the project templates.
set -eu

VERSION=${1:-dev}
VERSION=${VERSION#v}
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
HERE=$ROOT/packaging/windows
WORK=${WORK:-$ROOT/build-release}
DIST=${DIST:-$ROOT/dist}
JOBS=${JOBS:-$(nproc 2>/dev/null || echo 4)}
NAME=EndBullet-$VERSION
STAGE=$WORK/$NAME
OBJDUMP=${OBJDUMP:-x86_64-w64-mingw32-objdump}

mkdir -p "$WORK" "$DIST"

# The bindings generator runs during the build, so it is built for this machine
${HOST_CC:-cc} -std=c11 -O2 -o "$WORK/host-bindgen" "$ROOT"/engine/tools/bindgen/*.c

build() {   # build <gfx>
    cmake -S "$ROOT" -B "$WORK/$1" -G "Unix Makefiles" \
        -DCMAKE_TOOLCHAIN_FILE="$HERE/mingw-toolchain.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DEB_GFX="$1" -DEB_BUILD_TESTS=OFF \
        -DEB_BINDGEN="$WORK/host-bindgen" \
        -DCMAKE_SHARED_LINKER_FLAGS="-static" -DCMAKE_MODULE_LINKER_FLAGS="-static"
    cmake --build "$WORK/$1" --target ebeditor -j "$JOBS"
}

# Only Windows' own DLLs may be left to find: anything else must ship or be linked in
check_imports() {   # check_imports <file>
    bad=$("$OBJDUMP" -p "$1" | sed -n 's/^\s*DLL Name: //p' | tr 'A-Z' 'a-z' |
          grep -v -E '^(kernel32|user32|gdi32|shell32|ole32|oleaut32|advapi32|ws2_32|winmm|comdlg32|d3d11|dxgi|d3dcompiler_47|opengl32|xinput1_4|xinput9_1_0|ksuser|msvcrt|ucrtbase|api-ms-win-.*|shlwapi|imm32|version|dwmapi|uuid|bcrypt|iphlpapi|libebengine)\.dll$' || true)
    if [ -n "$bad" ]; then echo "error: $1 needs DLLs that are not shipped: $bad" >&2; exit 1; fi
}

stage() {   # stage <gfx> <destination folder>
    b=$WORK/$1
    mkdir -p "$2/player" "$2/templates"
    cp "$b/editor/ebeditor.exe" "$b/editor/ebgame.dll" "$2/"
    cp "$(find "$b" -name libebengine.dll | head -n 1)" "$2/"
    cp "$b/editor/player/ebplayer.exe" "$2/player/"
    mkdir -p "$2/runtimes"                            # the script languages besides Lua, for Play and Export
    # (JavaScript and Python are plugins of the store, made below from the build: packaging/store)
    cp -r "$b/runtimes/cpp" "$b/runtimes/rust" "$2/runtimes/"        # what a project's C++ and Rust scripts are built with
    cp "$ROOT"/editor/templates/*.in "$2/templates/"
    cp -r "$ROOT"/editor/templates/projects "$2/templates/"
    for f in "$2"/*.exe "$2"/*.dll "$2"/player/*.exe "$b"/runtimes/*.dll; do check_imports "$f"; done
    # The Lua API, from the end of script.h
    sed -n '/---------- The Lua API ----------/,/^#endif/p' "$ROOT/engine/include/engine/script.h" |
        sed -e '/^#endif/d' -e 's|^// \{0,1\}||' -e 's/$/\r/' > "$2/Lua-API.txt"
}

build d3d11
build gl
rm -rf "$STAGE"
stage gl "$STAGE"
stage d3d11 "$STAGE/direct3d"
"$ROOT/packaging/store/make-packages.sh" windows-x64 "$WORK/gl/runtimes" "$VERSION" "$DIST"
mkdir -p "$STAGE/tools"                              # downloads the optional build tools
sed -e 's/$/\r/' "$HERE/get-tools.ps1" > "$STAGE/tools/get-tools.ps1"
sed -e 's/$/\r/' "$HERE/get-plugin.ps1" > "$STAGE/tools/get-plugin.ps1"    # installs plugins of the store (engine/pluginstore.h)

crlf() { sed -e "s/@VERSION@/$VERSION/g" -e 's/$/\r/' "$1" > "$2"; }
crlf "$HERE/README.txt" "$STAGE/README.txt"
crlf "$ROOT/LICENSE" "$STAGE/LICENSE.txt"
cp "$ROOT/engine/fonts/Inter-OFL.txt" "$STAGE/Inter-Font-License.txt" 2>/dev/null || true
sed -e "s/@VERSION@/$VERSION/g" -e '/^<!--linux-->$/,/^<!--\/linux-->$/d' -e '/^<!--\/\{0,1\}win-->$/d' \
    "$ROOT/docs/guide/getting-started.html" > "$STAGE/Getting-Started.html"

# The guide as a PDF, with whatever can print one
PDF=$STAGE/Getting-Started.pdf
for c in "${CHROME:-}" google-chrome google-chrome-stable chromium chromium-browser msedge; do
    [ -n "$c" ] && command -v "$c" >/dev/null 2>&1 || continue
    "$c" --headless --disable-gpu --no-sandbox --no-pdf-header-footer --print-to-pdf="$PDF" \
         "file://$STAGE/Getting-Started.html" >/dev/null 2>&1 && break
done
if [ ! -s "$PDF" ] && command -v soffice >/dev/null 2>&1; then
    soffice --headless --convert-to pdf:writer_web_pdf_Export --outdir "$STAGE" "$STAGE/Getting-Started.html" >/dev/null 2>&1 || true
fi
if [ -s "$PDF" ]; then cp "$PDF" "$DIST/EndBullet-Getting-Started.pdf"
else echo "warning: no Chrome, Chromium or LibreOffice: the package has the guide as HTML only" >&2; fi

ZIP=$DIST/$NAME-windows-x64.zip
rm -f "$ZIP"
(cd "$WORK" && zip -qr9 "$ZIP" "$NAME")
echo "Wrote $ZIP"

if command -v makensis >/dev/null 2>&1; then
    # Windows wants four numbers: 0.1.0-beta -> 0.1.0.0; "dev" -> 0.0.0.0
    NUM=$(echo "$VERSION" | sed 's/[^0-9.].*//')
    set -- $(echo "${NUM:-0}" | tr '.' ' ') 0 0 0 0
    SETUP=$DIST/$NAME-windows-x64-setup.exe
    makensis -V2 -DVERSION="$VERSION" -DVERSION4="$1.$2.$3.$4" -DSTAGE="$STAGE" -DOUTFILE="$SETUP" "$HERE/installer.nsi"
    echo "Wrote $SETUP"
else
    echo "warning: makensis (NSIS) not found: no installer, only the zip" >&2
fi
