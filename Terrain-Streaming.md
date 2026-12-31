# Terrain streaming

How to make, edit, save and use terrain that is bigger than memory: a world of regions, loaded around the camera
or the player. The default (16 x 16 regions of 512 m, 8 x 8 km) is an example of the size it is meant for, not a limit: any grid up to 64 x 64 regions works.

## The model

- A **world** is a square grid of **regions**. The default is 16 x 16 regions of 512 m at 1 m spacing, 512 x 512 cells
  each: 8192 m a side. Up to 64 x 64 regions of 64 to 2048 cells (a multiple of 32) are allowed.
- A world is still a `Terrain *`. Everything in `terrain.h` works on it: `Terrain_HeightAt`, `Terrain_NormalAt`,
  `Terrain_Raycast`, `Terrain_IsHole`, `Terrain_SurfaceAt`, `Terrain_ApplyBrush`, `Terrain_ApplyRoad`, undo, `Terrain_Draw`,
  physics, and the `Terrain.*` Lua functions. Coordinates are world coordinates, from (0, 0) to (size, size).
- A single-file terrain (a **map**) is unchanged. `Terrain_IsStreamed(t)` tells them apart; the streaming functions are
  harmless on a map (it is always loaded, in one region).
- Neighbouring regions both hold the samples on their shared border (a region of 512 cells has 513 samples a side).
  Reads agree on both sides, and every edit (brush, road, level, undo) keeps the two copies equal, so there is no seam.

## Files

```
terrain/main.terrain            the index (JSON, "format": 3)
terrain/main.far                the far mesh data, raw
terrain/main.regions/r3_7.terrain      region x = 3, z = 7: an ordinary terrain file
terrain/main.regions/r3_7.heights.raw  ... and its .splat.raw, and .holes.raw when it has holes
```

A region with no file is flat ground (height 0, layer 0); it costs nothing on disk until something changes in it.
The index holds the layers (tint, tiling, texture, surface names), which every region shares, and the list of regions
that have files. `terrain.h` documents the format.

The far data is 513 x 513 samples (every 16 m): heights and the strongest layer. It is written with the index and read
with it (about 2 MB). A world with no far file (made by another tool) reads each of its regions once when it is loaded to
make it.

## Streaming

```c
Terrain *t = Terrain_Load("terrain/main.terrain");
Terrain_StreamSettings(t, 1, 1, 8, true);   // radius 1 (3 x 3), 1 install a call, 8 tile builds a frame, far mesh on
// every frame, before physics and drawing:
Terrain_Stream(t, player.x, player.z);
// ... Terrain_Draw(t, camera_position);     // streams around the camera itself unless you called Terrain_Stream
```

- The window is `(2 * radius + 1)^2` regions around the point. It follows the point with a margin (about 6 % of a
  region) so standing on a border does not make regions come and go.
- Regions are read on worker threads (`Jobs_Init`; without it they are read on the calling thread). `installs` of them are
  put in place per `Terrain_Stream` call, nearest first. Their meshes are built `tile_builds` tiles a frame, only for tiles
  in view, and one level of detail at a time. While a tile is waiting, the far mesh shows there.
- Regions that leave the window are freed (their meshes a few tiles a frame), unless they have unsaved changes:
  those stay until saved.
- `Terrain_StreamWait(t)` blocks until the window is loaded (a loading screen, a test, a server at start).
- Memory: a region is about 2.4 MB of samples (513^2 x 9 bytes) and, with its meshes, about 4 to 5 MB. A 3 x 3 window and
  the far data is about 25 to 45 MB. `Terrain_StreamInfo` reports it.

## Questions about ground that is not loaded

`Terrain_SetQueryMode(t, TERRAIN_QUERY_SKIP)` (the default) means no ground there: `HeightAt` is 0, `IsHole` is true,
`LayerAt` is -1 and `SurfaceAt` is "", a ray passes through, and physics has no collider. `TERRAIN_QUERY_LOAD` reads the
region on the spot instead (it can take a few milliseconds on the calling thread; for tools and servers).

`Terrain.IsLoadedAt(x, z)` (Lua) / `Terrain_IsLoadedAt` (C) says whether the ground under a point is in memory.

**Characters and bodies over ground that is not loaded stand still**: no gravity, no movement, until it arrives.
Points outside the world are not waited for (they fall, as outside a map).

## The editor

Terrain panel, **Regions**: a grid of the world (green loaded, blue on disk, dark empty, orange changed and unsaved,
red unreadable; a white frame where the camera is). Click a region to fly there. **Kept loaded** is the radius.
Brushes, Level, Road, holes, paint and undo work across region borders; one stroke is one undo step even when it covers
several regions. Save writes only the changed regions, the index and the far data.
The editor's Play mode runs on a copy that keeps the unsaved changes.

To start: **Create empty world** (flat, 2 x 2 to 16 x 16 regions) or **Make this terrain region 0, 0 of a world**, which
keeps ground, holes, paint and layers. From code: `Terrain_MakeWorld(map, regions, region_cells, at_x, at_z)`.

**Import heightmap** on a world stretches the picture over the whole world, region by region, writing each region as it
goes so memory does not pile up. It cannot be undone.

## Saving

`Terrain_Save(t, path)` on a world writes the changed regions, the far data and the index (index last, each file through a
temporary file and a rename). Saving to another path than the world was loaded from (an autosave) writes only the changed
regions there, and the index points at the original folder (`"base_regions"`) for the rest, so it is small and quick. A
region whose file will not read is left alone and never overwritten with a flat one.

## What is not there

- Detail levels are geomorphed: each tile's vertices slide in height onto the next coarser level's surface over the
  last part of their range, so a level change moves nothing you can see. Normals and texture coordinates are not
  blended, and the shadow maps draw the unmorphed surface (a few centimetres off on rough ground at the far levels).
- The far mesh is a coarse (16 m) heightfield with the strongest layer's colour, no texture detail; it is sunk 1.6 m so the
  detailed terrain covers it.
- A world's import has no undo; a world is square; all regions share one spacing and one set of layers.
- Streaming is for the terrain only. Water, foliage and other entities are the scene's.

## Tests

`engine/tests/test_terrain_stream.c` (ctest, no window): region indexing, border continuity, load and unload around a moving
point, queries and edits across borders, save and load round trip (only changed regions written), migration of an old
single-file terrain, autosave overlays, characters waiting, and a 16 x 16 world walked end to end under a memory budget.
`bench_terrain_stream` (built, not run by ctest; needs a window) flies a camera over an 8 km world and prints frame times.
