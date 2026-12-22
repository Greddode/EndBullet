# Editor sources

One folder per part of the editor. Headers are included by their path from here, for example
`#include "app/editor.h"`.

| Folder      | What is in it |
|-------------|---------------|
| `app/`      | `main.c`, editor state, actions and shortcuts, settings, Play, game modules and builds, autosave, log, console, templates |
| `undo/`     | the command history and its commands |
| `scene/`    | scene editing, selection, prefabs, inspector drawers |
| `assets/`   | the Files panel, thumbnails, the asset inspector, missing assets |
| `viewport/` | the 3D view, gizmos, colliders, terrain and tile tools |
| `script/`   | the built-in script editor: documents, view, text buffer, Lua lexer |
| `ui/`       | Nuklear setup, docking, theme and every panel (`nk_*.c`) |
| `templates/`| new-project templates and the built-in game |
| `tests/`    | unit tests (`test_<module>.c` builds with `<module>.c`) |
| `third_party/` | Nuklear and sokol_nuklear |
