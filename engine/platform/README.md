# eb_platform

The engine's platform layer on sokol: window, input, audio, math, files and drawing, in the
C API (names and rules of raylib 6.2) that games and parts of the engine use. It is implemented over sokol_app and, for everything drawn, over eb_render
(`engine/include/engine/render.h`, `engine/render/`), the engine's rendering interface on
sokol_gfx (OpenGL 4.3, or Direct3D 11 on Windows). eb_platform keeps that API's rules; the GPU
work is eb_render's. No third-party library is linked for it.

Its objects go into the engine libraries; `raylib` is the old name of the `eb_platform` interface target and still works, so
existing game code and add-ons build unchanged (as does `#include <raylib.h>`). The engine, the editor and the tests all build and run on it. `eb_platform_smoke [seconds]
[screenshot.png]` shows 2D and 3D shapes, a mesh, textures, text and a render texture. `SMOKE_TTF=<font file>` adds a TrueType font, `SMOKE_NO_MSAA=1` turns MSAA off.

Done:
- `src/rl_files.c`: files, folders, paths, logging, memory, raw-DEFLATE compression
- `src/rl_text.c`: TextFormat, number parsing, UTF-8, colour helpers
- `src/rl_math.c`: raymath (compiled once), ray and bounds tests, screen-to-world rays
- `src/rl_core.c`: window, keyboard, mouse, cursor, clipboard, time; `RLC_Run`
  (`include/eb_platform.h`) hands sokol_app the loop App_Run runs
- `src/rl_gfx.c`: the frame and modes: BeginDrawing / ClearBackground / EndDrawing, texture,
  2D, 3D and scissor modes, on eb_render's targets (passes begin lazily, so a clear before
  drawing becomes the pass's clear colour)
- `src/rl_rlgl.c`: rlgl's matrix stack (its modelview and projection are eb_render's view and
  projection), render state (eb_render's) and immediate mode (into eb_render's batch)
- `src/rl_texture.c`: textures over eb_render images (converted to RGBA8), render
  textures, filters and wrapping, DrawTexture*, reading pixels back
- `src/rl_image.c`, `src/rl_shapes.c`, `src/rl_font.c`: the image, shape and text
  code (zlib licence), on stb_image, stb_image_write, stb_truetype and stb_rect_pack
- `src/rl_sokol.c`: the sokol implementations but sokol_gfx's (eb_render's), plus what
  sokol_app has no API for: mouse warp, minimum window size, the desktop scale
- `src/rl_mesh.c`: meshes (one eb_render buffer per attribute), DrawMesh with a material
- `src/rl_shader.c`: the shader API over eb_render shaders (which read the source for
  its vertex inputs, uniforms and textures): `Shader.locs`, the default shader, material maps
- `src/rl_gamepad.c`: gamepads: evdev on Linux (any pad that follows the kernel's gamepad
  layout; new ones are found every two seconds), XInput on Windows, rumble on both
- `src/rl_model.c`: models, materials, glTF loading and CPU-skinned animation
- `src/rl_audio.c`, `src/rl_audio_libs.c`: wave loading and its decoders
- `src/rl_audio_play.c`: the audio device, Sound and Music on sokol_audio (PulseAudio, WASAPI).
  Music streams (WAV, OGG, MP3, FLAC; `src/rl_audio_stream.c`) through a ring that
  UpdateMusicStream keeps filled, so call it every frame as in the reference API; QOA loads whole
- `src/rl_audio_play.c` also has AudioStream (UpdateAudioStream or a callback fills a ring;
  IsAudioStreamProcessed is true while at most one buffer waits) and the audio processors
- `src/rl_audio_wave.c`: WaveFormat (linear resampling, channel mixing: the reference uses miniaudio),
  WaveCopy, WaveCrop, LoadWaveSamples

Differences from the reference API: windows are sized in pixels like the platform's, and GetWindowScaleDPI
gives the desktop's scale. SetTargetFPS is ignored (frames follow vsync). SetGamepadMappings does nothing: buttons
follow the kernel's and XInput's fixed layouts.
Every texture is RGBA8 on the GPU. Shapes use the white texture (id 1), not the default
font's corner. ImageFormat drops an image's mipmaps. Windows is untested, Direct3D 11 most of all.

Vendored: `include/` (raylib 6.2 headers, zlib), `external/` (sdefl, sinfl with added
output bounds checks, stb_truetype, stb_rect_pack, stb_image_write, dr_wav/mp3/flac,
stb_vorbis, qoa; stb_image comes from `../third_party/stb`) and
`../third_party/sokol` (pinned, see its VERSION.txt).

What sokol cannot do, so eb_platform does not pretend to:
- These warn and do nothing: EnableEventWaiting, SwapScreenBuffer and PollInputEvents (RLC_Run
  owns the loop and frames follow vsync), GetClipboardImage (sokol's clipboard is text only),
  BeginVrStereoMode (the batch has no per-eye viewports; LoadVrStereoConfig works).
- Flags fixed when the window opens (vsync, MSAA, resizable, high DPI, transparent, mouse
  passthrough, interlaced) only warn in SetWindowState. Borderless windowed is fullscreen.
- Cubemaps (LoadTextureCubemap, samplerCube in GLSL, TextureCube in HLSL) are RGBA8 with one mip level; they cannot be read back, updated or given mipmaps.
- rlgl's GL object calls are missing: vertex arrays and attribute setup, framebuffers,
  shader programs and uniforms by GL location, shader buffers and compute, stereo, point and
  line sizes, smooth lines, colour masks, texture slots, raw vertex-array draws and the render
  batch object. Use the high-level functions (meshes, shaders, render textures) instead.
- Automation events record and play keys, mouse and window events only (not gamepads, touch
  or gestures). DrawMeshInstanced draws once per instance; shaders reading an
  instanceTransform attribute do not load. GetKeyName follows a US layout.

Models load glTF only. Shader uniforms go into up to 8 blocks of 16; sampler2D is the only
texture type. Animation skins on the CPU.

## Direct3D 11

`-DEB_GFX=d3d11` (Windows only) builds on Direct3D 11 instead of OpenGL, and defines
`RLC_HLSL`: shaders given to LoadShader are then HLSL (shader model 5, entry point `main`), and
code with its own shaders picks its HLSL source under `#if defined(RLC_HLSL)` (the engine's
terrain, voxel and model shaders do). The HLSL is read by these rules (eb_render's, also in
render.h):

- Uniforms live in `cbuffer`s, each with a `register(bN)`. Types: float, int, uint and bool
  (1 to 4 wide), and `float4x4`; arrays of them. No `packoffset`, no `row_major`. A uniform
  may be in a cbuffer of each stage: setting it sets both.
- Matrices are column-major, so `mul(mvp, float4(pos, 1.0))` is GLSL's `mvp * vec4(pos, 1.0)`.
- Vertex inputs are struct members named as the reference API names them, with any semantic:
  `float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; float3 vertexNormal
  : NORMAL; float4 vertexColor : COLOR0;` (also vertexTangent, vertexTexCoord2).
- Each `Texture2D name : register(tN)` is sampled with a `SamplerState` at `register(sN)`;
  name them `texture0`... as the reference API does.
- Put `SV_Position` last in the vertex output, so the pixel shader's input can leave it out.

Render textures are drawn upside down there, so their rows lie as OpenGL leaves them and
code that draws one with a negative source height shows it the right way up on both.

## Credit

The API, many function behaviours and some code (images, shapes, text, collisions, audio files,
the headers) come from [raylib](https://github.com/raysan5/raylib) by Ramon Santamaria and
contributors, used under the zlib licence (`LICENSE-raylib.txt`). The headers keep the
`raylib.h` names so existing code compiles unchanged.
