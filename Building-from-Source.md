# Building from Source

You need CMake 3.20 or newer and a C11 compiler: GCC, Clang, MSVC (Visual Studio 2022 17.5 or newer) or MinGW-w64.

On Linux you also need the X11, GL and PulseAudio development packages. On Debian or Ubuntu:

```
sudo apt install libx11-dev libxi-dev libxcursor-dev libgl-dev libpulse-dev
```

## Build, test, run

```
git clone https://github.com/Greddode/EndBullet
cd EndBullet
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
ctest --test-dir build
./build/editor/ebeditor path/to/project
```

| Option | Default | |
|---|---|---|
| `EB_GFX` | `gl` | `gl` or `d3d11` (Windows only) |
| `EB_BUILD_EDITOR` | `ON` | build `ebeditor` |
| `EB_BUILD_TESTS` | `ON` | build the tests in `engine/tests` and `editor/tests` |

Debug builds define `DEV_TOOLS`. The code builds without warnings (`-Wall -Wextra`, or `/W4` on MSVC), and CI treats warnings as errors.

## Windows

**MSVC**, from a Developer Command Prompt:

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DEB_GFX=d3d11
cmake --build build
```

**MinGW-w64**, from an MSYS2 UCRT64 shell (install `mingw-w64-ucrt-x86_64-gcc`, `-cmake` and `-ninja`): the same commands.

## Cross-compiling for Windows from Linux

With MinGW-w64 and Wine installed (Wine also runs the bindings generator during the build):

```
cmake -S . -B build-win -DCMAKE_SYSTEM_NAME=Windows \
      -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc \
      -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres \
      -DCMAKE_CROSSCOMPILING_EMULATOR=wine \
      -DCMAKE_BUILD_TYPE=Release -DEB_GFX=d3d11
cmake --build build-win -j
ctest --test-dir build-win
```

## Checking with MSVC on Linux

With [msvc-wine](https://github.com/mstorsjo/msvc-wine) installed (on Arch, the AUR package `msvc-wine-git`, in `/opt/msvc`):

```
packaging/windows/build-msvc.sh [Debug|Release] [gl|d3d11] [--test]
```

It builds with Microsoft's compiler under Wine, with warnings as errors as CI does.

## Using the engine from a game

Add this repository as a submodule and call `add_subdirectory(<path>)`. Link `engine` for the shipped game program, or `engine_shared` (`libebengine`) for the module the editor loads and hot reloads. A game implements `GameAPI` (`engine/include/engine/game_api.h`). The project template in `editor/templates` shows the layout.
