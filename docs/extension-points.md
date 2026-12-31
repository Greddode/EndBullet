# Extension points: your own code and shaders

Four openings let a game add what the engine does not have, without changing the engine. Header: `hooks.h`, `render.h`, `material.h`.

## System hooks: your C code between the engine's steps

```c
static void Wind(World *w, float dt, void *user) { /* ... */ }
Hooks_AddSystem(HOOK_AFTER_SCRIPTS, "wind", Wind, NULL);
```

Hooks of a stage run in the order they were added. `Hooks_Order("first", "second")` (and `Hooks_OrderDraw`) says that one must run before another, by name, so an add-on can state it before the other hook exists. Hooks nobody mentions keep their place; a loop (a before b, b before a) is logged once and those hooks run in the order they were added. `Hooks_Clear` forgets the rules too, so state them again in `start()` and `reloaded()` along with the hooks.

A frame runs these stages in this order: `HOOK_FRAME_START` (before the UI's input and the scripts), `HOOK_AFTER_SCRIPTS`, then the game's `update()`, `HOOK_BEFORE_PHYSICS`, physics, navigation and characters, `HOOK_AFTER_PHYSICS`, and `HOOK_FRAME_END` (before what changed is sent to other players). Hooks of a stage run in the order they were added. Transforms are brought up to date before the physics hooks and after them. Costs show in the profiler as "Hooks".

A hook has a name. Adding one with a name already in use replaces it, `Hooks_RemoveSystem(name)` takes it away. There is room for 32 of each kind.

## Draw hooks: your drawing inside the renderer

```c
static void Rings(World *w, const DrawHookInfo *info, void *user) { Render_Draw(&d); }
Hooks_AddDraw(DRAW_AFTER_MODELS, "rings", Rings, NULL);
```

| Stage | When |
|---|---|
| `DRAW_AFTER_TERRAIN` | `Terrain_Draw` has drawn the ground |
| `DRAW_AFTER_MODELS` | `Scene_Draw` has drawn models, water, voxel worlds and sprites |
| `DRAW_AFTER_SOLIDS` | the solid models are drawn, water and see-through things are not. `PostFx_Behind()` is the picture so far, with distances in its alpha |
| `DRAW_BEFORE_POST` | `PostFx_End` is called, so what you draw goes through the post-processing (it runs also when there is none, if your `game.c` calls `PostFx_End` every frame, as new projects do) |
| `DRAW_AFTER_POST` | the finished picture is on the target and its depth is clear: what you draw lies over it, untouched by the effects |
| `DRAW_SHADOW_PASS` | inside every real-time shadow map: the sun's cascades and the point and spot lights' tiles |

`info` has the view and projection being drawn with, the eye, and for shadow passes `shadow = true` and `depth_shader`, the id of the shader that writes the shadow map: draw your casters with a `RenderShader` whose `.id` is that, with the mesh's positions, so they cast shadows too. Draw hooks run on the render thread, inside the frame's pass, and should leave the render state as they found it.

## Hot reload

Hooks hold function pointers into your game library. Add them in `start()` AND in `reloaded()`. The editor removes every hook before it unloads the library, and the runtime removes them when the session ends.

## Your own shader in a material

A material (`.mat`) can name a shader (to make one without writing code, see `docs/shader-graph.md`):

```json
{ "shader": "assets/shaders/ripple", "param0": [0.2, 1, 0, 0], "map0": "assets/textures/noise.png" }
```

The file is `ripple.glsl` on OpenGL and `ripple.hlsl` on Direct3D 11 (write both to ship on both). It has two sections:

```glsl
//@vertex
#version 330
in vec3 vertexPosition; in vec2 vertexTexCoord; in vec3 vertexNormal;
uniform mat4 mvp; uniform mat4 matModel;
out vec2 uv; out vec3 world;
void main() { uv = vertexTexCoord; world = (matModel * vec4(vertexPosition, 1.0)).xyz; gl_Position = mvp * vec4(vertexPosition, 1.0); }
//@fragment
#version 330
in vec2 uv; in vec3 world;
uniform sampler2D texture0;     // the material's albedo_map
uniform sampler2D userMap0;     // map0 .. map3
uniform vec4 userParam0;        // param0 .. param3
uniform float userTime;         // seconds
//@lighting                     // optional: the engine's lights (eb_lit, eb_fog), see below
out vec4 finalColor;
void main() { ... }
```

The shader gets what the engine's own gets, by name: `mvp`, `matModel`, `matView`, `matProjection`, `matNormal`, `colDiffuse` (the model's tint times the albedo), `texture0` (albedo map), `texture1` (roughness map), plus `userParam0..3`, `userMap0..3` and `userTime`. Vertex inputs are `vertexPosition`, `vertexTexCoord`, `vertexNormal`, `vertexColor`, `vertexTangent`, `vertexTexCoord2`. Declare only what you use. The line `//@lighting` inside the fragment section is replaced by the engine's lighting code, which declares the light uniforms (the engine fills them) and gives `vec3 eb_lit(vec3 albedo, float metallic, float rough, vec3 N, vec3 P)` (every light, ambient and shadows) and `vec3 eb_fog(vec3 color, vec3 P)`; leave it out for an unlit shader. In HLSL the same names apply (see `render.h` for the layout rules; with `//@lighting`, keep registers t7 to t10, t15, s7 and s10 free, and samplers go up to s13).

**Many copies at once (Scatter).** A Scatter whose material has such a shader draws its copies with it too. Put the line `//@instance` at the top of the vertex section and the copies are drawn up to 128 at a time. The line brings `eb_instance()` (this copy's model matrix; do not declare `matModel` yourself) and `eb_viewproj()` (projection times view; do not use `mvp`), and declares `vertexTangent`, `matView` and `matProjection`, so do not declare those. Example, trees that sway: `mat4 m = eb_instance(); vec4 w = m * vec4(vertexPosition, 1.0); w.x += sin(userTime * 2.0 + w.z) * 0.4 * vertexPosition.y; gl_Position = eb_viewproj() * w;`. In HLSL the vertex input must also hold `float4 vertexTangent : TANGENT; uint iid : SV_InstanceID;` and the call is `eb_instance(i.iid, i.vertexTangent)`; there `eb_viewproj()` is used as `mul(eb_viewproj(), w)`. Without the line, each copy is drawn one by one. The shadows come from the standard depth shader, so they do not sway.

Notes: a model with such a material is drawn one mesh at a time, not batched or skinned on the GPU. A shader that does not build, or is missing, is logged once and the model is drawn with the normal one. The file is read again when it changes (checked once a second). Shadows of the model still come from the standard depth shader.

## Your own shader on the ground

The Terrain component's `surface` field names a file (`assets/shaders/snow`, read as `snow.glsl`, or `snow.hlsl` on Direct3D 11). It holds one function that the standard terrain shader calls for every pixel, after the layers are blended and before the lights:

```glsl
void terrain_surface(inout vec3 albedo, inout vec3 N, inout float rough, vec3 P, vec4 splat, vec2 uv) {
    float up = smoothstep(userParam0.x, 1.0, N.y);           // snow on flat ground
    albedo = mix(albedo, vec3(0.95, 0.97, 1.0), up);
    rough = mix(rough, 0.4, up);
}
```

In HLSL the function is `void terrain_surface(inout float3 albedo, inout float3 N, inout float rough, float3 P, float4 splat, float2 uv)`, the maps are `Texture2D userMap0..3` with `SamplerState userMap0_smp..`, and the parameters are `userParam0..3` and `userTime`. In HLSL the function is `void terrain_surface(inout float3 albedo, inout float3 N, inout float rough, float3 P, float4 splat, float2 uv)`, the maps are `Texture2D userMap0..3` with `SamplerState userMap0_smp..3_smp`, and `userParam0..3` and `userTime` are declared. `P` is the world position, `splat` the four layer weights, `uv` the layer texture coordinates. `userParam0..3` (the component's `param0..3`), `userMap0..3` (`map0..3`) and `userTime` are declared for you. Overlays and decals, fog and shadows still apply after it. A file that does not build is logged and the standard look is used.

## Per-instance buffers and data images (`render.h`)

`RenderDraw.instance_attrs` marks vertex attributes whose buffer holds one value per instance, not per vertex: give `instances = n`, the attribute buffers with n values, and the shader reads them as ordinary vertex inputs, one set per copy (a colour in `vertexColor`, an offset in `vertexTexCoord2`, a matrix in four attributes, and so on). A buffer changed with `Render_UpdateBuffer` streams again on the next draw.

For big arrays of numbers a shader reads by index (what a storage buffer is for), make a data image with `Render_MakeDataImage` (RGBA32F; a sampler named `data...`, read with `texelFetch`) and change its numbers with `Render_UpdateDataImage(image, floats)`. Real storage buffers and compute shaders are not offered: OpenGL 3.3 and macOS lack them.

## Checking it

`bench_extensions` (needs a display; under Xvfb it runs on software OpenGL) draws a cube with a material shader, three instances from per-instance buffers, a data image that changes, and the hooks, and checks the pixels. The system hooks have a headless test (`test_hooks`). Its shaders are GLSL, so it does not run on Direct3D 11.
