# Post-Processing

A **PostFx** component changes how the finished picture looks: exposure, tone mapping, bloom, a vignette, and distance fog. Add one to any entity (**Create post-processing** in the scene panel or the viewport's right-click menu). If several exist, the main camera's own is used, else the first one that is switched on.

The built-in effects run in a fixed order. Effects you order yourself are under [Effect chain](#effect-chain) below.

Occlusion, focus blur, screen reflections, sun rays and motion blur are on [Depth and Screen Effects](Depth-and-Screen-Effects). Fog that light shows in is on [Mist](Mist). Smooth edges, automatic exposure, effect areas, colour tables and lens flares are on [Exposure, Areas and Flares](Exposure-Areas-and-Flares).

## The settings

| Setting | What it does |
|---|---|
| **enabled** | Off acts as if the component were not there. |
| **exposure** | Brightens or darkens the picture before bloom and tone mapping. 1 leaves it as drawn. |
| **tonemap** | How bright values are squeezed into the screen's range: **None**, **Reinhard** (soft, keeps colour), **ACES** (cinematic, more contrast), **Filmic** (warm, strong highlights roll-off). |
| **bloom** | Bright things glow. **threshold** is how bright a pixel must be, **softness** how gently the glow fades in, **intensity** how strong, **levels** (1 to 6) how wide. |
| **vignette** | Darker corners. **intensity** is how dark, **smoothness** how far in it reaches. |
| **fog** | Distance fog on terrain and models. **fog_sky_color** uses the Sky's colour (else **fog_color**), **fog_density** is exponential (0.001 is a light haze over a kilometre), **fog_start** is the distance in metres before it begins. |

With tone mapping None, bloom off, vignette off and exposure 1, no extra passes run at all. Fog is not a pass: the lit shaders apply it, so it costs nothing extra and needs no extra image.

## In the editor

The 3D viewport shows the effects live. The selection boxes, light and camera outlines, collider view and the terrain and tile tools are drawn after the passes, on top of the processed picture, so they keep their own colours. They are not hidden by the scene, since the processed picture has no depth.

## Effect chain

On top of the built-in set, **post effects** form an ordered chain that runs on the finished picture (after tone mapping, so in display colours). Each effect is one entity with a `PostEffect` component: **Create post effect** in the scene panel or viewport menu, or Add Component > PostEffect. Make as many as you like.

| Setting | Meaning |
| --- | --- |
| Enabled | Off skips the pass. |
| Kind | Grade, Blur, Sharpen, Pixelate, Chromatic aberration, Film grain, or Custom. |
| Order | Lower runs first. Equal orders run the older entity first. |
| Amount | 0 to 1: how much of the effect replaces the picture. |
| Radius | Pixels: blur radius, pixel block size, colour fringe or grain size. |
| Saturation, Contrast, Brightness, Tint | Grade only. |
| Shader, Params | Custom only. |

A PostEffect works with or without a PostFx component. With only effects, the picture is not tone mapped.

### Custom shaders

A Custom effect names a text file in the project (use the extension `.postfx`) that defines one function:

```hlsl
float4 effect(float2 uv) {
    float2 w = float2(sin(uv.y * 40.0 + texel.w * 3.0), 0.0) * 0.004 * params.x;
    return S0c(uv + w);
}
```

You can use:

- `S0(uv)`: the picture so far. `S0c(uv)` is the same with `uv` clamped to the edges.
- `texel.xy`: the size of one pixel in uv. `texel.w`: seconds.
- `amount`: the component's Amount. `params`: its four numbers (a `float4`). A Custom shader decides for itself how to use Amount.
- `luma(c)`, `hash(uv)`, `float2` `float3` `float4`, `lerp`, `frac`, `saturate`.

Write it once, in these words: the same file runs on OpenGL and Direct3D 11. The file is reloaded when you save it; a file with an error is logged and the last working version keeps running (a new one that never worked is skipped, and the picture passes through).

## Fog on particles, water and voxels

Fog now covers every drawn thing. Terrain, models and water use the lit shaders' fog. Voxel meshes take the PostFx fog as exponential fog on top of their own linear `Voxel_SetFog`. Particles blend toward the fog colour by distance; additive particles fade out instead, since light does not show through haze. A Particles component has a **Fogged** checkbox (on by default) to opt out.

## In your game

A game made from the editor's templates (and the built-in game) does this for you. If your own game module draws the scene, wrap the 3D drawing:

```c
bool post = PostFx_Begin(host->world);      // before ClearBackground
ClearBackground(sky_colour);
BeginMode3D(cam);
/* Scene_Lighting, Terrain_Draw, Scene_Draw ... */
EndMode3D();
if (post) PostFx_End();                     // then draw your HUD
```

If your game loads effect shaders from the project folder, call `PostFx_SetRoot(project_root)` once before `PostFx_Begin` (the templates do). `PostFx_Begin` sends the scene to a high-range image, and `PostFx_End` runs the passes and writes the result to the target you started on. Anything drawn after `PostFx_End`, such as UI, is not processed. Fog needs no wrapping: `Scene_Lighting` applies it.

The passes are written for both OpenGL and Direct3D 11. The Direct3D 11 version has not been run on a real Windows machine yet.

## Notes and limits

- The picture is drawn into a 16-bit float image so values above white can glow. Where that is not available it falls back to 8 bits, and bloom is then weaker.
- With post-processing on, the scene is drawn without multisampling (MSAA). **Antialiasing** smooths its edges instead.
- Tone mapping is applied to the colours as drawn, not to linear light, so ACES and Filmic look stronger than in engines that light in linear space. Lower the exposure if the picture is too dark.
- Fog is distance-based. It covers terrain, models, water, particles and voxel meshes (see below).
