# rlcompat (in progress)

A raylib-compatible layer on sokol: the raylib 6.2 API the engine, the editor (raygui
included) and games use, implemented over sokol_app / sokol_gfx (OpenGL 4.3 first, D3D11
later), so the engine can drop raylib without rewriting its callers.

Build it with `-DEB_BACKEND=sokol` (the default stays `raylib` until the layer is complete).
Its objects go into the engine libraries; `raylib` then names the `rlcompat` interface target.
For now only `rlcompat_smoke` links: run it to see a window, input and the frame loop.

Done:
- `src/rl_files.c`: files, folders, paths, logging, memory, raw-DEFLATE compression
- `src/rl_text.c`: TextFormat, number parsing, UTF-8, colour helpers
- `src/rl_math.c`: raymath (compiled once), ray and bounds tests, screen-to-world rays
- `src/rl_core.c`: window, keyboard, mouse, cursor, clipboard, time; `RLC_Run`
  (`include/rlcompat.h`) hands sokol_app the loop that App_Run runs under raylib
- `src/rl_gfx.c`: the frame (BeginDrawing / ClearBackground / EndDrawing)
- `src/rl_sokol.c`: the sokol implementations, plus mouse warp, minimum window size and the
  desktop scale, which sokol_app has no API for

Differences from raylib: windows are sized in pixels like raylib's, and GetWindowScaleDPI
gives the desktop's scale. SetTargetFPS is ignored (frames follow vsync). No gamepads yet.
The minimum window size works on Linux only so far. Windows is untested.

Vendored: `include/` (raylib 6.2 headers, zlib), `external/` (sdefl, sinfl with added
output bounds checks, stb_truetype, stb_image_write, dr_wav/mp3/flac, stb_vorbis, qoa) and
`../third_party/sokol` (pinned, see its VERSION.txt).

Left: 2D drawing, fonts and textures; meshes, models, shaders and render targets on
sokol_gfx; images; audio decoding; gamepads; then switching the default.
