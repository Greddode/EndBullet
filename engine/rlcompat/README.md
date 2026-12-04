# rlcompat (in progress)

A raylib-compatible layer on sokol: the raylib 6.2 API the engine, the editor (raygui
included) and games use, implemented over sokol_app / sokol_gfx (OpenGL 4.3 first, D3D11
later), so the engine can drop raylib without rewriting its callers.

Build it with `-DEB_BACKEND=sokol` (the default stays `raylib` until the layer is complete).
Its objects go into the engine libraries; `raylib` then names the `rlcompat` interface target.
The engine, the editor and the tests all build and run on it. `rlcompat_smoke [seconds]
[screenshot.png]` shows 2D and 3D shapes, a mesh, textures, text and a render texture. `SMOKE_TTF=<font file>` adds a TrueType font, `SMOKE_NO_MSAA=1` turns MSAA off.

Done:
- `src/rl_files.c`: files, folders, paths, logging, memory, raw-DEFLATE compression
- `src/rl_text.c`: TextFormat, number parsing, UTF-8, colour helpers
- `src/rl_math.c`: raymath (compiled once), ray and bounds tests, screen-to-world rays
- `src/rl_core.c`: window, keyboard, mouse, cursor, clipboard, time; `RLC_Run`
  (`include/rlcompat.h`) hands sokol_app the loop that App_Run runs under raylib
- `src/rl_gfx.c`: the frame and its render passes: BeginDrawing / ClearBackground /
  EndDrawing, texture, 2D, 3D and scissor modes. Passes begin lazily, so a clear before
  drawing becomes the pass's clear colour
- `src/rl_rlgl.c`: rlgl's matrix stack, render state and immediate-mode batch, recorded as
  commands and drawn through transient vertex buffers with one built-in shader
- `src/rl_texture.c`: textures (pixels stay on the CPU until first drawn, so mipmaps are
  made there), render textures, filters and wrapping, DrawTexture*, reading pixels back
- `src/rl_image.c`, `src/rl_shapes.c`, `src/rl_font.c`: raylib's own image, shape and text
  code (zlib licence), on stb_image, stb_image_write, stb_truetype and stb_rect_pack
- `src/rl_sokol.c`: the sokol implementations, plus what sokol has no API for: mouse warp,
  minimum window size, the desktop scale, and (OpenGL only so far) wireframe and reading
  textures and the screen back
- `src/rl_mesh.c`: meshes (one buffer per attribute; changed ones stream when drawn), shaders
  (GLSL parsed for its `in` attributes and uniforms, which sokol then finds by name), DrawMesh
- `src/rl_model.c`: raylib's models, materials, glTF loading and CPU-skinned animation
- `src/rl_audio.c`, `src/rl_audio_libs.c`: raylib's wave loading and its decoders

Differences from raylib: windows are sized in pixels like raylib's, and GetWindowScaleDPI
gives the desktop's scale. SetTargetFPS is ignored (frames follow vsync). No gamepads yet.
Every texture is RGBA8 on the GPU. Shapes use the white texture (id 1), not the default
font's corner. ImageFormat drops an image's mipmaps. The minimum window size works on Linux
only so far. Windows is untested.

Vendored: `include/` (raylib 6.2 headers, zlib), `external/` (sdefl, sinfl with added
output bounds checks, stb_truetype, stb_rect_pack, stb_image_write, dr_wav/mp3/flac,
stb_vorbis, qoa; stb_image comes from `../third_party/stb`) and
`../third_party/sokol` (pinned, see its VERSION.txt).

Models load glTF only. Shader uniforms go into up to 8 blocks of 16; sampler2D is the only
texture type. Animation skins on the CPU.

Left: gamepads; the minimum window size on Windows; D3D11; then switching the default.
