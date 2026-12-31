# EndBullet

EndBullet is a game engine and editor written in plain C11 on [sokol](https://github.com/floooh/sokol). Games use raylib's API through a compatibility layer, so raylib itself isn't needed. Scripting is Lua 5.4, and you can make a whole game without a compiler.

**Just want to try it?** Go to [[Installing]], then [[Getting Started]].

## Where to go

| I want to... | Read |
|---|---|
| Install the editor on Windows or Linux | [Installing](Installing) |
| Make my first project and play it | [Getting Started](Getting-Started) |
| Learn the editor panels, terrain, lights, materials | [Editor Guide](Editor-Guide) |
| Write game scripts | [Lua Scripting](Lua-Scripting) and [Lua API Reference](Lua-API-Reference) |
| Script with nodes, or drive animation with a state machine | [Visual Scripting](Visual-Scripting), [Animation Graphs](Animation-Graphs) |
| Make menus, a HUD and text | [Game UI](Game-UI) |
| Make a 2D game: sprites, animation, tile maps, 2D physics | [2D Games](2D) |
| Build gameplay: saves, items, dialogue, AI | [Gameplay Systems](Gameplay-Systems) |
| Build a tile-based game: grid levels, generated or hand-made rooms | [Tile Grid](Tile-Grid) |
| Scatter trees and grass, play sounds in 3D, animate characters | [Scatter](Scatter), [Audio](Audio), [Animation](Animation) |
| Make cutscenes, camera moves and timed events | [Timeline](Timeline) |
| Cut holes in terrain, add water and roads, build walls and fences along a curve, flatten ground, stream a huge world | [Terrain Holes and Surfaces](Terrain-Holes-and-Surfaces), [Water, Roads and Flattening](Water-Roads-and-Flattening), [Splines](Splines), [Terrain Streaming](Terrain-Streaming), [Post-Processing](Post-Processing) |
| Load a huge world in pieces around the player, saving only what changed | [World Cells](World-Cells) |
| Look up a key | [Keyboard Shortcuts](Keyboard-Shortcuts) |
| Send my game to someone | [Exporting Games](Exporting-Games) |
| Build the editor from source | [Building from Source](Building-from-Source) |
| Make installers and releases | [Packaging and Releases](Packaging-and-Releases) |
| Fix a problem | [Troubleshooting](Troubleshooting) and [FAQ](FAQ) |
| Help with the code | [Contributing](Contributing) |

## What's in the engine

- **Rendering**: `eb_render` on sokol_gfx, with OpenGL 4.3 or Direct3D 11 on Windows.
- **World**: an ECS with scenes, prefabs, heightmap terrain (holes, roads, water, streamed worlds far bigger than memory), instanced foliage scatter, voxel chunks with liquids, physics (shapes, queries, character controller, simple rigid bodies), frustum culling, lights, shadows, sky, particles, positional 3D audio and skeletal animation with crossfades, bone sockets and first-person arms.
- **Game UI**: Labels, buttons, panels and containers as scene entities, made in the editor's UI workspace.
- **Gameplay toolkit**: physics queries and triggers, levels and saves, random numbers, a game clock, events, stats, a content registry, a tile grid, inventory, dialogue, shops, pathfinding and AI.
- **Code**: Lua 5.4 scripts with hot reload, bindings generated from `EB_SCRIPT` headers, reflection, a job system and networking.
- **Assets**: an asset database with stable GUIDs, model cooking, and export to a game program plus a `.pak` archive.
- **Editor**: dockable panels, undo and redo for everything, autosave and crash recovery, a built-in Lua code editor, and rebindable shortcuts.

## Links

- [Source code](https://github.com/Greddode/EndBullet) and [Releases](https://github.com/Greddode/EndBullet/releases)
- [Report a bug](https://github.com/Greddode/EndBullet/issues)
- Licence: [Mozilla Public License 2.0](https://github.com/Greddode/EndBullet/blob/main/LICENSE)
