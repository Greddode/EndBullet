# EndBullet Engine

An open-world game engine and editor written in C11 on sokol (with raylib's API, through
[engine/rlcompat](engine/rlcompat/README.md)): heightmap terrain, an ECS
with scenes, a work-stealing job system, reflection, and an editor with Play mode and hot
reload of the game's code.

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build -j
    ./build/editor/ebeditor path/to/project

Use it from a game as a submodule: `add_subdirectory(<path to this repo>)`, then link
`engine` (the game program) or `engine_shared` (the module the editor loads).

Licensed under the Mozilla Public License 2.0 (see LICENSE).
