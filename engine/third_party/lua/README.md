# Lua 5.4.9

The Lua interpreter as a library, from https://www.lua.org/ftp/lua-5.4.9.tar.gz
(sha256 2335b6c582a52654f94612bf10d2f4672805d05329aa6568b1d8cd9e5c6fb8e6).

`src/` is the release's `src/` folder without `lua.c` and `luac.c` (the stand-alone
programs) and the Makefile. The files are unchanged. Built by `CMakeLists.txt` as the
`lua_core` object library, which goes into both builds of the engine.

License: MIT, see LICENSE (the same text as at the end of `src/lua.h`).
To update: replace `src/` with a newer 5.4.x release's `src/` and remove the same files.
