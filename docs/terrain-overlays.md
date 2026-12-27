# Terrain overlays and decals

Two ways to draw on the ground, both inside the terrain's own shader: they follow every hill, light and fog like the ground, and cost nothing per frame while nothing changes. They work on a streamed terrain too. Both are set on the `Terrain` (C) or through the `Terrain` table in Lua.

## Overlays: a data image on the ground

An overlay is a grid of numbers (mana, danger, ownership, a heat map) over a rectangle of the world, shown through a colour ramp. There are two (slot 0 and 1), drawn in order over the ground.

```lua
Terrain.SetOverlay(0, 1024, 1024, 0, 0, 2048, 2048)      -- slot, grid size, then the world rectangle: x, z, width, depth
Terrain.SetOverlayColors(0, {r=0,g=0,b=0,a=0}, {r=90,g=170,b=255,a=140}, {r=255,g=255,b=120,a=200}, 0, 100)   -- 0 = clear ... 100 = bright
Terrain.PaintOverlay(0, 400, 300, 25, 80)                -- every cell within 25 m of (400, 300) becomes 80
Terrain.FillOverlay(0, 0)
local mana = Terrain.OverlayAt(0, x, z)                  -- NaN outside
```

In C, `Terrain_UpdateOverlay(terrain, slot, x, y, w, h, values)` copies a rectangle of values (rows of `w`) into the grid, and `Terrain_SetOverlayRamp` takes any number of colours. Only the changed part is converted again; the picture goes to the GPU once at the next draw, at most once a frame (4 MB at 1024 x 1024), so refresh a big overlay a slice per frame (`bench_overlay`: 32 rows of 1024 a frame cost 0.26 ms of CPU). A ramp's first colour is the value `lo`, the last is `hi`; a clear colour leaves the ground showing; NaN is always clear. Values are kept on the CPU, so `OverlayAt` is a lookup.

## Decals: shapes and pictures projected straight down

A decal marks a place: a selection ring, a border, a target. `TerrainDecal` has a centre (world x, z), a half width and half length, an angle, a colour and a shape: disc, ring, square, frame (a square's outline) or image (the picture from `Terrain_SetDecalImage`, tinted by the colour). Rings and frames take a thickness, the share of the size they fill.

```lua
Terrain.ClearDecals()
Terrain.SetDecal(0, {x=120, y=80}, {x=3, y=3}, 0, 1, {r=255,g=240,b=80,a=230}, 0.15)   -- index, centre, size, angle, shape, colour, thickness
```

(shape numbers: 0 disc, 1 ring, 2 square, 3 frame, 4 image). Up to 64 decals; set the list each frame from what is selected, in C with `Terrain_SetDecals`. Edges are smoothed at any distance.

Overlays and decals are drawn on terrain only, not on models. `bench_overlay` (a window) draws both over hills.
