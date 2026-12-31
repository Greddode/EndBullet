# UI Themes and Widgets

This page covers what sits on top of the basics in [[Game UI]]: themes, nine-patch pictures, the scrolling and picking widgets, keyboard and gamepad navigation, tweens, rich text and translations.

## Themes

A theme is a `.theme` file that says how every widget looks. Make one with **right-click in Files, New UI theme** (it goes in `assets/ui/`), click it to edit it in the Inspector (changes are saved as you make them), then drop it on a Canvas's **Theme** field. Every widget under that canvas takes its colours, boxes and font from the theme. Change the file and the whole UI changes, in the editor and in a running game.

A theme holds:

- the font, a text size, and four colours: text, dim text, selected text and accent (ticks, focus ring);
- a **style** for each part: panel, popup, button (normal, hover, pressed, disabled), field (text boxes, dropdowns, lists) and focused field, check box, slider track, fill and grab, progress back and fill, list row hover and selected, tab and active tab, scroll bar track and grab, and the focus ring.

A style is either a flat box (fill, border, border width, corner radius) or a **nine-patch picture**: set `texture` to a picture and give the four `patch_*` sizes, the width of the corners in the picture in pixels. The corners keep their shape (scaled with the UI), the edges and the middle stretch.

A canvas with no theme works as before: each widget uses its own colour fields. The list, dropdown, tabs and scroll widgets have no colour fields, so they use the built-in dark theme when the canvas names none.

### Keeping a widget's own look

Add a **Style** component to a widget to keep parts of its own look under a theme: `own_colors`, `own_font`, `own_boxes` (radius, border and pictures). A Label left at plain white takes the theme's text colour; any other label colour is kept.

## Nine-patch images

An Image with stretch **Nine-patch** draws its picture this way: set `patch_left`, `patch_top`, `patch_right` and `patch_bottom` to the corner sizes in pixels. Use it for frames, speech bubbles and buttons that must resize.

## ScrollBox

A ScrollBox shows part of a bigger child. Put one child under it (usually a Column) and give it the width you want; the ScrollBox makes the room it needs and adds scroll bars when the child is taller (`vertical`) or wider (`horizontal`) than the box. The wheel scrolls it (Shift and wheel scrolls sideways), and the bar can be dragged. `scroll_x` and `scroll_y` are how far it is scrolled.

## ListBox

One line per item in `items`; `selected` is the picked line from 0 (-1: none). Clicking or the up and down keys pick; `on_selected(self, index)` is called. Enter on a focused list calls `on_pressed(self)`.

## Dropdown

A closed box that opens a list of `items`; `selected`, `placeholder`, `max_rows` (longer lists scroll). `on_selected(self, index)`. `UI.open(e)` opens it from a script.

## Tabs

`titles` has one line per tab and the children of the Tabs element are the pages, in the same order. Only the page at `current` is shown and takes the mouse. Pages are anchored inside the area under the tab bar. `on_selected(self, index)`.

## Keyboard and gamepad navigation

Turn on **navigate** on a Canvas. The arrow keys, the gamepad d-pad and Tab (Shift+Tab: back; Tab works while the cursor is free) move the focus between its widgets, Enter, Space or the gamepad A presses it, Escape or B closes a dropdown. A ring shows the focused widget (the theme's `focus` style). The arrows go to the nearest widget in that direction; give a widget a **Focus** component to name where each arrow goes, or to `skip` it. A slider takes left and right, a list takes up and down, tabs take left and right, an open dropdown takes up and down. Mouse clicks move the focus too. `on_focus_entered(self)` and `on_focus_exited(self)` are events; `UI.navigation_focus(e)` moves it from a script.

## Tweens

A **Tween** component moves one number over time: `property` is `Component.field` (for example `Control.offset_left`, `Control.modulate.a`, `Transform.position.y`), `from` (or from the current value), `to`, `duration`, `delay`, an easing (linear, quad, cubic, sine, back, bounce, elastic) and once, loop or ping-pong. Leave `target` empty to move the entity it is on.

From Lua:

```lua
-- fade a panel in, slide it down 40 units, call a function when it ends
local panel = UI.find("Menu")
world:get(panel, "Control").modulate.a = 0
UI.tween(panel, "Control.modulate.a", 255, 0.4)
UI.tween(panel, "Control.offset_top", 40, 0.4, "out_back")
UI.connect(panel, "tween_finished", function(e) print("done") end)
```

`UI.tween(e, property, to, seconds [, ease [, delay]])` starts from the current value, replaces a tween already moving that property, and removes itself when it ends. Ease names are `linear`, `in_quad`, `out_quad`, `in_out_quad`, `in_cubic`, `out_cubic`, `in_out_cubic`, `in_sine`, `out_sine`, `in_out_sine`, `out_back`, `out_bounce`, `out_elastic`. `UI.stop_tweens(e)` stops them where they are.

## Rich text

Turn on **rich** on a Label to use tags in its text:

| Tag | Effect |
|---|---|
| `[b]...[/b]` | bold |
| `[u]...[/u]` | underline |
| `[s]...[/s]` | strike-through |
| `[color=#ff8040]...[/color]` | colour (`#rgb`, `#rrggbb`, `#rrggbbaa`, or red, green, blue, yellow, white, black, gray, orange) |
| `[size=1.5]...[/size]` | text 1.5 times the label's size |
| `[img=assets/ui/coin.png]` | a picture, as tall as the text (`[img=path,2]`: twice as tall) |
| `[[` | a plain `[` |

Wrapping, alignment and the shadow option work as for a plain label.

## Translations

A string table is a `.csv`: the first column is the key, the other columns are languages named in the first row. Make one with **New string table** in Files.

```
key,en,fr
menu.play,Play,Jouer
menu.quit,"Quit, now",Quitter
```

Quote a cell to put a comma in it; `\n` is a new line. Set the **Strings** field of a Canvas to the file. Add a **Localize** component to a Label, Button, CheckBox or TextBox and type the key: its text becomes the string in the current language, and follows when the language changes. A language with no text for a key uses the first language that has it; a missing key shows the key.

```lua
UI.set_language("fr")     -- returns false if no column has that name
print(UI.language())      -- fr
print(UI.translate("menu.quit")) -- Quitter
UI.load_strings("assets/ui/more.csv")   -- adds a second table
```

## Editor tools

In the UI workspace:

- Drag the green **anchor pins** on the selected element to move its anchors (the element stays where it is). They snap to quarters; hold Shift for any value.
- Moving or resizing **snaps to the parent and to the other elements** next to it (edges and centres), with pink guide lines; hold Alt to turn that off. Shift while dragging a corner keeps the shape.
- **Align** has align left, centres, right, top, bottom, distribute horizontally or vertically (three or more) and same width or height as the first selected. With one element selected it aligns to the parent.
- **Add** has ScrollBox, ListBox, Dropdown and Tabs.
