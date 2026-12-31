EndBullet Editor @VERSION@ for Windows
======================================

Start here: open Getting-Started.pdf (or Getting-Started.html) in this folder.

What is in this folder
  ebeditor.exe          the EndBullet Editor (it draws with OpenGL)
  direct3d\ebeditor.exe the same editor drawing with Direct3D 11; try it if the first one
                        shows a black window, does not start or runs slowly
  libebengine.dll       the engine
  ebgame.dll, player\   the built-in game: Play runs it, Export ships it with your game
  templates\            the files a new project starts with
  tools\get-tools.ps1   downloads the build tools, and the engine's source that games
                        with their own C code build against
  Lua-API.txt           every Lua function scripts can use
  runtimes\             JavaScript and Python for scripts (Export adds them to games that
                        have .js or .py files), and what C++ and Rust scripts are built with
  tools\                downloads the optional build tools (CMake and a C/C++ compiler, Rust)
                        for Edit > Settings; they go in %LOCALAPPDATA%\EndBullet\toolchains
  LICENSE.txt           the Mozilla Public License 2.0

Needs Windows 10 or 11, 64-bit, and a graphics card with OpenGL 4.3 or Direct3D 11.

Your settings and recent projects are kept in %APPDATA%\EndBulletEditor.
Projects go wherever you create them (your Documents folder, by default).

EndBullet is free software under the Mozilla Public License 2.0. The editor's font is Inter,
under the SIL Open Font License (Inter-Font-License.txt).
