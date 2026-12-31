# Shader graphs

A shader graph makes a material's shader by linking nodes instead of writing code: lava that glows in its cracks, moss on whatever faces up, water that ripples, walls that take their texture by where they stand. The same file works on OpenGL and Direct3D 11.

1. Right-click in the Files panel > **New shader graph**, or **New shader** in the Graph panel. You get a `.shadergraph` file with a few nodes to start from.
2. Link nodes into **Surface**. The ball beside the graph shows the result as you work, and so does everything in the scene that uses the graph, before you save.
3. Press **Make a material with it**. The material (`.mat`) has the graph in its **Shader** field: put it on a Model, a model's slot or a Scatter like any other material.

## Values the material sets

One graph can serve many materials. A **Material values** node stands for four numbers (or a colour) that each material sets for itself; a **Texture** node for a picture. Give them a `name`, and the Inspector shows it with the material. `slot` and `map` say which of the four each has: two nodes with the same number are the same value. `value` and `file` are what a new material starts with. (Select a picture in the Files panel to get a "Use" button on the node.) A texture's `map` can also be `albedo` or `roughness`, for the material's own two maps.

The material's `albedo` and `opacity` always tint the result.

## The Surface node

| Input | What it does |
| --- | --- |
| `albedo` | The colour |
| `metallic`, `roughness` | As in any material |
| `normal` | From a **Normal map** node |
| `bump` | A height in metres. The surface looks as if it had that shape: feed it noise or cells instead of a normal map |
| `emission` | Glow, added on top of the light. More than 1 is brighter than white, for bloom |
| `occlusion` | 0 in creases that light from around does not reach |
| `opacity`, `cutoff` | Where opacity is under `cutoff` there is a hole. For see-through materials leave `cutoff` at 0 and set the material's **Blend** to Transparent |
| `coat`, `coat_roughness` | A clear glossy layer on top |
| `translucency` | Light from behind shines through |
| `subsurface`, `subsurface_color`, `subsurface_radius` | Light spreads under the surface: skin, wax (see [Materials](Materials)) |
| `offset` | Moves the surface, in metres along the world's x, y and z: waves, flags, swaying leaves. Textures cannot be used here |

`lit: no` shows the colour as it is, without lights.

## Inputs and values

An input that is not linked uses the value typed on it, or the grey one shown. A value is a number, two or three numbers (`0.2, 0.5, 1`), or a colour (`#ff8800`). Coordinates and positions also take the words `uv`, `world`, `normal` and `time`.

A grey pin takes a number, two numbers or a colour. The widest input decides: a colour times a number is a colour. A number linked into a colour is grey; a colour linked into a number gives its red.

Patterns (noise, cells, bricks, checkerboard) are worked out, not read from a picture, so they never repeat and need no texture. Give them `world` as the position and they run on across objects without seams, but slide over things that move; **Position in the model** sticks to the object.

**Your own expression** takes one formula of `a`, `b` and `c`, for example `a * sin(b * 6.0) + c`. Every input is a colour, a pair or a number, whatever is linked. Write numbers with a point (`2.0`, not `2`), or some graphics drivers refuse them.

## Good to know

- A mistake is shown under the graph, and its node gets a red outline. The last version that worked stays on screen.
- Shadows come from the model's normal shape: they do not follow `offset`, and holes from `cutoff` still cast a shadow.
- A baked `LightVolume` sees the material's plain `albedo` and `emission`, not the graph's.
- An animated model with a graph is posed on the processor instead of the graphics card.
- Noise with much `detail`, cells and the three-sided texture cost the most.

For C: `Graph_CompileShader` gives the text of a graph's shader in GLSL or HLSL (`graph.h`), and `Material_ShowShader` shows a text that is not saved yet (`material.h`). To write shaders by hand, see [Extension Points](Extension-Points).
