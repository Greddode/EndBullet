# Lights

Put a `Light` on any entity. There are four types:

| Type | What it is |
| --- | --- |
| Directional | The sun. One is used, the first found |
| Point | A bulb: light in every direction |
| Spot | A cone along the entity's forward |
| Area | A glowing rectangle, for windows, panels and screens |

## Hundreds of lamps

The nearest 1024 point, spot and area lights to the camera are drawn. The space around the camera is divided into cells, and each pixel
only looks at the lamps that reach its cell, so a street, a cave or a city at night can have a lamp at every door.

What costs time is how many lamps reach the same place, not how many there are:

- Keep **Range** as short as looks right. Halving it leaves about an eighth of the space to light.
- 900 small lamps that do not overlap cost about as much as three.
- Fifty lamps that all reach the same room are as slow as fifty lamps ever were. Bake some of them (`Light.baked`, see
  [baked-lighting.md](baked-lighting.md)): a baked lamp costs nothing afterwards.
- Shadows are separate: only the nearest few lamps with **Cast Shadows** get them (16 maps: a spot light takes one, a point light six).
  The quality levels lower that number (see [graphics-quality.md](graphics-quality.md)).

In C, `Lighting_Count()` is how many lamps are in use this frame, `Lighting_Total()` how many the scene has.

## In your own shaders

`eb_lit(albedo, metallic, roughness, N, P)` in a material's own shader has every light in it. The uniform arrays that held the lamps
before 0.5 (`ebLightPos` and the others) are gone: the lamps are in a table on the graphics card now.
