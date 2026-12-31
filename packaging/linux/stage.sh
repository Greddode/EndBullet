#!/bin/sh
# Puts the Linux program folder together from a Release build (packaging/linux/build.sh and
# the Arch PKGBUILD use it):
#
#     packaging/linux/stage.sh <build folder> <program folder> <version>
#
# The program folder is what /opt/endbullet holds in the packages, and what the tar.gz and the
# AppImage carry: the editor, the engine (libebengine.so), the built-in game (ebgame.so,
# player/ebplayer), the script runtimes, the project templates, the Lua API, the guide, README and licenses.
# The build must use RPATH $ORIGIN (build.sh and the PKGBUILD set it), so the editor finds
# libebengine.so next to it wherever the folder is.
set -eu
BUILD=$1
DEST=$2
VERSION=$3
ROOT=$(cd "$(dirname "$0")/../.." && pwd)

mkdir -p "$DEST/player" "$DEST/templates"
cp "$BUILD/editor/ebeditor" "$BUILD/editor/ebgame.so" "$DEST/"
cp "$BUILD/engine/libebengine.so" "$DEST/"
cp "$BUILD/editor/player/ebplayer" "$DEST/player/"
# What C++ and Rust scripts are built with. JavaScript and Python are plugins of the store (packaging/store), not in here
mkdir -p "$DEST/runtimes"
cp -r "$BUILD/runtimes/cpp" "$BUILD/runtimes/rust" "$DEST/runtimes/"
mkdir -p "$DEST/tools"
cp "$ROOT/packaging/linux/get-plugin.sh" "$DEST/tools/"   # installs plugins of the store (engine/pluginstore.h)
cp "$ROOT"/editor/templates/*.in "$DEST/templates/"
cp -r "$ROOT"/editor/templates/projects "$DEST/templates/"
sed -n '/---------- The Lua API ----------/,/^#endif/p' "$ROOT/engine/include/engine/script.h" |
    sed -e '/^#endif/d' -e 's|^// \{0,1\}||' > "$DEST/Lua-API.txt"
sed "s/@VERSION@/$VERSION/g" "$ROOT/packaging/linux/README.txt" > "$DEST/README.txt"
cp "$ROOT/LICENSE" "$DEST/LICENSE.txt"
cp "$ROOT/engine/fonts/Inter-OFL.txt" "$DEST/Inter-Font-License.txt"
sed -e "s/@VERSION@/$VERSION/g" -e '/^<!--win-->$/,/^<!--\/win-->$/d' -e '/^<!--\/\{0,1\}linux-->$/d' \
    "$ROOT/docs/guide/getting-started.html" > "$DEST/Getting-Started.html"
cp "$ROOT/packaging/linux/endbullet-editor.svg" "$DEST/"

# The guide as a PDF, with whatever can print one
PDF=$DEST/Getting-Started.pdf
for c in "${CHROME:-}" google-chrome google-chrome-stable chromium chromium-browser; do
    [ -n "$c" ] && command -v "$c" >/dev/null 2>&1 || continue
    "$c" --headless --disable-gpu --no-sandbox --no-pdf-header-footer --print-to-pdf="$PDF" \
         "file://$DEST/Getting-Started.html" >/dev/null 2>&1 && break
done
if [ ! -s "$PDF" ] && command -v soffice >/dev/null 2>&1; then
    soffice --headless --convert-to pdf:writer_web_pdf_Export --outdir "$DEST" "$DEST/Getting-Started.html" >/dev/null 2>&1 || true
fi
[ -s "$PDF" ] || rm -f "$PDF"
