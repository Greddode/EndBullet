# FAQ

**Is EndBullet free?** Yes, under the Mozilla Public License 2.0.

**Do I need a compiler?** No. New projects use the built-in game and Lua scripts. A compiler and CMake are only needed for projects with their own C code, or to build the editor.

**Which platforms?** Windows 10 and 11 and 64-bit Linux. OpenGL 4.3 everywhere, plus Direct3D 11 on Windows.

**Is it raylib?** No. Games use raylib's API through `engine/rlcompat`, which runs on the engine's own renderer, so raylib isn't needed.

**What model formats work?** glTF (`.glb`, `.gltf`), `.obj` and `.fbx`. Models are cooked by the asset database.

**Are my projects safe if the editor crashes?** Autosave keeps a copy every two minutes after a change, and the editor offers to recover it.

**Does it support macOS?** Not yet.

**Where is the Lua API list?** [[Lua API Reference]], and `Lua-API.txt` in the install folder.
