# Unreal import

A standalone tool (not part of the EndBullet engine). Run the tests with `python3 -I test_import.py`.

Content made for Unreal (Fab packs, marketplace packs, your own) can be brought into a project in two steps. EndBullet does not read Unreal's `.uasset` files: they keep meshes and textures in a compression that belongs to Unreal. So the **Unreal Editor** exports the content once, and `import_unreal.py` turns that export into models, textures, materials and scenes. Only use content you have the rights to use outside Unreal; check each pack's licence on its page.

## 1. Export (inside the Unreal Editor)

Put the pack in an Unreal project (copy its `Content` folder contents so that the pack's own folder, e.g. `/Game/CastleTown`, keeps its name: the files refer to each other by that path, and under another name every mesh, material and level reference breaks and the export comes out empty) and run `export_from_unreal.py` with the editor's Python (turn on the *Python Editor Script Plugin*):

```
UnrealEditor-Cmd MyProject.uproject -ExecutePythonScript="export_from_unreal.py --out /data/export/Pack --root /Game/Pack --levels"
```

`--root` is the pack's content folder, `--levels` also exports the placed layout of every level in it, `--no-textures` skips the pictures for a second run. The export folder gets `manifest.json`, `meshes/*.fbx` and `textures/*.png`. Use a new folder, not the pack's own.

By default only the assets are wanted, so leave `--levels` out of the export (it is the slow part) and the importer makes the materials, models, textures and a catalog scene. Levels are an option: export with `--levels`, then import with `--levels`.

**Simpler copies.** Unreal keeps simpler levels of detail of most models, but the FBX export only holds the full one. `--far-list list.txt` (mesh asset paths, one per line) also exports a simpler copy of each as `<name>_far.fbx` (first level with at most `--far-ratio` of the vertices, default 0.1). If the full export is already done, `--far-only` makes just those copies and writes `manifest_far.json`, which the importer merges in. The importer then sets `ModelLod` on catalog and level models and `simpler` on Scatters (`--far-distance M`, default about 8 times the model's size, at least 40 m).

## 2. Import (no Unreal needed)

```
python3 -I import_unreal.py /data/export/Pack /path/to/project --pack Pack
```

Python 3 with nothing else installed is enough; Unreal normal maps point their green channel down: the `.mat` gets `"normal_directx": true` (needs a build with that setting), or use `--flip-normals pixels` to flip the PNGs here instead (needs Pillow, `pip install pillow`). It writes, in the project:

| What | Where |
| --- | --- |
| Models | `assets/<pack>/models/*.fbx`, each with its material slots set in its `.meta` |
| Textures | `assets/<pack>/textures/*.png` |
| Materials | `assets/<pack>/materials/*.mat`: colour, normal, roughness / metallic / occlusion (or the packed map), height and emission maps found from the texture and parameter names; two-sided, masked and translucent settings |
| Catalog | `scenes/<pack>_catalog.scene`: every model in rows by its real size, in name order (models longer than 40 m, such as mountains and sky domes, are in `<pack>_catalog_large.scene`), named after its asset, to look through the pack and copy pieces into your own scene (`--catalog-spacing`) |
| Level scenes (`--levels`) | `scenes/<pack>_<level>.scene`: every placed model with its place, turn and size, the level's lights, and a camera, sun and sky to start from |
| Project file | `project.json` (if the folder has none), set to open the level with the most objects, so the editor can open the folder |
| Forests | An instanced mesh list of 24 or more becomes a `Scatter` and its `.scatter` file (`--min-scatter` changes the number). Shorter lists become one entity each |

Levels that include other levels (level instances, World Partition pieces) are put together into one scene. Positions are turned from Unreal's left-handed, centimetre, Z-up space into metres with Y up.

`--scatter-repeats N` turns a model placed N or more times in one level into a Scatter (much cheaper to draw; no collision, no tilt, one size). Off by default.

Options for big scenes (a town of tens of thousands of objects):

| Option | Effect |
| --- | --- |
| `--cells METRES` | Cuts each level into cell files (`world/<scene>/c<col>_<row>.scene`) and adds a `WorldCells` entity, so only the cells near the camera are loaded. Scatters are split per cell too. 64 is a good start |
| `--scatter-repeats N` | See above |
| `--draw-distance M` | Models further than this are not drawn |
| `--scatter-cull M` | Scatter copies further than this are not drawn (default 300) |
| `--scatter-cards M` | Scatter copies further than this are drawn as flat pictures that turn to the camera (60 to 100 is typical) |
| `--texture-max-size PX` | Makes every imported texture at most this big on its longest side: the PNG is shrunk (needs Pillow, `pip install pillow`) and a `.meta` cap is written |

## Limits

- Materials are matched by what the textures and parameters are called (`BaseColor`, `Normal`, `ORM`, `_R`, `_AO`...), not by following Unreal's node graph. Procedural tricks (vertex colour blends, world-aligned tiling, wind) are not carried over; the importer lists materials it found nothing for.
- Unreal's glTF/FBX exporters write one level of detail and no collision.
- A `Scatter` instance only turns around the up axis, so tilted instances stand upright (the importer counts them).
- Nanite meshes export at their full detail and can be very heavy. Landscape terrain, foliage painted with Unreal's foliage tool on a landscape, spline meshes and Blueprint logic are not exported.
- Light strengths are not converted: Unreal's lights use other units.
- The export script was written without an editor at hand and has not yet run on a real pack; it records what fails in the manifest's `warnings`.
