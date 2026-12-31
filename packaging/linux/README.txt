EndBullet Editor @VERSION@ for Linux
====================================

Start here: open Getting-Started.pdf (or Getting-Started.html) in this folder.

What is in this folder
  ebeditor              the EndBullet Editor: run it (./ebeditor, or ebeditor <project folder>)
  libebengine.so        the engine
  ebgame.so, player/    the built-in game: Play runs it, Export ships it with your game
  templates/            the files a new project starts with
  tools/get-source.sh   fetches the engine's source, which games with their own C code build
                        against (the editor runs it: Edit > Settings > Build tools)
  Lua-API.txt           every Lua function scripts can use
  runtimes/             JavaScript and Python for scripts (Export adds them to games that
                        have .js or .py files), and what C++ and Rust scripts are built with
  LICENSE.txt           the Mozilla Public License 2.0

Needs a 64-bit Linux with OpenGL 4.3, X11 (or Wayland with XWayland) and PulseAudio or
PipeWire. The libraries it uses: libX11, libXi, libXcursor, libGL (glvnd), libpulse.

Your settings and recent projects are kept in ~/.config/endbullet.
Projects go wherever you create them (your Documents folder, by default).

EndBullet is free software under the Mozilla Public License 2.0. The editor's font is Inter,
under the SIL Open Font License (Inter-Font-License.txt).
