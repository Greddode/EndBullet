# World cells: a big world in pieces

A game world with thousands of buildings, trees and props does not have to be one scene. Cut it into a grid of
**cells**, one scene file each, and the engine loads the ones near the player and unloads the rest. What the
player changed is the only thing a save has to keep.

## Set it up

1. Make a folder for the cells, for example `world/cells`.
2. Put a **WorldCells** component on an entity in your scene (the starting scene or a level) and set:

| Field | Meaning |
|---|---|
| Folder | The project folder with the cell files |
| Cell size | Side of one cell in metres (default 512) |
| Load radius | Cells loaded around the focus: 1 loads a block of 3 x 3 |
| Keep radius | Cells further than this unload. Keep it a little bigger than the load radius so walking back and forth does not reload |
| Axis | XZ for a 3D ground, XY for a 2D world |
| Follow | The name of the entity to load around (the player). Empty: the main camera |
| Keep changes | Remember what changed in a cell when it unloads |
| Budget ms | Most milliseconds a frame spends on comparing and unloading cells |

3. Put the cell files in the folder, named by their column and row: `c0_0.scene`, `c-1_3.scene`. The cell at column `x`
   and row `z` covers positions from `x * size` up to `(x + 1) * size` (on the ground axes). A cell with no file is an
   empty cell. A cell file is an ordinary scene: open it in the editor and edit it like any other. Entities in it sit at their
   real world positions.

In the editor, the viewport draws the cell grid around the camera (a tint by how many entities fall in each cell, red when a cell holds
too many) and the **World Cells** panel has a **Cut this scene into cells** button: build the world as one scene, cut it, and
the cell files are written to the folder (entities of the whole scene, such as the camera, lights and sky, stay in the scene). To do
the same from a script, call `WorldCells.Split("big.scene", "world/cells", 512, 0)` from a script (or
`WorldCells_Split` from C). Every top-level entity, with everything under it, goes into the cell its position is in.

You can have more than one WorldCells component: a 512 m one for open land and a 128 m one with its own folder for a
dense town. Each one loads on its own.

## What happens while the game runs

- Cells near the focus are read and parsed on **worker threads**. Moving fast does not stall the frame.
- The entities of a cell are made on the main thread, **one cell a frame**. A cell of 2,000 entities takes about 10 ms, 5,000 about
  30 ms: keep dense areas in small cells.
- The game starts with the cells around the start already there (`WorldCells.LoadNow()` does the same after a jump
  across the map).
- Each loaded cell has a root entity named `Cell x,z`; its entities are its children. `WorldCells.RootAt(x, z)` finds it.
- A top-level entity that moves into another loaded cell is handed over to it, so a wandering creature stays as long as
  it is near. Entities that are not in a cell (the player, a HUD) are never touched.
- `WorldCells.IsLoaded(x, z)`, `Loaded()` and `Pending()` tell a script what is there.

## What is saved

The cell files are never written by the game. When a cell unloads, its entities are compared with the file, and the
difference is kept: entities that are gone, new, or changed. When the cell loads again the difference is put on top of the file.

- `Save.game(slot)` keeps all of it in the save (a `world_cells` section), and `Save.load_game` brings it back. Nothing to do in your scripts.
- Changing levels keeps it too, and `Content.forget()` (a new game) clears it.
- Entities are found by their id (scene files keep stable ids), so you can edit a cell file after saves exist: what the
  player did not touch follows your edits, new entities in the file appear, and an entity the player changed stays as it
  was saved, even if you deleted it from the file since.
- In C: `WorldCells_State` gives the changes as text and `WorldCells_Restore` takes them back.

## Navigation per cell

Give a cell its own baked navigation mesh: `c0_0.navmesh` beside `c0_0.scene`. It is read with the cell and kept while the cell is loaded.
While tiles are loaded, `NavAgent`s and `Navigation.find`, `nearest` and `blocked` use them instead of the level's single mesh.

- **Bake:** run the game with the cells around the area loaded and call `Navigation.bake_cells()` from a script (or `WorldCells_BakeNav` in C).
  Each loaded cell is baked over its own box, with the first NavSurface's agent size, slope, cell size, layers and height range. Cells that already
  have a file are skipped unless you pass `true`. A big cell at a fine cell size takes seconds: use 1 m or more for big cells.
- **Paths** across cells go tile by tile, crossing where two neighbouring meshes meet. Because the choice is made tile by tile, a path can be a
  little longer than the best one over a single mesh. A target in a cell that is not loaded ends where the loaded tiles end (the agent walks there,
  and goes on once the next cell arrives).
- `Navigation.walkable` tests a straight line inside one tile only.

## Limits

- Entities in a cell file may refer to each other, but not to entities in another cell.
- Cells only load while the game runs, not in the editor's viewport: open a cell file to edit it.
- Physics colliders of a new cell are added to the physics world together; the broadphase tree is rebuilt when that happens
  (a few milliseconds with thousands of colliders).
- Navigation can be per cell (below). Agents' obstacles (NavObstacle) are applied to every loaded tile.
- Cell size and folder cannot change while the game runs without reloading every cell.

## Numbers

`bench_worldcells [entities per cell] [cell size]` flies across eight columns of cells (4-core cloud machine, no GPU,
models with no mesh files, so only the scene work shows):

| Entities per cell | First 9 cells | Walk: average frame | Walk: worst frame |
|---|---|---|---|
| 500 | 43 ms | 0.7 ms | 3 ms |
| 2,000 | 180 ms | 2.0 ms | 11 ms |
| 5,000 | 480 ms | 4.8 ms | 28 ms |

The walk crosses about six cells; the worst frame is the one that made a cell.
