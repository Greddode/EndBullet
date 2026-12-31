# The Plugin Store

Some parts of EndBullet are not in the main download. They are plugins you install once, from the store, and then use in every project, offline.

**Edit > Plugin Store...** opens the store in a window of its own (a second `ebeditor` started with `--store`, so it can sit on another screen). Pick a plugin to see what it does, how big the download is and what it needs, then **Install**, **Update** or **Remove**. The editor notices an install by itself: no restart.

Nothing goes online until you open the store (or press Refresh). A list kept from the last visit is shown when you are offline, and installed plugins never need the internet.

| Plugin | What it is |
|---|---|
| `javascript` | Scripts in JavaScript (.js), with TypeScript declarations |
| `python` | Scripts in Python (.py), with type stubs |
| `engine-source` | The engine's source, for games with their own C code (New project > C game code) |

A project that has .js or .py scripts, or C code, and does not have the plugin says so (Play, Export and New project name the plugin and point to Edit > Plugin Store).

## How it works

- **Package:** `EndBullet-plugin-<id>-<version>-<platform>.tar.gz` (`linux-x86_64`, `windows-x64`, or `any`), with a `plugin.json` at its top and the plugin's files.
- **List:** `store.json`, a file of the engine's release (`releases/latest/download/store.json`, or the address in `EB_STORE_LIST`). It names each plugin, its category, description, version, the engine version it is for (`major.minor`), what it needs, and each platform's package with its SHA-256 and size. Relative addresses are relative to the list.
- **Install:** `tools/get-plugin.sh` (Linux) or `tools/get-plugin.ps1` (Windows) downloads the package, checks the SHA-256, refuses any path that leaves the package, requires a `plugin.json`, unpacks it beside the old copy and swaps it in only when complete. A failed install leaves what was there.
- **Where:** `~/.local/share/endbullet/plugins/<id>/` (Windows `%LOCALAPPDATA%\EndBullet\plugins\<id>\`); `EB_PLUGINS` overrides it.
- **Export:** an exported game carries only the script runtimes its scripts use, taken from the installed plugin; players download nothing.

## Making the packages (releases)

`packaging/linux/build.sh` and `packaging/windows/build.sh` write the packages into `dist/` (`packaging/store/make-packages.sh`; what is in each plugin is in `packaging/store/plugins.json`). The Release workflow then makes `store.json` from all of them (`packaging/store/make-index.py`) and attaches it to the draft release with the packages. Publishing the release publishes the store list for that version.

Testing against a local server: build packages into a folder, run `make-index.py` on it, serve it (`python3 -m http.server`) and start the editor with `EB_STORE_LIST=http://127.0.0.1:8000/store.json EB_PLUGINS=/tmp/plugins`.

Only official plugins are listed. Plugins from other people need a review first (a later step).
