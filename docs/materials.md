# Materials

A material is a `.mat` file (right-click in the Files panel > New material). Put it on a Model's **Material**, or on a slot of a model file. Every map is optional, and a material that leaves the new ones empty looks as it did before.

| Setting | What it does |
| --- | --- |
| `albedo`, `albedo_map` | The colour, times a picture |
| `metallic`, `metallic_map` | White in the map is metal. The map is multiplied by `metallic`, so set that to 1 |
| `roughness`, `roughness_map` | White is rough. Multiplied the same way |
| `normal_map`, `normal_strength` | Small bumps that catch the light. Green is up |
| `occlusion_map`, `occlusion_strength` | Black marks creases that light from around does not reach. Lamps and the sun are not changed |
| `packed_map` | Occlusion (red), roughness (green) and metallic (blue) in one picture, as glTF stores them. Used instead of those three maps |
| `emission`, `emission_strength`, `emission_map` | Glow. For a map in its own colours, make `emission` white and the strength 1 |
| `height_map`, `height_depth` | Relief: black lies `height_depth` metres below white, so bricks and cobbles hide what is behind them as you walk past. The outline of the model stays as it is |
| `clear_coat`, `clear_coat_roughness` | A clear glossy layer on top: car paint, varnish, wet stone. It is smooth even where the normal map is not |
| `translucency` | Light from behind shines through: leaves, cloth, paper. Usually with `double_sided` |
| `blend`, `refraction`, `thickness` | Opaque, Cutout, Transparent or Additive; glass that bends what is behind it. See `docs/decals-and-glass.md` |
| `detail_map`, `detail_normal_map`, `detail_tiling`, `detail_strength` | A fine pattern and fine bumps on top, seen up close. Mid grey in `detail_map` changes nothing |

Greyscale maps are read from their red channel.

**Preview.** The Inspector shows the material on a ball, a box or a flat card. Drag it to turn it. The preview and the scene follow while you drag a slider; the file is saved when you let go. The Files panel's thumbnails show materials too.

**Models with their own maps.** A glTF model that has no `.mat` on it is drawn with the metallic, roughness, normal, occlusion and emission maps in its file.

**Cost.** Relief is the expensive one: up to 32 reads of the height map per pixel, fewer when looked at straight on, and none where the relief would be under half a pixel. Clear coat adds a second highlight per light and a second reflection.

**Limits.** Relief does not reach into shadows, and a material with a shader of its own (`docs/shader-graph.md`, `docs/extension-points.md`) gets only the albedo and roughness maps and its `userMap`s.

For C: `Material_DrawPreview` draws the preview into any picture, and `Material_Show` shows a change that is not saved yet (`material.h`).
