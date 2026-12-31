# Add-ons

Add-ons add tools, panels, menu items, actions and component types to the editor. Open **Add-ons** from the panel list to see every add-on and turn each one on or off. The choice is saved in the project.

## Built-in add-ons

Built-in add-ons ship with the editor and are **on** by default. The first one is the [[Mesh Tool|Mesh-Tool]]. Turning one off removes its panels and menu items and stops its shortcuts.

## Allowing add-ons to run

Add-ons that are not built in (native or Lua) run code of their own, so the editor asks first. Turning one on shows **Allow add-on to run**: its name, id, where it is, a hash and the list of its files. **Allow** remembers your answer for you (in `addon_trust.cfg` next to `editor.cfg`), not for the project, so a project cannot allow itself. The question comes back whenever any file of the add-on changes, and when a project asks for an add-on you have not allowed. **Don't allow** leaves it off.

## Lua add-ons

A Lua add-on is a folder with an `addon.json` that names a script instead of a library, and needs no compiler:

```
<project>/addons/<name>/addon.json
<project>/addons/<name>/main.lua
```

```json
{ "id": "hello_lua", "name": "Hello (Lua)", "version": "1.0", "script": "main.lua" }
```

The script runs once when the add-on is turned on. It gets a global `editor` table:

| Call | What it does |
|---|---|
| `editor.log(text [, level])` | Writes to the Log (0 info, 1 warning, 2 error). |
| `editor.add_action{ id, label, run [, enabled] }` | An action; its id is prefixed with the add-on's id. Rebind it in `shortcuts.cfg`. |
| `editor.add_menu_item(menu, label, action_id)` | An item in the **Tools** menu or the viewport's **Create** menu. |
| `editor.add_panel(id, title, function(ui) ... end)` | A panel (a tab beside Add-ons). The function runs every frame it is visible. |
| `editor.on(event, fn)` | `"project_opened"`, `"project_closed"`, `"save"` or `"frame"` (receives the time step). |
| `editor.project_path(rel)`, `read_file`, `write_file`, `file_exists`, `list_files` | Files inside the open project (never its `addons` folder). |
| `editor.create_entity(name [, parent, x, y, z])` | Creates an entity as one undo step and returns its id. |
| `editor.selection()`, `editor.select(id)`, `editor.mark_dirty()`, `editor.playing()`, `editor.has_project()` | The selection and project state. |

Panels draw with `ui.label(text)`, `ui.button(text)` (true when clicked), `ui.checkbox(text, on)`, `ui.slider(text, value, min, max)`, `ui.input(id, text)` and `ui.separator()`. Each returns the new value, so keep your own state in Lua variables.

`require("name")` loads `name.lua` from the add-on's own folder. The script runs in a sandbox: no `io`, `package`, `debug` or most of `os`, no bytecode, 32 MB of memory, and a limit on how long one call may run. An error is logged with the add-on's id; a menu action, panel or event handler that fails is switched off until you turn the add-on off and on again, and the rest keeps working. The example is `editor/addons/example/hello_lua/`.

## Packaging and installing

Pack an add-on folder (it needs an `addon.json`) into one `.ebaddon` file to share:

- In the Add-ons panel, press **Package** under an add-on: it writes `<project>/<id>.ebaddon`.
- Or from a terminal: `ebeditor --pack-addon <folder> [file.ebaddon]`.

To install one, type its path under **Install a package** in the Add-ons panel and press **Install**. It is unpacked to `<project>/addons/<id>/` and listed, off. Installing again replaces the add-on (and asks to be allowed again, since its files changed). Packages cannot write outside their own folder: paths with `..`, absolute paths and backslashes are refused.

## Native add-ons (third party)

A native add-on is a compiled library (`.so` on Linux, `.dll` on Windows) in its own folder under the project:

```
<project>/addons/<name>/addon.json
<project>/addons/<name>/<library>.so   (or .dll)
```

`addon.json`:

```json
{ "id": "hello", "name": "Hello", "version": "1.0", "description": "Says hello.", "library": "hello_addon" }
```

Native add-ons are **off** until you tick them in the Add-ons panel and allow them (above), because they run code with your user's rights. Only allow add-ons you trust. The `id` must match the id the library reports, and the library must be built for the same add-on API version as the editor.

## Writing one

Include `editor/addons/addon_api.h` and export one function:

```c
#include "addons/addon_api.h"

static void init(const EditorAPI *api) {
    api->add_action(&my_action);
    api->add_menu_item("Tools", "Say hello", "hello.say");
}

EB_ADDON_EXPORT const AddonInfo *EndBullet_Addon(void) {
    static AddonInfo info = { .id = "hello", .name = "Hello", .version = "1.0",
                              .api_version = EB_ADDON_API_VERSION, .init = init };
    return &info;
}
```

The `EditorAPI` gives you:
- **The scene**: the world, the selection, creating entities, adding and removing components.
- **Undo**: `command_run` / `command_record` for your own commands, `begin` / `end` to group changes into one undo step, and `record_values` for a change to component fields.
- **Registrations**: actions (rebindable in `shortcuts.cfg`), panels, menu items, viewport tools, component types, inspector field and component drawers, and model loaders for new file formats.
- **The view**: the camera, the mouse ray, focusing on a point, and placing a point on the ground.

Hooks in `AddonInfo` are called when a project opens or closes, on save, every frame, and when the 3D view draws. The example add-on is `editor/addons/example/hello_addon.c`; build it with the `hello_addon` target and copy the library into `<project>/addons/hello/` next to an `addon.json`.

