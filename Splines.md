# Splines: walls, roads, fences and pipes

A **spline** is a smooth curve through points. You draw it in the 3D view, and the engine can build things along it: a
road that follows the ground, a river, a wall made of stone pieces that bend round corners, a fence, a pipe. Scripts can
also follow the curve (a train on a rail, a patrol route, a camera on a path).

Two components do the work:

- **Spline** is the curve (up to 64 points, in the entity's own space, so moving or turning the entity moves the curve).
- **SplineMesh** builds one mesh along the curve and shows it through the entity's Model. It follows every edit.

## Making one

Right-click the ground in the 3D view:

| Create | What you get |
|---|---|
| Create spline here | only a curve (for scripts, or to build on later) |
| Create wall along a curve here | a Box, 4 m tall, with a mesh collider |
| Create road along a curve here | a Ribbon that follows the terrain |
| Create pipe along a curve here | a Pipe |

Or add **Spline** (and **SplineMesh**) to any entity with **Add component**.

## Editing the curve

Select the entity. Its curve and points show in the 3D view (also through the wall built on it). The first point is
green, the last is red.

- **Click a point** to select it. The curve leaves the point along one blue handle and arrives along the other.
- **Drag a point** to move it along the ground (over the terrain, otherwise at its own height). Hold **Shift** to lift it
  up and down instead.
- **Drag a handle** to bend the curve at that point. The other handle mirrors it.
- **Ctrl+click on the curve** adds a point there. **Ctrl+click on the ground** adds one at the end.
- **Delete** removes the selected point (with the mouse over the 3D view).
- **Click the curve** to select its entity. A whole drag is one undo step.

A point has an **automatic handle** until you drag one: it makes the curve run smoothly through the point. A **corner**
point has no handle, so the curve meets it at an angle. In the Inspector, the selected point's position, handle and
Corner checkbox can be typed in, and the buttons **Reverse**, **Smooth everything**, **Lay on the ground** (every point
onto the terrain) and **Add a point** are there. **Closed** joins the last point back to the first (a wall round a
castle). **Show** draws the curve in the editor when the entity is not selected too.

## What SplineMesh builds

| Kind | What it is |
|---|---|
| Ribbon | a flat strip `width` wide: roads, paths, rivers. With **Drape** it follows the terrain's height (`lift` keeps it just above the ground). |
| Box | a bar `width` wide and `height` tall: a plain wall or a curb. `caps` closes the ends. |
| Pipe | a round tube `width` across with `sides` sides. `offset` lifts it (rails, cables). |
| Bend | **your own model**, repeated end to end and **bent** to follow the curve: stone wall pieces, fence panels, a bridge. |
| Repeat | your own model placed again and again every `spacing` metres, turned to follow the curve: posts, lamps, trees. |

**Bend and Repeat models** run along their **X axis** (or Z: set `axis`), with Y up. Take a wall piece modelled 4 m long
and it is repeated and stretched a little so the copies fit the curve exactly. Where the curve turns, a model made of a
few long polygons is cut into shorter ones so it can follow the turn (`step` is the longest piece left along the curve);
on a straight stretch the model's own polygons are kept. `piece_scale` sizes it. Its own materials and texture
coordinates are kept.

**Point piece.** Whatever the kind, `point_piece` is a model put at every point of the curve, turned to face along it.
Round towers on the corners of a wall are a Box or Bend with a tower model as the point piece. `point_scale` sizes it.

**Upright** keeps pieces standing straight up on slopes (a wall stays vertical while its top follows the slope); off, they
tilt with the curve.

**Materials and textures.** A Ribbon, Box or Pipe has one material slot: give the entity's Model a material (a `.mat`) as
for any model. Texture coordinates: along the curve, `uv_length` metres per repeat. A Ribbon's texture runs once across
its width, a Box's is in metres, a Pipe's goes once round.

**Collision.** Set `collider` to Mesh and the entity gets a Collider that uses the built mesh. Walls then stop the player.
A curve used only from scripts needs no SplineMesh.

**Detail.** `step` is the metres between cross-sections of a Ribbon, Box or Pipe (0.5 is smooth). Rebuild (a button) makes
the mesh again, for when the ground under a draped road was changed.

The entity's Model path reads `gen:spline/<number>`. It names a mesh made in memory, never a file, and is set for you.

## Roads on the terrain

Two ways to shape the ground under a curve:

- On a Ribbon, Box or Pipe, the SplineMesh's **Level and paint the terrain** button levels the ground along the curve at
  the mesh's width (with a **Shoulder** that blends it back into the land) and paints a layer if you pick one. One undo step.
- In the **Terrain tool, Road** mode, **Use the selected spline** takes the curve as the road's points. Set the width,
  shoulder and layer as usual and press Enter.

The ground is levelled to the curve's own heights, so first lay the points on the ground (**Lay on the ground**) or at the
height the road should have.

## Scripts

```lua
local road = my_road  -- the entity with the Spline component (for example from a script field)
local length = Spline.Length(road)                       -- metres, in the world
local ok, pos, dir = Spline.PointAt(road, 12.5)          -- where 12.5 m along is, and the unit direction
local ok, along, at = Spline.Closest(road, unit_pos)     -- how far along the curve the nearest point is, and where
Spline.PointCount(road)   Spline.IsClosed(road)
Spline.Point(road, 1)                                    -- control points are counted from 1, in the world
Spline.SetPoint(road, 2, vector3(10, 0, 5))              -- move a point: the mesh built on it follows
Spline.AddPoint(road, vector3(20, 0, 5))                 -- at the end
Spline.RemovePoint(road, 3)
```

A curve a train or a camera follows: each frame, add speed times the frame time to a distance and ask `Spline.PointAt`.
On a closed curve a distance past the end carries on from the start.

## In C

`engine/spline.h` has the curve (`CSpline`, `Spline_Evaluate`, `SplineLine_Build` and `SplineLine_At` to measure it) and
`engine/splinemesh.h` the builder (`SplineGeo_Build`, which needs no window) and the system (`SplineMeshes_Update`, which
the editor and games run every frame).

## A camera along a curve
A camera that flies along a curve, for flythroughs, intros and film shots. The flight is the same on every run.

Give the camera entity a **CameraRail** component (Inspector > Add component) and set **Path** to an entity that holds a `Spline` (create one, then shape it with its points and handles). Keep the camera at the top of the hierarchy, not inside another entity. Press Play: the camera flies the curve.

| Field | Meaning |
| --- | --- |
| Path | The entity with the Spline |
| Look at | An entity to keep in view (a tower, a hero). Empty: the camera looks the way the curve goes |
| Duration | Seconds for the whole curve |
| Time | Seconds flown so far. A [timeline](Timeline) can animate it (a property track on `CameraRail`, field `time`) with your own pacing; then switch **Playing** off |
| Playing, Loop | Flies by itself when the game starts; stops at the end unless it loops |
| Ease | Linear, Ease in, Ease out, Ease in-out: how the speed changes over the flight |
| Height | Metres above the curve |
| Look ahead | With nothing to look at, the camera looks this far ahead on the curve: more gives wider, calmer turns |

Put the Spline's points where the shot goes, add a few to bend it, and use **Look at** to keep a building framed while the camera circles it. Timeline camera moves go in straight lines between keys; a rail gives smooth curves.

It works while the game runs (Play in the editor, or the game's program), not in the editor's own view. A camera with a `FollowCamera` follows its character instead.

## Limits

- 64 points a curve (use several curves, or fewer points with handles).
- A generated mesh needs a window: a dedicated server (no GPU) shows nothing and has no collider from a SplineMesh.
- Bend and Repeat read the model's meshes as they are loaded; skinned (animated) models are not bent.
