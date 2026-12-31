#!/bin/sh
# Makes the engine-source download of a release: what a game with its own C code builds against, as one file the editor
# fetches on request (Settings > Build tools > Get the engine source), so the program packages do not carry it.
#
#     packaging/pack-source.sh <version> <folder>
#
# Writes <folder>/EndBullet-<version>-engine-source.tar.gz (a "source" folder at its top) and the .sha256 beside it.
set -eu
VERSION=${1#v}
DIST=$2
ROOT=$(cd "$(dirname "$0")/.." && pwd)
W=$(mktemp -d)
mkdir -p "$DIST"
"$ROOT/packaging/stage-source.sh" "$W"
NAME=EndBullet-$VERSION-engine-source.tar.gz
tar -C "$W" -czf "$DIST/$NAME" --owner=0 --group=0 source
(cd "$DIST" && sha256sum "$NAME" > "$NAME.sha256")
rm -rf "$W"
echo "Wrote $DIST/$NAME"
