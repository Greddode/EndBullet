# Effects that use depth

Ambient occlusion, depth of field, screen reflections, sun rays and motion blur are part of the `PostFx` component (right-click > "Create post-processing"). All are off until you switch them on.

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

## Screen reflections

Smooth surfaces reflect what is on the screen: models, Scatter copies, terrain, and water. How sharp a reflection is comes from the material's roughness; from 0.6 up there is none. **Reflection reach** is how far a reflected ray goes, in metres; shorter is more exact.

- What is off the screen, or hidden behind something, cannot be reflected this way. There, and at the picture's edges, it fades into the reflection probe's or the sky's reflection, so use them together.
- Surfaces that face the camera head on show no screen reflections: what they would show is behind the camera.
- The picture that is reflected is the one of the frame before, so a very fast thing trails its reflection by a frame.
- It needs a perspective camera. Material shaders of your own get it with `//@lighting`.

## Sun rays

Light shafts from the Directional light, where the sky shows past what stands before the sun. **Sun rays intensity** is how strong, **Sun rays length** how far they reach. They fade as the sun leaves the picture; with the sun behind the camera there are none.

## Motion blur

Smears each pixel along the way it moved since the frame before: models that move, and everything when the camera turns or moves. **Motion blur amount** 0.5 is like film, 1 smears the whole of a frame's motion. The faster the game runs, the less there is to smear. A cut to another place is not smeared.

A model that moves with the camera, like the character it follows, stays sharp. Two things are smeared only by the camera's motion, not their own: arms and legs moving inside an animation, and crowds that are animated on the graphics card. First-person arms always stay sharp. Like depth of field, it shows in the editor during Play and while the `PostFx` is selected.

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

## Memory

The working images these effects draw into (the half-size ones for occlusion, focus, sun rays and mist, and the full-size ones for focus and motion blur) come from one small pool. Effects that need the same size and format take turns with the same image, and an image that no effect has asked for in about 90 frames is freed, so switching an effect off gives its memory back. `PostFx_ScratchBytes()` reports what the pool holds. Images that must last from one frame to the next (the temporal anti-aliasing history, the velocity image, the distance image) are not in it.
