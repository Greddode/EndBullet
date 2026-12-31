# Decals, glass and extra passes

## Decals: a material laid over what is there

Right-click a wall, a floor or the ground in the 3D view and choose **Create decal here**. A `Decal` is a box: the solid surfaces inside it are painted with its material, lit like the rest of the scene. Use it for posters, cracks, blood, tracks, bullet holes and puddles.

| Setting | What it does |
| --- | --- |
| `material` | A `.mat`. The albedo map's alpha is the outline. Normal, roughness, metallic and emission maps work too. Empty: the colour alone |
| `color`, `opacity` | Times the material's |
| `size` | Metres: width, how deep it reaches, height |
| `angle` | Surfaces that lean away by more than this stay clean, so a decal on the floor does not smear down a wall |
| `order` | Higher is laid over lower |
| `draw_distance` | It fades out before this many metres. 0: always drawn |
| `seconds`, `fade` | In the game it goes away after this long, fading at the end. 0: it stays |

It is laid on along its own down, shown by the arrow when it is selected. From a script, where a ray hit something:

```lua
Decal.Place("assets/materials/hole.mat", point, normal, 0.2, math.random(360), 30)   -- metres across, degrees turned, seconds
```

Decals go on models, terrain and voxel ground. They do not go on animated models, water or see-through things, nor on a Model with `no_decals` ticked. To mark a moving thing, make the decal its child. Reflection probes do not show them. For flat marks on terrain alone, the terrain's own decals are cheaper (see [Terrain Overlays and Decals](Terrain-Overlays-and-Decals)).

A decal costs what the pixels of its box cost, so many small ones are fine. A scene with any is drawn through the post-processing images, which leaves out the window's own edge smoothing, as a `PostFx` does.

## Glass

A material with **Blend** on Transparent has two more settings. `refraction` above 0 bends what is seen through it, more the higher it is. `thickness` is how many metres the light goes through: more shifts the picture further. `roughness` then frosts the glass, `albedo` tints it, and `opacity` near 0 keeps it clear. Its highlights and reflections stay strong however clear it is.

Glass shows the solid things behind it, not other glass or water. It needs the same images as decals do, and works from the second frame it is in view.

**Additive**, the new blend, adds the material's light to what is behind it: holograms, beams, magic.

## What is drawn over what

See-through things are sorted by the middle of each mesh, the farthest first. Water is part of that: what is under the surface is drawn before it and what is over it after, whichever side the camera is on. A two-sided see-through model draws its far side first. Voxel ground is drawn with the solid things, so glass, water and ambient occlusion lie right over it.

## ExtraPass: a model drawn once more

Add an `ExtraPass` to an entity that has a Model.

| `mode` | What it shows |
| --- | --- |
| `Outline` | A rim of `width` metres around it. Models with smooth normals look best: a box shows gaps at its corners |
| `Hidden` | A silhouette where something solid is in front of it |
| `Over` | A layer on its surface, `width` above it: frost, a shield, a hit flash |
| `Always` | Over everything |

It is drawn flat in `color`, or with a `material` when there is one. Scripts switch it with `enabled`.

## Your own steps

Two more draw hooks ([Extension Points](Extension-Points)): `DRAW_AFTER_SOLIDS`, before anything see-through, and `DRAW_AFTER_POST`, over the finished picture. `PostFx_Behind()` gives the picture of the solid things with each pixel's distance in metres in its alpha.

A material's own shader gets that picture by declaring `uniform sampler2D sceneMap;` (HLSL: `Texture2D sceneMap` with `sceneMap_smp`). In a shader graph it is the node **What is behind it**: the colour, its distance, and the gap between it and the surface, for foam at a shore or soft edges.
