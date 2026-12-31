#!/usr/bin/env python3
"""Builds store.json (engine/pluginstore.h) from the plugin packages in a folder.

    make-index.py <folder with EndBullet-plugin-*.tar.gz> [--approved approved.json] > store.json

With --approved, only plugins a person approved (packaging/store/approved.json) are listed; the others are named on stderr.

Each package's own plugin.json gives the plugin; its file name gives the platform; the checksum and size are measured here.
The urls are the file names: relative to store.json, which is published beside the packages (as files of one release).
"""
import hashlib, json, os, re, sys, tarfile

folder = sys.argv[1]
approved = None
if "--approved" in sys.argv:
    approved = json.load(open(sys.argv[sys.argv.index("--approved") + 1]))
plugins = {}
for name in sorted(os.listdir(folder)):
    m = re.match(r"EndBullet-plugin-(.+)-(\d[^-]*(?:-[A-Za-z0-9.]+)?)-(linux-x86_64|windows-x64|any)\.tar\.gz$", name)
    if not m:
        continue
    path = os.path.join(folder, name)
    with tarfile.open(path) as t:
        meta = json.load(t.extractfile("./plugin.json") if "./plugin.json" in t.getnames() else t.extractfile("plugin.json"))
    sha = hashlib.sha256(open(path, "rb").read()).hexdigest()
    entry = plugins.setdefault(meta["id"], {k: v for k, v in meta.items()})
    entry.setdefault("packages", {})[m.group(3)] = {"url": name, "sha256": sha, "size": os.path.getsize(path)}
if approved is not None:
    for pid in [p for p in plugins if p not in approved]:
        print(f"not listed: {pid} is not approved (packaging/store/approved.json)", file=sys.stderr)
        del plugins[pid]
json.dump({"format": 1, "plugins": list(plugins.values())}, sys.stdout, indent=2)
print()
