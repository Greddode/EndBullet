#!/bin/sh
# Downloads the engine's source for this version of EndBullet, which games with their own C code build against.
#     get-source.sh <version> <folder>
# The file comes from the release's address and must match the .sha256 beside it. It is unpacked into <folder>/source.
set -eu
VERSION=$1
DEST=$2
BASE=${EB_SOURCE_BASE:-https://github.com/Greddode/EndBullet/releases/download/v$VERSION}
NAME=EndBullet-$VERSION-engine-source.tar.gz
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
echo "Downloading $BASE/$NAME"
curl -fL --retry 3 -o "$T/$NAME" "$BASE/$NAME"
curl -fL --retry 3 -o "$T/$NAME.sha256" "$BASE/$NAME.sha256"
(cd "$T" && sha256sum -c "$NAME.sha256")
mkdir -p "$T/out"
tar -C "$T/out" -xzf "$T/$NAME"
test -s "$T/out/source/CMakeLists.txt"
rm -rf "$DEST/source"
mkdir -p "$DEST"
mv "$T/out/source" "$DEST/source"
echo "The engine source is in $DEST/source"
