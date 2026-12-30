# Effects that use depth

Ambient occlusion and depth of field are part of the `PostFx` component (right-click > "Create post-processing"). Both are off until you switch them on.

## Ambient occlusion

Darkens corners, cracks and the places where things touch, where little light gets in.

| Field | What it does |
|---|---|
| Occlusion | On or off |
| Occlusion radius | How far the darkening reaches, metres. About 0.5 for rooms and characters, 2 or more for big buildings |
| Occlusion intensity | How dark it gets |

It is worked out from the picture, so it knows only what is on the screen. It covers models, Scatter copies and terrain; water, glass, sprites and particles are drawn over it. Voxel worlds and first-person arms are left out. It darkens sunlit places too, so keep the intensity near 1. For creases that belong to one model, an occlusion map in its material is sharper; both can be used together.

## Depth of field

Blurs what is nearer or farther than the focus, like a camera lens.

| Field | What it does |
|---|---|
| Focus | On or off |
| Focus on | An entity that stays in focus, for example the character. Empty: Focus distance is used |
| Focus distance | Metres from the camera |
| Focus range | Metres around the focus that stay sharp |
| Focus falloff | Metres from there to the full blur |
| Focus blur | The full blur, in pixels of a 1080-line picture; it looks the same at every window size |

Scripts can change these fields while the game runs, for example to move the focus in a cutscene. First-person arms always stay sharp. In the editor the blur shows during Play and while the entity with the `PostFx` is selected. What does not write depth (glass, particles) is blurred like the thing behind it.

## Depth in your own effects

In a Custom effect's `.postfx` file, `scene_depth(uv)` gives the metres from the camera to what shows at `uv`: 1000000 for the sky, 0 for first-person arms.

```
float4 effect(float2 uv) {                 // colour drains away with distance
    float4 c = S0(uv);
    float far = saturate((scene_depth(uv) - 20.0) / 60.0) * amount;
    float l = luma(c.rgb);
    return float4(lerp(c.rgb, float3(l, l, l), far), c.a);
}
```

The depth is worked out only when an effect uses it. The scene must be drawn with `Scene_Draw`, as the templates do.
