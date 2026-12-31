# Foliage

## Wind

Open a tree's material and raise **Wind**: everything that uses it leans and sways, more the higher up it is, and its shadow does the same. **Wind flutter** makes it tremble, for leaves.

| Thing | `wind` | `wind_flutter` |
| --- | --- | --- |
| Large tree | 0.1 to 0.2 | leaves 0.5, bark 0 |
| Young tree, bush | 0.3 to 0.5 | 0.5 |
| Flowers, reeds, flags on a pole | 0.7 to 1 | 0.2 |

Give the bark and the leaves of one tree the same **Wind**, or they come apart. Models with bones and materials with a shader of their own do not take part.

Add a `Wind` component to any entity to set the scene's wind: the direction it blows towards, its strength (0.5 a breeze, 1 windy, 2 a storm), its gusts and how quickly things sway. Without one there is a light breeze. In scripts, `Wind.At(position)` gives the wind at a place now, for smoke, sails and flags of your own.

## Forests

A `Scatter` draws thousands of copies of one model. Three settings keep that cheap:

- **Simpler** is the same tree with fewer triangles, drawn from **Simpler distance** on.
- **Card distance**: from there on a copy is a flat picture of the tree that turns to the camera. The engine makes the pictures, from 16 sides and three heights, with their own light and shade. Around 60 to 100 metres is a good start. 0 switches it off.
- **Cull distance**: nothing is drawn beyond it. The last trees grow out of the ground instead of appearing. With cards it can be large, or 0 for no limit.

**Tint a** and **Tint b** give each copy a colour between the two, in patches: use light, slightly different colours, as they darken the model's own.

Leaves need a material with the blend **Cutout** and **Double sided**. Some **Translucency** lets the sun shine through them. Their shadows have the holes of the picture.

Far-away pictures leave out materials with a shader of their own, and see-through parts.

## Grass

Add a `Grass` component to any entity in a scene with a terrain. Set **Layer** to the ground it should grow on, and paint: it grows where you paint, thinner at the edges, and never over holes or steep ground.

| Setting | What it does |
| --- | --- |
| `layer` | The terrain layer it grows on, 0 for the first. -1: everywhere |
| `density` | Tufts to a square metre, 16 blades each. 6 to 12 for a meadow |
| `distance` | How far it is drawn. It thins out on the way and its blades get wider, so the ground stays covered |
| `height` | The shortest and the tallest, in metres |
| `color_a`, `color_b` | Each tuft has a colour between the two, in patches. Give the ground's layer a similar one |
| `wind` | How far it leans |
| `area` | Width and depth around the entity. 0, 0 is the whole terrain. In a scene without a terrain it is needed, and the grass stands at the entity's height |
| `model`, `material` | A small model instead of blades: flowers, ferns, pebbles. `height` is then its size, and it keeps its own colours |

Use several: one for grass, one with a low density for flowers, one for pebbles on the path. Nothing is saved but these settings. Grass takes shadows but casts none, and nothing collides with it.

The cost is in the density and the distance. The quality levels have a setting for it, `grass`: the share of the tufts that is drawn (see [Graphics Quality](Graphics-Quality)).

For C: `grass.h`, `wind.h`, `scatter.h`.
