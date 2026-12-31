# Materials

A material is a `.mat` file (right-click in the Files panel > New material). Put it on a Model's **Material**, or on a slot of a model file. Every map is optional, and a material that leaves the new ones empty looks as it did before.

| Setting | What it does |
| --- | --- |
| `albedo`, `albedo_map` | The colour, times a picture |
| `metallic`, `metallic_map` | White in the map is metal. The map is multiplied by `metallic`, so set that to 1 |
| `roughness`, `roughness_map` | White is rough. Multiplied the same way. Tick `roughness_inverted` for a smoothness (gloss) map |
| `normal_map`, `normal_strength` | Small bumps that catch the light. Green is up; tick `normal_directx` for a map whose green is down, as most packs made for Unreal have. If bumps look like dents, switch it |
| `occlusion_map`, `occlusion_strength` | Black marks creases that light from around does not reach. Lamps and the sun are not changed |
| `packed_map` | Occlusion (red), roughness (green) and metallic (blue) in one picture, as glTF stores them. Used instead of those three maps. `packed_layout` picks another order of the channels |
| `emission`, `emission_strength`, `emission_map` | Glow. For a map in its own colours, make `emission` white and the strength 1 |
| `height_map`, `height_depth` | Relief: black lies `height_depth` metres below white, so bricks and cobbles hide what is behind them as you walk past. The outline of the model stays as it is |
| `clear_coat`, `clear_coat_roughness` | A clear glossy layer on top: car paint, varnish, wet stone. It is smooth even where the normal map is not |
| `translucency` | Light from behind shines through: leaves, cloth, paper. Usually with `double_sided` |
| `subsurface`, `subsurface_color`, `subsurface_radius` | Light spreads under the surface before it comes out: skin, wax, marble, milk. See below |
| `blend`, `refraction`, `thickness` | Opaque, Cutout, Transparent or Additive; glass that bends what is behind it. See `docs/decals-and-glass.md` |
| `detail_map`, `detail_normal_map`, `detail_tiling`, `detail_strength` | A fine pattern and fine bumps on top, seen up close. Mid grey in `detail_map` changes nothing |

Greyscale maps are read from their red channel.

**A whole pack at once.** Right-click a folder > **Make materials from pictures** makes the materials from the pictures' names and puts them on the models. See `docs/asset-packs.md`, which also says how pictures are compressed.

**Skin.** Set `subsurface` to 1 and `roughness` to about 0.45. The light then goes on a little past where the face turns away from it, small bumps look softer, shadows get a red edge, and there are two highlights, a sharp one and a broad one. `subsurface_color` is how far each colour spreads (red furthest in skin; a pale even colour for marble or milk), and `subsurface_radius` how far in metres, about 0.01 for skin. It shows more on a nose or a finger than on a forehead, because they are rounder: for a model that is not life-size, change the radius with the size. For ears and fingers with a lamp behind them, add a little `translucency`: the light that comes through takes the same colour. Good skin still needs good textures: an albedo map, a normal map with pores (`detail_normal_map` works well) and a roughness map.

It is worked out for each pixel by itself, not by blurring the picture, so it costs little, works in reflections and on any number of characters, and light does not cross from one part of a model to another. Metal has none: leave `metallic` at 0.

**Brushed metal, cloth, glass.** `anisotropy` (-1..1) stretches a highlight along the texture's U direction (positive) or V direction (negative), the way grooves do on brushed metal, hair or a vinyl record. `anisotropy_angle` turns the grain. It follows the model's UVs, so a model whose UVs run around it shows circular grain. It works for lamps and the sun; the light from the sky is not stretched. `sheen` adds a soft fuzzy rim where the surface turns away from the light (velvet, cloth, dust), with `sheen_color` and `sheen_roughness` for how wide it is. `ior` is the index of refraction: it sets how mirror-like a non-metal is when seen straight on (1.5, the default, reflects 4%; water 1.33, 2%; diamond 2.4, 17%). `absorption` and `absorption_distance` tint glass (Transparent with `refraction`) by how much of it the light goes through (`thickness`): after `absorption_distance` metres the light has the `absorption` colour, and thicker glass is darker.

**Calmer highlights.** `specular_aa` (1 by default, 0 turns it off) makes highlights on bumpy or finely detailed surfaces a little wider where the bumps are smaller than a pixel, which stops them shimmering in the distance. All highlights also keep the light that a rough surface loses between its bumps, so rough metal is a little brighter than before.

**Preview.** The Inspector shows the material on a ball, a box or a flat card. Drag it to turn it. The preview and the scene follow while you drag a slider; the file is saved when you let go. The Files panel's thumbnails show materials too.

**Models with their own maps.** A glTF model that has no `.mat` on it is drawn with the metallic, roughness, normal, occlusion and emission maps in its file.

**Cost.** Relief is the expensive one: up to 32 reads of the height map per pixel, fewer when looked at straight on, and none where the relief would be under half a pixel. Clear coat adds a second highlight per light and a second reflection.

**Limits.** Relief does not reach into shadows, and a material with a shader of its own (`docs/shader-graph.md`, `docs/extension-points.md`) gets only the albedo and roughness maps and its `userMap`s.

For C: `Material_DrawPreview` draws the preview into any picture, and `Material_Show` shows a change that is not saved yet (`material.h`).
