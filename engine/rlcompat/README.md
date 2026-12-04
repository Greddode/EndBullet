# rlcompat (paused, not built yet)

The start of a raylib-compatible layer on sokol: the raylib 6.2 API the engine, the editor
(raygui included) and games use, implemented over sokol_app / sokol_gfx, so the engine can
drop raylib without rewriting its callers.

Done so far (compiles, not yet wired into CMake or tested):
- `src/rl_files.c`: files, folders, paths, logging, memory, raw-DEFLATE compression
- `src/rl_text.c`: TextFormat, number parsing, UTF-8, colour helpers
- `src/rl_math.c`: raymath (compiled once), ray and bounds tests, screen-to-world rays

Vendored: `include/` (raylib 6.2 headers, zlib), `external/` (sdefl, sinfl with added
output bounds checks, stb_truetype, stb_image_write, dr_wav/mp3/flac, stb_vorbis, qoa) and
`../third_party/sokol` (pinned, see its VERSION.txt).

Left: window, input and time on sokol_app; 2D drawing, fonts and textures; meshes, models,
shaders and render targets on sokol_gfx; audio decoding; the CMake switch (EB_BACKEND).
