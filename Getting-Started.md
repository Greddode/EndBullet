# Getting Started

This takes about 20 minutes and ends with a small game you can export. You don't need a compiler.

## 1. Make a project

1. Start **EndBullet Editor**. The start screen appears.
2. Press **New project**, pick a template (**Blank** or **Third Person**), choose a **Location** (Browse...), type a **Name** and press **Create**.
3. The editor opens the new project. Third Person has a flat terrain, a Player you can walk around, a Player Camera that follows them, coins to collect with a counter on screen, and sample scripts in `assets/scripts`. Blank has a camera, a sun and a help panel.
4. Press **F5** to play. In Third Person, WASD walks, Shift runs, Space jumps and the mouse looks around (the cursor is locked: **Tab** frees it, a click takes it back). F5 or Esc stops, and the scene goes back to how it was.

To open a project later, click it under **Recent** or use **Open a project folder** (any folder with a `project.json`). An older project? **File > Upgrade project files** brings it to the current format.

## 2. Build a scene

- Right-click in the Viewport or Scene panel to create an entity, camera, terrain, lights, particles, fog or sky.
- Drag model files (`.glb`, `.gltf`, `.obj`, `.fbx`) and their textures from your file manager onto the **Files** panel, then drag a model into the Viewport.
- Move, rotate and scale with **W**, **E**, **R**.
- Ctrl+Z undoes, Ctrl+S saves.

More in the [[Editor Guide]].

## 3. Add a script

1. Select an entity, click **Add component > Script**, and pick `assets/scripts/spin.lua`.
2. Press F5. It turns.
3. Right-click in Files > **New script** to make your own. Right-click it > **Edit script** opens the built-in code editor.

More in [[Lua Scripting]].

## 4. Export

**File > Export game** writes a standalone game into your project's export folder. See [[Exporting Games]].
