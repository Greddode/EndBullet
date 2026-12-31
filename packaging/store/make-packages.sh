#!/bin/sh
# Makes the plugin packages of the store (engine/pluginstore.h) for one platform:
#
#     packaging/store/make-packages.sh <platform> <built runtimes folder> <version> <out folder>
#     packaging/store/make-packages.sh any - <version> <out folder>        the engine-source package
#
# platform: linux-x86_64 or windows-x64. Writes <out>/EndBullet-plugin-<id>-<version>-<platform>.tar.gz for each plugin of
# plugins.json that has files for it. make-index.py then builds store.json from the folder.
set -eu
PLATFORM=$1; RUNTIMES=$2; VERSION=${3#v}; OUT=$4
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
ENGINE=$(echo "$VERSION" | sed -n 's/^\([0-9]*\.[0-9]*\).*/\1/p')
mkdir -p "$OUT"
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
for id in $(python3 -c "import json;print(' '.join(p['id'] for p in json.load(open('$HERE/plugins.json'))['plugins']))"); do
    files=$(python3 -c "import json;p=[p for p in json.load(open('$HERE/plugins.json'))['plugins'] if p['id']=='$id'][0];print(' '.join(p['files'].get('$PLATFORM',[])))")
    [ -n "$files" ] || continue
    D=$W/$id
    mkdir -p "$D"
    if [ "$id" = engine-source ]; then
        "$ROOT/packaging/stage-source.sh" "$D"
    else
        for f in $files; do cp "$RUNTIMES/$f" "$D/"; done
    fi
    python3 - "$HERE/plugins.json" "$id" "$VERSION" "$ENGINE" "$D/plugin.json" <<'PY'
import json, sys
src, pid, version, engine, out = sys.argv[1:]
p = [p for p in json.load(open(src))["plugins"] if p["id"] == pid][0]
meta = {k: p[k] for k in ("id", "name", "kind", "category", "description") }
meta.update({"version": version, "engine": engine})
if p.get("needs"): meta["needs"] = p["needs"]
json.dump(meta, open(out, "w"), indent=2)
PY
    tar -C "$D" -czf "$OUT/EndBullet-plugin-$id-$VERSION-$PLATFORM.tar.gz" --owner=0 --group=0 .
    echo "Wrote $OUT/EndBullet-plugin-$id-$VERSION-$PLATFORM.tar.gz"
done
