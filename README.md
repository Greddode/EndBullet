# EndBullet Engine

> **Security notice.** EndBullet 0.3.0 to 0.4.4: installing or updating an add-on package (`.ebaddon`) made with a harmful name can delete the project folder it is installed into. The fix comes with the next release (0.5). Until you update, install add-on packages only from people you trust.

A game engine and its editor, written in plain C11 on [sokol](https://github.com/floooh/sokol).
Games get their window, input, audio, math and file functions from [engine/platform](engine/platform/README.md),
the engine's own platform layer on sokol and its renderer. The engine knows nothing
about any particular game: each game lives in its own repository and uses this one as a
submodule.

## What's in it

- **Rendering**: eb_render (`engine/include/engine/render.h`) does all GPU work on
  sokol_gfx, with OpenGL 4.3 or Direct3D 11 on Windows (`-DEB_GFX=gl|d3d11`).
- **World**: an ECS with scenes, prefabs, heightmap terrain, voxel chunks with liquids,
  physics (shapes, queries, a character controller, simple rigid bodies) and characters.
- **Game UI**: UI elements as scene entities (`engine/include/engine/gui.h`):
  Label, Button, TextBox, Image, Panel, CheckBox, Slider, ProgressBar and layout containers,
  placed by anchors and offsets on a canvas that scales with the window, scriptable from Lua
  (`UI.find`, `UI.connect`, `on_pressed`) and C. Drag and drop, scrolling lists, typewriter text
  and tooltips are included. **Themes** (`.theme` files with nine-patch pictures, per-widget
  overrides), ScrollBox, ListBox, Dropdown and Tabs, keyboard and gamepad navigation, tweens,
  rich text and translations (`.csv` string tables) come with it.
- **Lighting**: sun, hundreds of point, spot and area lights (up to 1024 at once), baked sun
  shadows, and opt-in shadows for point and spot lights (`cast_shadows`).
- **Code**: scripts in Lua 5.4, JavaScript, Python, C++ or Rust ([engine/languages](engine/languages/README.md)), which can be mixed in
  one game, with bindings generated from `EB_SCRIPT` headers
  (`engine/tools/bindgen`), reflection and a work-stealing job system.
- **Multiplayer**: one player hosts, up to 64 join ([docs/multiplayer.md](docs/multiplayer.md)). Shared entities with smoothed
  movement, named values and messages, from scripts or C; the same scripts run a single-player game.
- **Timeline**: cutscenes, camera moves and timed events from tracks of keys, with a scrubbing editor panel
  ([docs/timeline.md](docs/timeline.md)).
- **Gameplay API**: a Lua toolkit for games, described in `engine/include/engine/game_runtime.h`
  and the [wiki](https://github.com/Greddode/EndBullet/wiki/Gameplay-Systems): physics casts and
  triggers, levels and saves, `Random`, `Clock`, `Events` and `Stats`, a `Content` registry, a tile
  `Grid` with generated levels, `Inventory`, `Dialogue`, `Shop` and `Widgets`, and `Path` and `AI`.
- **Assets**: an asset database with stable GUIDs, model cooking, and export to a game
  program plus a `.pak` archive.
- **Undo**: terrain strokes are kept as the area they changed, and voxel strokes
  (`ChunkMap_BeginEdit`/`EndEdit`) as each changed voxel's value before and after.

## The editor

`ebeditor` opens any project folder (one with a `project.json`) or makes a new one from
a template: each folder in `editor/templates/projects` (a `template.cfg`, an optional
`thumbnail.png` and the `files/` it copies into the project) is one choice on the New project
page, so a new template is a new folder. There are Blank and Third Person, both with a HUD
built from UI entities.
The editor's interface is Nuklear, drawn through sokol_nuklear, with dockable
panels.

A new project either has C game code of its own (built with CMake against this engine), or
none: then it runs on the **built-in game**, the template game built once next to the editor
(`ebgame` for Play, `player/ebplayer` for Export), and its behaviour comes from scripts.
That needs no compiler, so it is what the editor makes unless you tick C game code. `project.json` says
`"game_module": "builtin"` and `"game_program": "builtin"` for such a project.

- **Scene editing**: a scene tree, an inspector, a gizmo, a terrain brush, prefabs, and an
  asset browser.
- **UI workspace**: next to 3D and Script (Ctrl+F4), the game's screen at a chosen size,
  where UI elements are added, picked, dragged, resized and anchored with anchor presets.
- **Tile tool**: paints a game's Grid in the viewport from a palette of the project's tile
  definitions, with rectangle fill, rotation and floors; each stroke is one undo step.
- **Play mode**: runs the game inside the editor and puts the scene back as it was on Stop.
  The game's code reloads while you edit.
- **Profiler and snapping**: a Profiler panel (Ctrl+Shift+P) with a frame graph and per-zone timings;
  the gizmo snaps to a grid, turn steps and scale steps (Y toggles, Ctrl flips for one drag).
- **Log**: every message from the engine, the editor, the game and its build, with Info,
  Warnings and Errors toggles, a search, repeats folded into one line, and copy. Click a
  line to read all of it, such as a Lua traceback. Errors and warnings that arrive while
  the Log is hidden show at the right of the menu bar; click there, or press Ctrl+Shift+L.
- **Undo and redo**: every change is a command that keeps only what it changed. That covers
  create, delete, reparent, add or remove a component, rename, value edits, terrain strokes,
  and prefab files.
- **Autosave and crash recovery**: two minutes after a change that isn't saved yet, the
  editor writes a copy of the scene, terrain and project settings to
  `<project>/.editor/autosave/`. Saving deletes it. If the editor stops without closing
  properly, it offers that copy the next time the project opens: Recover or Discard. In
  Play mode the copy is the scene as it was before Play. Set `autosave_seconds` in
  `editor.cfg` (0 turns it off); File › Autosave now writes one at once.
- **Actions, shortcuts and macros**: menus and shortcuts run named actions. The editor
  writes `shortcuts.cfg` next to its settings (`~/.config/endbullet/` on Linux,
  `%APPDATA%\EndBulletEditor\` on Windows). Change a shortcut, or remove it with `none`:

      edit.redo = Ctrl+Shift+Z, Ctrl+Y
      file.export = none

  A macro runs several actions as one undo step and appears in the Edit menu:

      macro.two_copies = scene.duplicate, scene.duplicate | Ctrl+Alt+D

  Edit › Reload shortcuts reads the file again.

Changes are listed in [CHANGELOG.md](CHANGELOG.md), and the
[wiki](https://github.com/Greddode/EndBullet/wiki) has the guides and the Lua reference.

## Building

You need CMake 3.20 or newer and a C11 compiler: GCC, Clang, MSVC (Visual Studio 2022 17.5
or newer) or MinGW-w64. On Linux you also need the X11, GL and PulseAudio development
packages. On Debian or Ubuntu:

    sudo apt install libx11-dev libxi-dev libxcursor-dev libgl-dev libpulse-dev

Build, test, and open a project:

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
    cmake --build build -j
    ctest --test-dir build
    ./build/editor/ebeditor path/to/project

Options:

| Option | Default | |
|---|---|---|
| `EB_GFX` | `gl` | `gl` or `d3d11` (Windows only) |
| `EB_BUILD_EDITOR` | `ON` | build `ebeditor` |
| `EB_BUILD_TESTS` | `ON` | build the tests in `engine/tests` and `editor/tests` |

Debug builds define `DEV_TOOLS`. The code builds without warnings (`-Wall -Wextra`, or `/W4`
on MSVC).

### Windows

With MSVC, from a Developer Command Prompt:

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DEB_GFX=d3d11
    cmake --build build

With MinGW-w64, from an MSYS2 UCRT64 shell (install `mingw-w64-ucrt-x86_64-gcc`,
`-cmake` and `-ninja`), use the same commands.

### Cross-compiling for Windows from Linux

With MinGW-w64 and Wine installed, you can build Windows binaries on Linux and run their tests
under Wine. Wine also runs the bindings generator during the build.

    cmake -S . -B build-win -DCMAKE_SYSTEM_NAME=Windows \
          -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc \
          -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres \
          -DCMAKE_CROSSCOMPILING_EMULATOR=wine \
          -DCMAKE_BUILD_TYPE=Release -DEB_GFX=d3d11
    cmake --build build-win -j
    ctest --test-dir build-win

### A Windows release

`packaging/windows/build.sh <version>` cross-compiles the editor on Linux with MinGW-w64 (an
OpenGL build, and a Direct3D 11 one in `direct3d/`) and writes into `dist/`: a zip of the
program folder, an installer (with NSIS's `makensis`), and the tester's guide
(`docs/guide/getting-started.html`) as a PDF (with Chrome, Chromium or LibreOffice). The
installer installs for the current user, with Start menu shortcuts and an uninstaller.

### Linux packages

`packaging/linux/build.sh <version>` builds a Release and writes into `dist/`: a tar.gz of the
program folder, a `.deb` for Debian and Ubuntu, and an AppImage (with `appimagetool`). The
packages put the program in `/opt/endbullet`, with an `ebeditor` command, a menu entry and an
icon. `packaging/linux/arch/PKGBUILD` builds the Arch package from a tagged release's source
and is ready for the AUR.

### Version numbers and crashes

The version is set once, in `project(EndBullet VERSION ...)` in the top `CMakeLists.txt`, and
becomes `engine/version.h` (`EB_VERSION_STRING`). The editor shows it in its title, start screen
and Help > About, every program logs it at startup, and `ebeditor --version` (and an exported
game's `--version`) prints it. Bump it for a release, set `pkgver` in `packaging/linux/arch/PKGBUILD`
to match, and tag `v<version>`; the release workflow stops if the tag and the CMake version differ.

`engine/crash.h` makes crashes visible: the editor and exported games write `log.txt` and, on a
crash, `crash-<date>.txt` (version, system, backtrace, end of the log) and show a dialog saying
where it is. The editor keeps them next to `editor.cfg` (`~/.config/endbullet`,
`%APPDATA%\EndBulletEditor`); a game keeps them in `~/.local/share/<name>` or `%APPDATA%\<name>`.
A game also shows its first script error in a dialog (later ones only go to the log).
`ebeditor --crash-test` crashes on purpose to see it.

### Releases

Pushing a tag such as `v0.1.0` runs `.github/workflows/release.yml`, which builds the Windows
and Linux files above, installs the Linux packages to export a small project with them, and
attaches everything to a draft GitHub Release to review and publish.

### Checking with MSVC on Linux

With [msvc-wine](https://github.com/mstorsjo/msvc-wine) installed (on Arch, the AUR package
`msvc-wine-git`, in `/opt/msvc`), `packaging/windows/build-msvc.sh [Debug|Release] [gl|d3d11]
[--test]` builds with Microsoft's compiler under Wine, with warnings as errors as CI does.

## Continuous integration

GitHub Actions (`.github/workflows/ci.yml`) builds Debug and Release and runs the tests on:

- Linux with GCC and with Clang
- Windows with MSVC, for both OpenGL and Direct3D 11
- Windows with MinGW-w64 (MSYS2 UCRT64), for both OpenGL and Direct3D 11

Warnings are treated as errors in every job.

## Using it from a game

Add this repository as a submodule and call `add_subdirectory(<path to it>)`. Link
`engine` for the shipped game program, or `engine_shared` (`libebengine`) for the module the
editor loads and hot reloads. A game implements `GameAPI` (`engine/include/engine/game_api.h`).
The project template in `editor/templates` shows the layout.

The engine's sources are in `engine/src/<part>/` and the editor's in `editor/<part>/`; the
READMEs in those two folders say what each part holds.

## AI Usage
Please do not Vibe-code, Assistant is ok but generated code or assets is not allowed. If something breaks you better know why and how to fix it. 


## License

Mozilla Public License 2.0 (see [LICENSE](LICENSE)).
