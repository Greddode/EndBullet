# Terrain layers

A terrain has eight layers of ground: grass, dirt, rock, sand, forest floor, gravel, mud and snow to begin with. You paint them with the terrain brush, and they are mixed where they meet.

## What a layer looks like

In the Terrain panel, under **Layer look**, pick a layer and drag one of these into **Texture**:

- **A picture.** Its colour is used, and the ground is matt.
- **A material** (`.mat`). Its colour, normal map, roughness, occlusion and height map are used, whatever way round the material says they are packed. Its other settings are not. This is the way to use ground from an asset pack: see [asset-packs.md](asset-packs.md) for making the materials.

**Repeat** is how many metres one picture covers. The colour tints it.

All layers of a terrain are brought to one size, the largest picture's, up to 2048 pixels. Use pictures of about the same size. It takes a second or so the first time, on other threads; the result is kept, and exported games come with it. The quality setting `texture_size` limits them like other pictures.

## How layers meet and lie

Under **All layers**:

- **Blend.** At 0 two layers fade into each other. Higher, the higher parts of one stand out of the other: stones out of sand, bricks out of moss. It reads the height map, or the brightness of the picture when there is none.
- **Cliffs.** Pictures are laid from above, so they are stretched on steep ground. This lays them from the side there.
- **Variation.** Mixes in a larger, turned copy of the picture in patches, so you do not see that it repeats.

New terrains start with all three on. Terrains made before 0.5 have them at 0 and look as they did.

Each costs some speed: up to three times as many pictures read on steep ground with Cliffs, and one and a half times as many with Variation. A layer that is not painted at a place costs nothing there.

## From C

```c
Terrain_SetLayerTexture(terrain, 5, "assets/ground/gravel.mat");
Terrain_SetWeights(terrain, x, z, (TerrainWeights){ { 0, 0, 100, 0, 0, 155 } });      // rock and gravel
Terrain_SetGround(terrain, (TerrainGround){ .blend = 0.5f, .cliffs = 1, .variation = 0.5f });
```

`Terrain_GetSplat` and `Terrain_SetSplat` still work with the first four layers. A surface function of your own (see [Extension Points](Extension-Points)) gets those four as `splat`, and the colour, normal and roughness of all eight already mixed.

Files stay as they were while only the first four layers are used. The others are kept in a second file next to it, `<name>.splat2.raw`.
