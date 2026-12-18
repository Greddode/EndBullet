# Changelog

All notable changes to EndBullet. The version is set once, in the top `CMakeLists.txt`.
Entries are grouped by what you can see: the editor, the game's Lua API, and the engine.

## Unreleased

### Editor

- **Streamed terrain worlds** (Terrain panel): terrain bigger than memory, such as the 8 x 8 km Wetlands. The
  **Regions** section shows the world as a grid (green loaded, blue on disk, orange changed, a white frame where the
  camera is); click a region to fly there. **Create empty world** makes a flat 2 x 2 to 16 x 16 grid of 512 m regions,
  and **Make this terrain region 0, 0 of a world** turns an existing map into one, keeping its ground, holes, paint and
  layers. Brushes, Level, Road, holes and undo work across region borders, and Save writes only the regions that
  changed. The status line shows how many regions are in memory. Importing a heightmap into a world is written as it goes
  and cannot be undone.
- **Level brush** (Terrain tool): a flat plateau at the height where you start the stroke, blending out by Falloff.
  For village sites. Undoable like every brush.
- **Road tool** (Terrain tool): click points along the road, Enter lays it. The ground is levelled along the line
  (with a soft shoulder each side) and a layer is painted on the road. One undo step.
- **Water**: add a `Water` component to an entity (its height is the water's surface).

- **Hole and Fill brushes** in the Terrain tool (shift swaps them). A hole is a whole cell with no ground, for
  dungeon entrances and cave mouths. Undo and redo work, and the terrain's Layer look has a **Surface** name field.
- **Import heightmap** reads 16-bit PNGs and square `.r16`/`.raw` files (World Machine, Gaea and so on) at full
  precision, so slopes no longer show 256-step terraces.

### Game Lua API and engine

- **Terrain streaming** (`terrain.h`, "Streaming"): a `Terrain` can be a world of up to 64 x 64 regions (16 x 16 of
  512 m at 1 m is 8 x 8 km), each its own terrain file beside a small index file (`"format": 3`). Only the regions
  around a point stay loaded (3 x 3 by default, about 40 MB with meshes); they are read on the job system and their
  meshes built a few tiles a frame, so nothing hitches. A coarse far mesh of the whole world fills in beyond them and
  fades into the fog. Every `Terrain_` function works across region borders (`HeightAt`, `NormalAt`, `Raycast`, `IsHole`,
  `SurfaceAt`, brushes, roads, undo). Over a region that is not loaded, queries find nothing (or load it, with
  `Terrain_SetQueryMode`), there is no collider, and characters and bodies stand still instead of falling.
  New: `Terrain_CreateWorld`, `Terrain_MakeWorld` (an old single-file terrain as part of a world), `Terrain_Stream`,
  `Terrain_StreamWait`, `Terrain_StreamSettings`, `Terrain_StreamInfo`, `Terrain_RegionState`, `Terrain_IsDirty`;
  Lua: `Terrain.IsLoadedAt(x, z)`, `Terrain.Regions()`, `Terrain.RegionCells()`. Single-file terrains load and
  behave as before. Saving to another path (autosave) writes only the changed regions.
- **Terrain meshes** are built one level of detail at a time, only for tiles in view, with the CPU copy freed after
  upload: much less memory for big maps, and far fewer draw calls.
- **Water** (`water.h`): a `Water` component draws a see-through, lit sheet (size, tint, opacity) at its entity's
  height. `Water.LevelAt(x, z)`, `Water.Contains(pos)` and `Water.Depth(pos)` tell where the water is (swimming,
  splashes and wading are the game's). Overlapping sheets: the highest wins.
- **Roads and plateaus in C**: `Terrain_ApplyRoad` and the `TERRAIN_BRUSH_LEVEL` brush.
- **Terrain holes**: nothing is drawn in a hole, rays and physics (bodies, characters, sweeps) pass through it.
  `Terrain.IsHole(x, z)`, `Terrain.HoleCount()`; in C also `Terrain_SetHole`/`Terrain_GetHole`. Saved with the terrain
  (a `.holes.raw` next to it, only when there are holes) and in game saves.
- **Ground type under a point**: every layer has a surface name (grass, dirt, rock, sand by default, renamable).
  `Terrain.SurfaceAt(x, z)` gives the name of the strongest layer, `Terrain.LayerAt` its number; both give "" / -1
  over a hole or off the map.
- `Terrain_ImportHeightFile` (C): the importer behind the editor button, no raylib `Image` needed.

## 0.2.0 (2026-12-17)

Everything since 0.1.2.

### Game UI

- **Game UI system** (`gui.h`): Godot-style UI elements that live in the scene as entities (a
  `Control` plus one element component): Label, Button, TextBox, Image, Panel, CheckBox, Slider,
  ProgressBar, and the layout containers Column, Row, Grid, Center and Margin. They are placed by
  anchors and offsets on a Canvas designed at 1280x720 that scales with the window. Layout, input
  and drawing are systems over plain-data components.
- **UI workspace** in the editor, next to 3D and Script (Ctrl+F4): the game's screen at a chosen
  size, where elements are added, picked, dragged, resized and anchored with Godot's presets, with
  snapping, zoom and pan.
- **Lua `UI` table**: `UI.find`, `UI.text`, `UI.set_text`, `UI.show`, `UI.hide`, `UI.visible`,
  `UI.rect`, `UI.focus`, `UI.wants_mouse`, `UI.wants_keyboard`, `UI.pressed`, `UI.create`,
  `UI.connect`, and `on_pressed`, `on_toggled`, `on_text_submitted` and similar callbacks on an
  element's own script. While a TextBox is typed in, the game sees no keys; over a button, no clicks.
- **UI kit additions**: drag and drop, scrolling lists, typewriter text, icons, and tooltips that
  follow the mouse.
- **Template HUDs**: Blank and Third Person build their help text and HUD from UI entities (a coin
  counter and `hud.lua` in Third Person, a help panel with a Hide button in Blank).
- The embedded Inter font moved into the engine (`engine/fonts`).

### Gameplay API (Lua)

- **Physics**: `Physics.raycast`, `Physics.sweep` (sphere and capsule), `Physics.overlap`,
  `Physics.inside`, `Physics.impulse`, `Physics.wake`, `Physics.gravity` and `Physics.set_gravity`,
  with layer masks and options. Trigger colliders call `on_trigger_enter` and `on_trigger_exit` on
  both scripts and emit `trigger.enter` and `trigger.exit` events.
- **Levels**: `Level.load` (keeping chosen entities such as the player), `Level.add`,
  `Level.current`. A level can be a scene file or built by code (`build = fn`). Each level scene can
  bring its own terrain, or none.
- **Saves**: `Save.write`, `Save.read`, `Save.list` and friends for Lua tables (the old file is kept
  as `.bak`), and `Save.game`, `Save.load_game` and `Save.info` for whole games: level, content
  entities, remembered levels, Rng, Clock and your own registered sections.
- **Game core**: `Rng` (seeded, repeatable, with dice rolls and separate streams), `Clock` (real-time
  ticks or turn-based `Clock.advance`, with a job scheduler), `Events` (a named event bus with
  wildcards, `post`, and owners), and `Stats` (named numbers with flat, percent, mult and set
  modifiers, min, max and timed sources).
- **Content registry**: items, monsters and anything else defined as data in `.json` or `.lua`
  files, with kinds, defaults and required fields. `Content.spawn`, `Content.data`, and a
  `ContentRef` component. Levels remember their content, so a monster killed there stays dead.
- **Grid**: tile levels made of entities (`GridCell`): `Grid.set`, `fill`, `box`, `walkable`,
  `opaque`, `los`, text maps with `Grid.load_map`, and generated dungeons with `Grid.generate` and
  `Grid.build`.
- **Inventory, Dialogue and Shop**: the rules for an inventory, branching dialogue with flags and
  conditions, and a store, with no UI in them, plus **Widgets**: a window, an item grid, a scroll
  list, a typed-out dialogue box, a tooltip and a shop screen.
- **Path and AI**: A* (`Path.find`, `Path.reachable`) and state-machine AI that thinks in real time
  or in turns, with the behaviours hunter, patrol, flee and ranged.
- **Input**: `Input.SetMouseLocked` and `Input.MouseLocked`. The Third Person template locks the
  mouse while playing; Tab frees it for the UI and a click takes it back.

### Rendering

- Up to **64 point, spot and area lights** at once (the nearest are used; was 16).
- **Shadows for point and spot lights**, off by default and switched on per light with
  `cast_shadows` (a shared atlas of depth maps: a spot light takes one tile, a point light six).

### Editor

- **Tile paint tool** for the game's Grid: a palette from the project's content files, paint, erase
  and rectangle modes, rotation, floors, and a cell size kept in `project.json`. One undo step per
  stroke.
- **New project page**: pick Blank or Third Person; each template is a folder in
  `editor/templates/projects`.
- The Start page forgets recent projects whose folder no longer exists, and checks again while it
  is open. It resizes with the window and scrolls.
- **Export** builds the game program when it is missing, and exported games load their scene and
  scripts from the `.pak`.

### Source layout

- `engine/src` and `editor/` are split into one folder per part (engine: core, ecs, assets, io,
  graphics, physics, scripting, gui, gameplay, runtime, world; editor: app, undo, scene, assets,
  viewport, script, ui). Each has a README listing its folders. Public headers stay in
  `engine/include/engine/`, so games include them as before.

### Fixed

- Events stopped calling handlers after the first 256 of one event.
- Loading a saved game in the start scene made duplicate content entities.
- A level built by code kept the previous level's terrain.
- `UI.pick` picked elements that ignore the mouse, so drag and drop never dropped; a drag ate the
  next click. `UI.mouse` returns nil outside the game view.
- `Grid.load_map` treated a one-line map as a file name.
- Scroll lists passed the wrong row index, dialogue choices went to the newest dialogue box, and
  item counts were hidden under their icons.
- The editor could swap out, lose the undo of, or save the edited terrain during Play.
- MSVC builds of `content.c` and `rng.c`.

- Deleting in the Files panel no longer crashes the list, and Delete must be confirmed on the same
  selection.
- A character sliding or being pushed out of a collider no longer keeps that speed as running speed,
  and the camera follows stair steps smoothly.
- Exported Lua games failed to start because the packed scene was looked up on disk.
- CMake: the embedded font is listed once as a configure input (Ninja error "defined as an output
  multiple times").

## 0.1.2

- **One version number**: set once in `project(EndBullet VERSION ...)` and shown in the editor's
  title, start screen and Help > About, logged at startup, and printed by `--version` (also in
  exported games).
- **Crash reports that are never silent** (`crash.h`): the editor and exported games write
  `log.txt` and, on a crash, `crash-<date>.txt` (version, system, backtrace, end of the log) and
  show a dialog saying where it is. A game also shows its first Lua error in a dialog.
  `ebeditor --crash-test` crashes on purpose.
- A larger message buffer in `crash.c` for GCC's Release truncation check.

## 0.1.1

Linux packages (`.deb`, Arch `PKGBUILD`, AppImage, tar.gz) in the tag release, and a local MSVC
build script (`packaging/windows/build-msvc.sh`). See the
[releases page](https://github.com/Greddode/EndBullet/releases) for earlier versions.
