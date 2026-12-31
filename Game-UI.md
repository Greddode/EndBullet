# Game UI

Menus, a HUD, health bars and text are made of **UI elements**. They are ordinary entities in your scene, so they show in the Scene panel, the Inspector edits them, undo works on them, and they are saved with the scene.

## The UI workspace

Press **UI** at the top (or Ctrl+F4). It shows the game's screen, and the Scene panel and Inspector still work.

- **Add** makes an element under the selected one. The first one also makes a **Canvas** named `UI` to hold them.
- Click to select, drag to move, drag the white handles to resize. Arrow keys nudge (Shift: 10). **Snap** keeps elements on a grid. The mouse wheel zooms, middle drag pans, **Fit** shows the whole screen.
- **Anchors** decide what an element sticks to when the window changes size or shape: Top left, Bottom right, Center, Top wide (stretches across) and so on. The green marks show them. Try other screen sizes in the size menu.
- A Canvas is designed at 1280 x 720 and scales with the window.
- In a Label, type `\n` for a new line.

## Elements

| Element | Use |
|---|---|
| Label | Text |
| Button | A clickable button with text |
| TextBox | Typed input |
| Image | A picture from the project |
| Panel | A background box |
| CheckBox | On or off |
| Slider | A number in a range |
| ProgressBar | A bar, such as health |
| Column, Row, Grid | Line up their children |
| Center, Margin | Centre or pad one child |

Every element has a **Control** component with its anchors, offsets, minimum size, visibility, clipping, colour tint and how it treats the mouse (Stop, Pass, Ignore). UI entities have no Transform.

## From Lua

Find elements by name or by a path from the root, and change them like any component:

```lua
local score = UI.find("UI/Score")
UI.set_text(score, "Score: " .. 12)
world:get(UI.find("HUD/Health"), "ProgressBar").value = 0.5
UI.hide(UI.find("UI/Menu"))
```

| Call | Does |
|---|---|
| `UI.find(path)` | An element by name or path (`"HUD/Score"`), or nil |
| `UI.text(e)` / `UI.set_text(e, s)` | Text of a Label, Button, TextBox or CheckBox |
| `UI.show(e [, on])` / `UI.hide(e)` / `UI.visible(e)` | Visibility |
| `UI.rect(e)` | `{x, y, w, h}` in canvas units |
| `UI.focus(e)` / `UI.focused()` | The TextBox with the keyboard |
| `UI.wants_mouse()` / `UI.wants_keyboard()` | The UI took the mouse, or is being typed in |
| `UI.pressed(e)` | The Button was pressed this frame |
| `UI.create(kind, name [, parent])` | Make an element from code |
| `UI.connect(e, event, fn)` | Call `fn(e [, value])` on an event |

Events: `pressed`, `toggled` (value: on or off), `text_changed` and `text_submitted` (the text), `value_changed` (the number), `mouse_entered`, `mouse_exited`, `selected` (the index picked in a ListBox, Dropdown or Tabs), `tween_finished`, `focus_entered`, `focus_exited`. A script on the element itself gets them as `on_pressed(self)`, `on_toggled(self, on)`, `on_text_submitted(self, text)` and so on.

```lua
function Hud.start(self)
    UI.connect(UI.find("UI/Start"), "pressed", function()
        UI.hide(UI.find("UI/Menu"))
    end)
end
```

While a TextBox is typed in, `Input.Key*` see no keys, so walking does not move you. Over a button, `Input.Mouse*` see no clicks.

## Games that lock the mouse

A third-person or first-person game calls `Input.SetMouseLocked(true)` to hide the cursor and read `Input.MouseDelta`. Release it with `Input.SetMouseLocked(false)` when a menu opens. The Third Person template locks on start, frees on Tab and re-locks on a click. `Input.MouseLocked()` asks.

## Ready-made widgets

For inventories, dialogue boxes and shops, the [[Gameplay Systems]] page lists `Widgets`, which builds these elements for you. They add drag and drop, scrolling lists, typed-out text, icons and tooltips that follow the mouse.

Fonts and pictures are files in the project: drag one from Files onto a field.

## Themes, scrolling lists, tabs, navigation, tweens, rich text and translations

See [[UI Themes and Widgets]].
