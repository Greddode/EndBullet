# Water, roads and flattening

## Water

Add a **Water** component to an entity (Inspector: Add component). The entity's height is the water's surface, and
the sheet is centred on it, `size` metres across (x, z). It is see-through and takes the scene's light. Overlapping
sheets are fine: a pond above a lake is the pond where they overlap.

```lua
local level = Water.LevelAt(x, z)          -- surface height, or -1000000000 when there is no water
if Water.Contains(vector3(x, y, z)) then ... end   -- the point is below the surface
local depth = Water.Depth(pos)             -- metres below the surface, 0 when dry
```

The sheet has no bottom: it ends where the ground hides it. Swimming, wading and splashes are the game's to decide with
these questions.

### Clear water with waves

Create > water makes a clear sheet. On a sheet you already have, raise **Clarity** (metres one sees into it: 1 a muddy river, 5 a lake, 25 a clear sea).

- **Color** is what gets furthest through the water, **Deep color** what comes back from its depth.
- **Ripples** are the small waves. **Waves** (metres high) and **Wave length** are the large ones; they run the way the Wind blows.
- **Flow** moves the water along x and z, for a river.
- **Foam** lies at the shore and on high waves, **Caustics** are the moving lines of sunlight on the bottom.

With the camera below the surface, the water becomes the fog. For reflections of what stands around it, switch on Screen reflections in a PostFx.

```lua
local y = Water.WaveAt(x, z)               -- the surface with its waves right now, for things that float
```

## Flat ground: the Level brush

**Terrain tool, Level**: a flat circle (for anything that needs level ground: buildings, camps, arenas, runways) at the height of the ground where you started the stroke. Inside the brush's
inner part the ground is exactly flat; the edge blends back into the land by **Falloff** (0 = a cliff edge, 1 = a long
slope). One stroke is one undo step. To level at another height, use Flatten (Ctrl+click picks its height).

## Roads and paths: the Road tool

**Terrain tool, Road**: click points along where the road should go, then press **Enter** (or Lay road).

- **Width**: metres of road surface.
- **Shoulder**: metres each side where the ground blends into the road, so it doesn't leave a trench or a ridge.
- **Level the ground**: shapes the ground to the line between the points (their heights are where you clicked), or
  only paints when off.
- The painted layer is the one chosen below.

Backspace drops the last point, Esc clears them. Corners are straight lines, so for curves take a spline's curve (**Use the selected spline**, see [Splines](Splines)) or use more points. Laying a
road is one undo step. In C: `Terrain_ApplyRoad(terrain, points, count, &road)`.
