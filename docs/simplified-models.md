# Simpler copies of far-away models

A model of 3,000 triangles or more that is far from the camera is drawn from a simpler copy of itself. The engine makes
the copy itself (`engine/src/assets/mesh_simplify.c`, no outside library), the first time the model is seen that far, on a
job thread. Until it is ready the whole model is drawn.

- Level 1 has a quarter of the triangles, from about 8 times the model's size away (at least 20 m).
- Level 2 has a sixteenth, from about 24 times its size away (at least 60 m).
- The outline of each mesh stays. A texture seam or hard edge only slides along itself. Materials, slots and textures are the model's own.
- Not used for animated models, and not where a `ModelLod` gives the simpler files by hand.
- The graphics quality `draw_distance` scales the distances.

## Turning it off or changing it
- Whole project, in `project.json`: `"auto_lod": "off"`, and `"auto_lod_min_triangles": "3000"` for the size from which a model is worth it. In code: `Scene_SetAutoLod`.
- One model: select it in the Files panel and pick **Simpler copies** in the asset inspector, or set `"simplify": "on"` / `"off"` in the
  model's `.meta` under `settings` ("on" works from 200 triangles). Default: on, for models of 3,000 triangles or more.

Checking: `bench_stress --window --auto-lod-min 500` (or `--no-auto-lod`).
