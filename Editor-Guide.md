# Editor Guide

The window is made of dockable panels: **Scene** (the entity tree), **Inspector**, **Viewport**, **Files**, **Project**, **Game** and **Log**. Specialised panels (Terrain Tools, Terrain, Tile Tools, Graph, Sprite Sheet, Tile Map, Add-ons, Profiler) start closed: the terrain and tile panels open when you pick that tool, the others when you open a file that needs them, and every panel can be opened from the **View** menu. Drag a panel's tab to move or dock it. The **3D**, **2D**, **UI** and **Script** tabs at the top switch between the 3D view, the straight-on 2D view, the UI workspace and the built-in script editor (Ctrl+F2, Ctrl+2, Ctrl+F4 and Ctrl+F3).

## Camera

| Do this | To |
|---|---|
| Hold right mouse + W A S D | Fly (Q down, E up, Shift faster) |
| Mouse wheel while flying | Change fly speed |
| Mouse wheel | Move forward and back |
| Middle mouse drag | Pan |
| F | Frame the selection, or the terrain |
| Short right-click | Context menu for what is under the mouse |

## Scene

- **Create**: right-click, or **+ Entity**. You can make an entity, camera, terrain, sun, point, spot and area light, particles, fog and sky.
- **Select**: click, or Ctrl+click to add and remove. Select several entities to edit a shared value on all of them.
- **Transform**: W move, E rotate, R scale, then drag the gizmo.
- **Place copies**: Shift+click on the ground drops a copy of the selection.
- **Organise**: right-click in the Scene tree for Create child, Duplicate (Ctrl+D), Rename (F2), Delete (Del), **Save as prefab** and, on an instance, **Save as prefab variant** (see Prefabs).
- **Inspector**: shows each component, with **Add component** for more. Fields can have tooltips, drawers and a reset button.

## Terrain

Create a terrain, then use the Terrain tool.

| Key | Brush |
|---|---|
| 1 | Raise |
| 2 | Lower |
| 3 | Smooth |
| 4 | Flatten |
| 5 | Noise |
| 6 | Paint |
| [ and ] | Smaller / larger |

More brushes in the same panel: **Hole** and **Fill** (cut whole cells out of the ground for cave mouths, pits and tunnels, see [[Terrain Holes and Surfaces]]), **Level** (a flat plateau for buildings, camps or arenas, see [[Water, Roads and Flattening|Water-Roads-and-Flattening]]) and **Road** (click points, press Enter: the ground is levelled and a layer painted along them). **Brush places Scatter copies** turns the brush into a foliage brush (see [[Scatter]]). **Import heightmap** reads 16-bit PNGs and `.r16` files. Terrains bigger than memory, such as an 8 x 8 km world, are streamed in regions: the panel's **Regions** section shows them, and you click one to fly there (see [[Terrain Streaming]]).

Radius, Strength and Falloff are sliders in the Terrain panel. There are four paint layers (Grass, Dirt, Rock, Sand); give each a texture from Files or keep a plain colour. Esc leaves the tool. Strokes are undoable.

## Game UI

The **UI** workspace shows the game's screen, where you add and arrange labels, buttons, panels and more. They are entities in the scene. See [[Game UI]].

## Tile tool

For games built on the Grid, the **Tiles** button in the viewport toolbar turns on the tile tool, and the **Tile Tools** panel holds its settings. The palette comes from the tile definitions in the project's content files (the `content` list in `project.json`). Choose Paint, Erase or Rectangle, turn tiles with the **Turn** button, pick the floor (**Floor -** / **Floor +**), and set the cell size and floor height (they are saved in `project.json`, where the game's Grid reads them). **Reload tiles from content files** after editing the definitions. Each stroke is one undo step. Hand-made rooms: **Select cells** drags a box over cells you painted, a name and **Save selection as piece** make a reusable `.piece`, and **Put down piece** stamps one (R turns it). The generator can then build levels out of your pieces. See [[Tile Grid]].

## Materials, lights, shadows, sky, particles

- **Materials**: Files > right-click > **New material** makes a `.mat` file. Select a model in Files to set the material or texture of each of its parts.
- **Lights**: sun, point, spot and area. Adjust in the Inspector. Up to 64 point, spot and area lights are used at once: when there are more, the nearest to the camera win.
- **Point and spot shadows**: tick **Cast Shadows** (`cast_shadows`) on a point or spot light. They are realtime and share a limited atlas (a spot light takes one map, a point light six), so only the nearest shadowed lights get them. Turn them on only where they matter.
- **Shadows**: press **Bake shadows** in a light's Inspector after moving things. This is a whole-scene sun shadow map, not lightmaps.
- **Sky**: a colour or a panorama picture.
- **PostFx**: exposure, tone mapping, bloom, vignette and distance fog (see [[Post-Processing]]).
- **Particles**: emitters with shapes, colour and size over life, and alpha or additive blending.
- **Fog**: Create fog.

## Snapping

Under the Select tool's buttons are the snapping controls: **Snap** (Y) and three step sizes: **Move** (0.1 to 8 m), **Turn** (1 to 90 degrees) and **Scale** (a step in the scale value, so 1.4 goes to 1.5). With snapping on, a gizmo drag moves in whole steps, turns in whole steps and scales in whole steps. **World grid** makes a move land on the grid of the world (so an entity that started off the grid is pulled onto it); with it off a move steps from where the drag began. Hold **Ctrl** while dragging to flip snapping for that drag. A snapping move draws its grid. The settings are kept between sessions.

## Mesh tool and add-ons

Build level geometry with the [[Mesh Tool|Mesh-Tool]]: right-click in the 3D view to create a shape, then press **Edit mesh** in the inspector to edit its vertices, edges and faces, combine meshes with booleans, sculpt and paint them, or place UVs in the **UV Editor**. The **Add-ons** panel turns add-ons on and off; see [[Add-ons]].

## Draw distance and far-away models

- A **Model** component's **Draw distance** hides it beyond that many metres from the camera (0: the project's default, -1: always drawn). The distance is to the nearest point of the model's box.
- The project default is `"draw_distance": "300"` in `project.json` (applies while the game runs), or `Scene.SetDrawDistance(300)` from a script.
- Add a **ModelLod** component to draw one or two simpler model files from the distances you give. Shadows follow the same rules.

## Files panel

Shows thumbnails and a preview, and for each asset what it **Uses** and what it is **Used by**. Renaming or moving a file updates every reference to it. A reference to a missing asset shows a placeholder instead of breaking the scene.

## Play and debug

| Key | Action |
|---|---|
| F5 | Play / Stop |
| F6 | Pause / Resume |
| F7 | Step one frame |

While playing, the Scene tree and Inspector show the live game; changes there are thrown away on Stop. Scripts reload when you save them, keeping their values.

**Log** (Ctrl+Shift+L): every message from the engine, editor, game and build, with Info/Warnings/Errors toggles, search, folded repeats and copy. Click a line to read all of it. Errors that arrive while the Log is hidden show at the right of the menu bar. The last row of the Log is a **Lua console** that runs a line in the playing game.

**Profiler** (View > Show profiler, Ctrl+Shift+P): a graph of the last 240 frames (the whole frame behind, the frame's own work in front, lines at 60 and 30 fps) and a table of timed zones sorted by their average over the last second, with the worst time and the calls in the latest frame. Zones are inclusive, so a zone inside another is counted in both. **Freeze** stops the picture so you can read it, **Copy** puts the table on the clipboard, **Clear** forgets the history. Games can time their own code with `Profiler_Begin` / `Profiler_End` in C (`engine/profiler.h`).

## Undo, autosave, saving

Every change is a command that keeps only what it changed, so undo is cheap: create, delete, reparent, add or remove component, rename, value edits, terrain strokes, voxel strokes and prefab files.

Two minutes after an unsaved change, the editor writes a copy to `<project>/.editor/autosave/`. If the editor closes unexpectedly, it offers **Recover** or **Discard** next time. Set `autosave_seconds` in `editor.cfg` (0 turns it off); **File > Autosave now** writes one at once.

## Settings and rebinding keys

**Settings** (Ctrl+,): UI scale, font size, theme, camera and file options.

Shortcuts live in `shortcuts.cfg` (see [[Installing]] for where). Edit it, then **Edit > Reload shortcuts**:

```
edit.redo = Ctrl+Shift+Z, Ctrl+Y
file.export = none
```

A macro runs several actions as one undo step and appears in the Edit menu:

```
macro.two_copies = scene.duplicate, scene.duplicate | Ctrl+Alt+D
```

See [[Keyboard Shortcuts]] for the defaults.
