# Using asset packs

This is how to get a bought or downloaded pack of models and pictures into a project and looking the way its maker meant.

1. Copy its folder into `assets/`. Models: `.fbx`, `.gltf`, `.glb`, `.obj`. Pictures: `.png`, `.jpg`, `.tga`, `.bmp`, `.psd`, `.dds`. `.exr`, `.tif` and `.ktx2` are not read: save those as `.png`.
2. Right-click the folder in the Files panel > **Make materials from pictures**.
3. Drag the models into the view.

The line at the top of the Files panel, and the Log, say how many materials were made and how many slots are still empty. Click a model to see its slots with their names, and drag a `.mat` onto the empty ones.

## What the names mean

Pictures of one surface in one folder belong together when only the end of the name differs. A `T_` in front and sizes such as `_2K` or `_4096` are left out, and capitals do not matter.

| End of the name | Goes to |
| --- | --- |
| `BaseColor`, `Albedo`, `Diffuse`, `Color`, `BC`, `D` | `albedo_map` |
| `Normal`, `Nor`, `N` (with `GL` or `DX` to say which way) | `normal_map` |
| `Roughness`, `Rough`, `R` / `Smoothness`, `Gloss` | `roughness_map`, turned round for the second kind |
| `Metallic`, `Metalness`, `Metal` | `metallic_map` |
| `AO`, `AmbientOcclusion`, `Occlusion` | `occlusion_map` |
| `ORM`, `ARM` / `RMA`, `RMO` / `MRA`, `MRO` | `packed_map`, with its `packed_layout` |
| `MaskMap` / `MetallicSmoothness` | `packed_map`, with its `packed_layout` |
| `Height`, `Displacement`, `Disp`, `H` | `height_map`. Raise `height_depth` to see it: relief costs more to draw, so it starts at 0 |
| `Emissive`, `Emission`, `E` | `emission_map` |
| `Opacity`, `Alpha` | Joined with the colour into a new picture, `<name>_ColorOpacity.png` |

- A picture without such an end counts as the colour when it has a normal map or other maps next to it.
- **Normal maps** come in two kinds, with green up or green down. The two look alike, so it is worked out from the picture itself. On a map that is nearly flat this can go wrong: if bumps look like dents, switch `normal_directx`.
- **Holes** in the colour's alpha make a Cutout material seen from both sides. If its name sounds like a leaf, light also shines through it.
- **Slots** get the material with the same name, without `M_` or `MI_` in front, or the only one that begins the same. A model with one slot can also be matched by its own name.
- Materials and slots that are there already are never changed. To make one again, delete its `.mat` first.

## Size and memory

The first time a large picture is used it is compressed for the graphics card, on other threads. The surface has a plain colour until then, and the view's status line says how many are left. The result is kept in `.ebcache/`, so it happens once for each picture and each change to it.

| A 4096 x 4096 picture | Memory on the card |
| --- | --- |
| Not compressed | 85 MB |
| Colour, normal or packed map | 21 MB |
| Greyscale map | 11 MB |

Select a picture with **Thumbs** on to set its largest size, or to switch compression off for one that must keep every pixel exact. Quality levels have a limit of their own (`texture_size` in `docs/graphics-quality.md`).

A game can show a loading screen while pictures are being compressed for the first time: `Material.PicturesLeft()` says how many are left. An exported game comes with them ready, so there it is 0.

**Export.** The export compresses what the materials need and puts it next to the pictures. To leave out the pictures themselves, add `"export_texture_sources": false` to `project.json`: those that only materials use then stay behind. Do not do this if a script puts the name of such a picture together from parts, or a terrain uses it as well, because the export cannot see that.
