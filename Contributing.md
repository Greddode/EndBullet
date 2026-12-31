# Contributing

Bug reports and ideas go in [Issues](https://github.com/Greddode/EndBullet/issues). Please include what you did, what you expected, what happened, your OS and graphics card, whether you used the OpenGL or Direct3D editor, and the Log (Log panel > Copy all).

## Code

1. Build and run the tests ([[Building from Source]]).
2. Keep the code C11 and free of warnings (`-Wall -Wextra`, `/W4`). CI fails on any.
3. Run `ctest` before you open a pull request. New engine behaviour comes with a test in `engine/tests`, editor behaviour in `editor/tests`.
4. The engine knows nothing about any particular game. Game code belongs in a game's own repository.

## Layout

| Folder | What |
|---|---|
| `engine/` | the engine: ECS, renderer (`render/`), raylib layer (`rlcompat/`), scripting, assets |
| `engine/tools/bindgen` | generates Lua bindings from `EB_SCRIPT` headers |
| `editor/` | the editor (Nuklear UI), and `templates/` for new projects |
| `packaging/` | Windows and Linux installers and release notes |
| `docs/guide/` | the Getting Started guide shipped with releases |

## Licence

Contributions are under the [Mozilla Public License 2.0](https://github.com/Greddode/EndBullet/blob/main/LICENSE).
