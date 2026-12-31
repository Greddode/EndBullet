# Terrain holes, surfaces and heightmaps

## Holes (cave mouths, pits, stairwells down)

A hole is a whole terrain cell with no ground. Nothing is drawn there, and rays, rigid bodies and characters pass
through, so a stairwell, tunnel or cave mouth can open straight into a space underneath the terrain (an interior, a mine, another level).

In the editor, pick the **Terrain** tool, then the **Hole** brush and paint. **Fill** (or Shift with Hole) closes
holes again. The brush cuts every cell whose centre is inside the circle, with a hard edge. Undo and redo work.

From scripts:

```lua
if Terrain.IsHole(x, z) then ... end
print(Terrain.HoleCount())
```

`Terrain.HeightAt` still gives the height the ground would have had, so a hole's rim can be matched by stairs or a
frame. Check `IsHole` first if you care about the difference. Far away, a hole in a coarser level of detail covers
whole blocks of cells, so it looks a little bigger at a distance. Terrains with holes save a `<name>.holes.raw` next
to the `.terrain` file (nothing extra when there are none).

## What the ground is

Each of the four terrain layers has a **surface** name: grass, dirt, rock and sand at first. Rename them in the
Terrain panel's **Layer look** (the field under the texture).

```lua
local ground = Terrain.SurfaceAt(x, z)      -- "grass", "rock", ... the layer that is strongest here
Terrain.LayerAt(x, z)                       -- its number 0..7
```

Both answer "" (or -1) over a hole or outside the terrain. Use them for footsteps, where foliage may grow, or what AI
can walk on.

A script can change the colour of a layer while the game runs, for seasons or scorched ground. It works at once and costs nothing:

```lua
Terrain.SetLayerTint(0, color(210, 180, 90))      -- layer 0 to 3; the grass turns yellow
```

The colour is multiplied with the layer's texture. It goes back to the terrain file's own when the level is loaded again; a parked level and a game saved whole keep it.

## Importing a heightmap

**Import heightmap** reads:

- a PNG, 8 or 16 bits per channel. A 16-bit one has 65536 height steps, so slopes stay smooth. An 8-bit one has 256,
  which shows as terraces on big terrains;
- a square `.r16` or `.raw` file: 16-bit little-endian, what World Machine, Gaea and similar tools export.

Black is the **Lowest** height and white the **Highest**; the picture is stretched over the whole terrain. It can be
undone.
