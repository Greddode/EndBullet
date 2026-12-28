# Big-data UI: DataTable, NodeView, LineChart

Three UI elements for more data than entities or text lines can hold. They draw only what is on screen, and the data stays in the game.
Add them in the UI workspace (Add > DataTable, NodeView, LineChart) or with `UI.create("DataTable")`.

## DataTable

A table (or, with `header_height` 0 and one column, a list) of any number of rows. It keeps no rows: it asks for the ones showing.

- **columns**: one per line, `Title:width` (width in UI units).
- Tell it how many rows there are: `UI.set_row_count(table, 10000)`.
- Give it the rows on screen. Either fill a window of rows, `UI.set_cells(table, first, { {"Ann", 34}, {"Bo", 29} })` (rows from `first`, 0-based, up to 512 at a time), or in C set a function
  with `Gui_SetTableProvider(world, table, fn, user)` that is called for every visible cell.
- When it shows rows you have not given, the table's script gets `on_view(self, first)`; `UI.view(table)` returns the first row and how many are showing. Give those rows with `UI.set_cells`.
- A click on a title (when `sortable`) sets `sort_column` / `sort_descending` and sends `on_sort(self, column)`. You sort your own data, then give the rows again. `UI.sort(table)` returns the column and direction.
- Rows are picked with the mouse or up / down; `on_selected(self, row)`. `UI.selected(table)` and `UI.select(table, row)` work as for a ListBox.

```lua
function on_view(self, first)
  local _, n = UI.view(self)
  local rows = {}
  for i = first, first + n - 1 do rows[#rows + 1] = { people[order[i + 1]].name, people[order[i + 1]].age } end
  UI.set_cells(self, first, rows)
end
function on_sort(self, column)
  -- sort `order` by that column; the table then asks for its rows again with on_view
end
```

## NodeView

Boxes joined by curved lines, for research trees, family trees and dependency graphs. Drag empty space to pan, turn the wheel to zoom (`min_zoom`, `max_zoom`), click a box to pick it.

```lua
UI.set_nodes(view,
  { { id = 1, x = 0,   y = 0, w = 160, h = 48, text = "Fire" },
    { id = 2, x = 220, y = 0, text = "Forge", color = { 120, 60, 40 } } },
  { { from = 1, to = 2 } })
UI.frame_nodes(view)       -- pan and zoom to show every node
```

`on_selected(self, id)` comes when a node is picked (`UI.selected(view)` is its id, -1 for none). Positions and sizes are in graph units; `pan_x`, `pan_y` and `zoom` are fields you can set.
Only boxes and lines inside the view are drawn. In C: `Gui_SetNodes`.

## LineChart

Up to eight lines of numbers: `UI.set_series(chart, 1, values, "Gold", {240, 210, 90})` (values are numbers; a gap is a non-number, such as `0/0`). A series can have a million points; one with more points than the chart has pixels is drawn as the lowest and highest value of each pixel column, so nothing is skipped.
With `auto_range` the vertical range follows the data; otherwise it is `min_y` to `max_y`. In C: `Gui_SetChartSeries`.

## Cost

`bench_ui` (a Release build, needs a display) shows a 10,000-row table scrolling fast, 400 nodes and a 100,000-point chart: the table costs about 0.6 ms of CPU a frame (measured in a Release build on a laptop).
