#!/bin/sh
# Downloads a plugin of the store (engine/pluginstore.h) and installs it for this person, or fetches the list.
#     get-plugin.sh <url> <id> <sha256 | -> <plugins folder>
# id "list": the url is the list (store.json), kept in <folder>/.store. Any other id: the url is that plugin's package; it must
# match the SHA-256, may hold no path outside itself, and holds a plugin.json. It is unpacked beside the old copy, which is
# replaced only when the new one is complete. The state ("working", "done" or "failed" and a line) goes to <folder>/.store/<id>.state.
set -u
URL=$1; ID=$2; SHA=$3; FOLDER=$4
case "$ID" in ""|*[!a-z0-9_-]*) echo "bad plugin id" >&2; exit 2;; esac        # no dots, slashes or spaces: an id names a folder
S=$FOLDER/.store
mkdir -p "$S"
state() { printf '%s\n%s\n' "$1" "$2" > "$S/$ID.state.new" && mv "$S/$ID.state.new" "$S/$ID.state"; }   # whole or not at all: a reader never sees half
fail() { state failed "$1"; rm -rf "$T"; exit 1; }
T=$(mktemp -d) || exit 1
state working "Downloading"
curl -fsSL --retry 3 -o "$T/file" "$URL" || fail "The download failed ($URL)"
if [ "$ID" = list ]; then
    head -c 1 "$T/file" | grep -q '{' || fail "That is not a plugin list"
    mv "$T/file" "$S/store.json" && printf '%s\n' "$URL" > "$S/address.txt"
    state done "List updated"; rm -rf "$T"; exit 0
fi
state working "Checking"
if [ "$SHA" = "-" ]; then       # a package file downloaded by hand: there is no list to check it against, so only a file on this computer
    case "$URL" in file://*) ;; *) fail "A download needs its checksum";; esac
else
    GOT=$(sha256sum "$T/file" | cut -d' ' -f1)
    [ "$GOT" = "$SHA" ] || fail "The file is not the one expected (checksum differs); nothing was installed"
fi
if tar -tzf "$T/file" | grep -qE '(^/|(^|/)\.\.(/|$))'; then fail "The package has a path outside itself; nothing was installed"; fi
state working "Unpacking"
mkdir -p "$T/new"
tar -C "$T/new" -xzf "$T/file" || fail "Could not unpack the package"
[ -s "$T/new/plugin.json" ] || fail "The package has no plugin.json"
grep -q "\"id\": *\"$ID\"" "$T/new/plugin.json" || fail "The package is not the plugin $ID (its plugin.json names another)"
rm -rf "$FOLDER/$ID.old"
[ -d "$FOLDER/$ID" ] && mv "$FOLDER/$ID" "$FOLDER/$ID.old"
mv "$T/new" "$FOLDER/$ID" || { [ -d "$FOLDER/$ID.old" ] && mv "$FOLDER/$ID.old" "$FOLDER/$ID"; fail "Could not install"; }
rm -rf "$FOLDER/$ID.old"
if [ "$SHA" = "-" ]; then state done "Installed from a file (not checked against the store list)"; else state done "Installed"; fi
rm -rf "$T"
