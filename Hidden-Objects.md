# Skipping what is hidden

Models, Scatter copies and grass that lie behind a wall, a house or a hill are not drawn. It works by itself in every scene of 16 models or more, or with a Scatter: nothing has to be marked or baked, and doors, moving walls and levels made while playing are fine.

Each frame the largest things in view are drawn into a small picture on the processor, on all cores, and whatever lies behind that picture everywhere is left out. It is always this frame's picture, so nothing shows up a moment late when the camera turns.

What hides others:

- Models that are large on the screen, up to 256 of them. Not animated ones, and not materials that are see-through, have holes (**Alpha cutoff**), sway in the wind or have a shader of their own.
- The terrain. Holes in it are left open. A world that streams in regions does not hide things, only the models in it do.

What is always drawn when in view: animated models, and models with an `ExtraPass`. Shadows are not touched: a hidden thing still throws its shadow into view.

A level of closed rooms and streets gains the most. On open ground there is little to hide, and the test costs about a millisecond. `Scene.SetHiding(false)` switches it off, to compare. For C, `Scene_CullStats().hidden` says how many were left out.
