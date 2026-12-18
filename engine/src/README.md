# Engine sources

One folder per part of the engine. Public headers stay in `engine/include/engine/`, so games
include `engine/<module>.h` whatever folder the code is in. A private header lives next to its
code and is included by its path from here, for example `#include "physics/physics_internal.h"`.

| Folder      | What is in it |
|-------------|---------------|
| `core/`     | app loop, input, config, log, jobs and threads, crash reports, reflection, paths, networking, screenshots |
| `ecs/`      | the entity world, scenes, prefabs, scene asset references |
| `assets/`   | the asset database, importers (glTF, FBX, OBJ), model cooking, materials, atlases, asset dependencies |
| `io/`       | files and formats: vfs, packs, binary JSON, save files, projects, migrations, export |
| `graphics/` | drawing the scene: models, animation, lights and shadows, sky, particles, 3D lines, pixel painting |
| `audio/`    | sounds in the world: buses, 3D gain and panning, sources, music fades |
| `physics/`  | bodies, shapes, queries, the character controller |
| `scripting/`| the Lua VM, scripts on entities, Lua saves |
| `gui/`      | the retained UI (Gui, UI.* in Lua) and the immediate-mode UI |
| `gameplay/` | content registry, events, clocks, stats, random numbers (the Lua side is in `engine/lua/`) |
| `runtime/`  | the game host: GameAPI, Play, levels |
| `world/`    | terrain, voxel chunks, noise |
| `third_party/` | cJSON and the asset libraries' implementation file |

The renderer is `engine/render/`, raylib's API over sokol is `engine/rlcompat/`.
