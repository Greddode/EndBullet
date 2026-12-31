# Exporting Games

**File > Export game** saves, then writes your game into the `export` folder inside your project: a program named after your game, plus a `.pak` file with the scenes, models and scripts.

- Run the program to play outside the editor. Esc quits.
- To share it, zip the export folder. Players unzip it and run the program. They don't need the editor.
- The game is built for the system you exported on. For Windows players, export from the Windows editor; for Linux players, from the Linux editor.
- On Windows, players may see the **Windows protected your PC** box the first time (More info, Run anyway), because the program isn't code-signed.

## Built-in game or your own code

A new project from the installed editor uses the **built-in game**: the template game that ships with the editor, with behaviour from Lua scripts. Its `project.json` says `"game_module": "builtin"` and `"game_program": "builtin"`. Play and Export need no compiler.

A project can instead have C game code of its own, built with CMake against the engine (see [[Building from Source]]). The editor loads it as a module and hot reloads it while you edit.
