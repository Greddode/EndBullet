# Far-away models as flat pictures

A scene of tens of thousands of models costs a draw for every piece in range, in the main view and again in each shadow map. Far away, a house is a few dozen pixels: the same look costs two triangles.

From a set distance on, an upright, evenly scaled, unanimated `Model` is drawn as a flat picture of itself that turns to the camera. The pictures of one model are drawn together, hundreds to a call, and a picture casts no shadow.

## Turning it on

- **Whole project:** `"card_distance": "150"` in `project.json`, or `Scene.SetCardDistance(150)` from a script. 0 is off (the default).
- **One model:** a `ModelLod` component's **Card distance**. It replaces the project's value for that model; -1 means never.

The distance is measured to the nearest point of the model's box, times the quality setting `draw_distance`, like the other distances.

## What it does and does not do

- The picture is made from 16 sides and three heights the first time the model is wanted, at most two a frame, and only when no material is still loading. Until then the model is drawn as it is. Its size is chosen from the model's size and the distance (32 to 64 pixels a view, and no new pictures once they hold 256 MB).
- Only models that stand upright, are scaled the same every way and are not mirrored turn into pictures. Others stay models.
- Glass and parts with a shader of their own are left out of the picture.
- `ExtraPass` models, animated models and first-person models are never pictures.
- `Scatter` has its own, older setting (`card_distance` on the component) and up to 4096 models can now have pictures (it was 64).

Measure with `bench_stress --window --stress 50000 --cards 60`, and look with `bench_environment --only modelcards`.
