# Plugins

Features that suit one kind of game are plugins, so the core engine stays general-purpose. A project switches them on or off in `project.json`:

```json
{ "plugins": ["strategy", "inventory"] }
```

| Plugin | What it holds |
|---|---|
| `strategy` | Selection, Orders and Placement scripts; the overhead camera, fog of war and minimap each frame |
| `tile-grid` | The Grid and Pieces scripts: tile levels, generated rooms and corridors |
| `inventory` | Inventory, Dialogue and Shop rules, and the Widgets screens for them |

- A project with **no** `plugins` setting (every project made before plugins) has all of them on and runs exactly as before.
- A plugin that is off loads none of its script libraries and does no per-frame work. Its component types stay registered, so scenes and saved games that hold their data still load.
- **Exporting** an older project writes into the exported copy the list of the plugins its scenes and scripts use (found by looking for the plugin's names), so the exported game loads nothing else. A project that lists its plugins is exported as listed.
- A plugin lists the ones it needs; turning it on turns those on.

C API: `engine/plugin.h` (`Plugin_Enabled`, `Plugin_Set`, `Plugin_Detect`).
