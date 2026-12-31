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
| `network/`  | multiplayer: the UDP transport, sessions, shared entities (`Network` in scripts) |
| `scripting/`| scripts on entities, the languages they run in (`script_language.h`; all but Lua are in `engine/languages`), the Lua one, Lua saves |
| `gui/`      | the retained UI (Gui, UI.* in Lua) and the immediate-mode UI |
| `gameplay/` | content registry, events, clocks, stats, random numbers (the Lua side is in `engine/lua/`) |
| `runtime/`  | the game host: GameAPI, Play, levels |
| `strategy/` | overhead camera, fog of war, minimap data, the game's speed; their Lua parts (selection, orders, placement) are in `engine/lua/strategy.lua` |
| `mesh/`     | editable meshes (.emesh): shapes, edit operations, baking to models, OBJ, the EditMeshRef component |
| `world/`    | terrain, voxel chunks, noise |
| `third_party/` | cJSON and the asset libraries' implementation file |

The renderer is `engine/render/`, the platform layer (window, input, audio, math, files) over sokol is `engine/platform/`.
