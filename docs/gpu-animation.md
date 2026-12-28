# Animation on the GPU

Many copies of one animated model are skinned by the graphics card. Nothing to turn on: when a model has `Scene_SetGpuSkinning(n)` (default 4) or
more copies with an `Animator` in view, they are drawn together.

- **How.** The first time a crowd wants a model, all its clips are baked into one float texture (a row per frame, three texels per bone). A copy
  is a few numbers (which rows, how far between them, the clip it is fading out of, its tint), and 64 copies are one draw call. Every copy has its
  own clip, time, crossfade and tint, and none of them shares a pose with another.
- **Crossfades** blend the two clips' matrices, which looks the same as the CPU's blend of rotations for short fades.
- **Far copies** use simpler models through `ModelLod`: each file is baked and batched on its own.
- **Limits.** A model's clips may have 16,384 frames in all, and bones x 3 may not pass 16,384. Models that do not fit, see-through animated models
  and first-person models keep the CPU pose. A crowd's shadow passes use the last CPU pose, so shadows of a crowd stand in the rest pose.
- **Measure it.** `bench_stress --window --stress 300 --crowd 1000` (`--no-gpu-skinning` for the old way). The line "N animated copies skinned on the GPU" says how many.

Renderer: `Render_MakeDataImage(w, h, floats)`; a `sampler2D` named `data...` is read unfiltered (`texelFetch`), also in the vertex shader; `RENDER_ATTR_BONES` and
`RENDER_ATTR_WEIGHTS` are float4 vertex attributes (`Mesh.vboId[7]` and `[8]`). The Direct3D 11 version of the shader is written but has not been run.
