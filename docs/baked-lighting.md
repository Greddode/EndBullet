# Baked lighting

Light that is worked out once, in the editor, and costs next to nothing in the game: light that bounces off a red wall and turns the floor beside it red, dark corners, dim rooms under a bright sky, and lamps by the hundred.

## Baking

1. Right-click > "Create baked light volume here" and set its **Size** so the box holds the room, walls and floor included. A box may be turned.
2. Press **Bake** in the Inspector ("Bake all" does every volume in the scene). The editor stays usable meanwhile.
3. Save the scene. The light is in `assets/baked`, one file per volume, and is exported with the game.

Bake again after you move walls or lamps. Until then the old light stays.

Everything inside the box is lit by it: still and moving models, Scatter copies, terrain, water, and material shaders with `//@lighting`. It takes the place of the sky's light, of the Directional light's ambient colour, and of a reflection probe's light on matte surfaces. The sun and your other lamps still shine as before, with their own shadows; baking adds what they bounce.

| Field | What it does |
|---|---|
| Size | The box, metres |
| Spacing | Metres between the points where light is kept. Closer shows more detail and bakes slower. Half the thickness of your walls or less is safe; with thin walls and wide spacing, light can leak through |
| Detail | Metres between fine points on the surfaces themselves: sharp shadows of baked lamps, dark corners, soft shade where things stand on the ground. 0.05 is sharp, 0 is off. Half of it takes four times as long and as much memory |
| Blend | Metres over which it fades in from the box's walls |
| Intensity | Multiplies it |
| Bounces | How often light goes from surface to surface. 3 is usually enough; 0 keeps only what comes straight from the sky, glowing things and baked lamps |
| Rays | From each point. More is smoother and slower |

**Baked lamps.** Turn on **Baked** on a point, spot or area light that never moves or changes. Its light and shadows are then part of the bake, and it is no longer drawn by itself, so any number of them costs the same. Their shadows are as sharp as **Detail** (without it, as soft as the spacing is wide), they give no highlights on shiny things, and they reach only as far as the volumes. As long as no volume in the scene is baked, they work as ordinary lights.

**Glowing materials** (`emission`) light their surroundings too.

## What is in a bake

Models without an `Animator`, `RigidBody` or `ViewModel`, and the terrain. Not: see-through materials, hidden models, Scatter copies and voxel worlds (they do not throw baked shadows). A model with a shader of its own counts with its material's colour and map.

Up to 262,144 points a volume, 256 along each side; a finer spacing than that allows is made coarser. Four volumes are used at a time, the nearest to the camera; where boxes overlap, the smaller wins.

**Detail** covers up to 65,535 patches of 8 by 8 points in a volume, about 6,000 square metres of walls and floors at 0.05. A finer detail than that allows is made coarser, and the log says so. For a large level, use several volumes, or a finer one for the room that matters. The models need no second set of UVs. Things that move by keep the volume's softer light. Where two surfaces that face the same way lie closer together than seven steps of Detail, only the front one gets it.

Volumes baked before Detail existed look as they did until they are baked again.

## How it works

Rays leave every point in all directions through the scene's triangles, on all processor cores. What they hit gives back the light it gets from the sun and lamps, and from the second round on also the light found in the round before, so every round is one more bounce. Each point keeps the light for six directions, 24 bytes. When drawing, a surface blends the eight points around it for the way it faces; points inside walls are left out, which keeps light from leaking. For Detail, every surface in the box gets a grid of points of its own, laid on it from the six sides of the box. They keep how much lighter or darker it is there than the volume says.

For C: `LightBake_Start`, `LightBake_Step`, `LightBake_Finish` (`light_volume.h`), for a game or tool that bakes by itself.

`bench_environment` checks it by its pixels: a shut room under a bright sky, an open place, and a baked lamp in a room with one red wall.
