# Visual Scripting

Visual scripts are node graphs saved as `.vcode` files. They are another way to write the same entity scripts as Lua: the engine compiles a graph to Lua when the script loads, so there is one runtime, one set of errors, hot reload and every engine function.

## Making and using one

- Files panel: right-click, **New visual script** (or **New script** / **New animation** buttons in the Graph panel). It opens in the **Graph** panel, a tab beside the Viewport.
- Give it to an entity like any script: on the **Script** component, pick the `.vcode` file. The picker lists `.lua` and `.vcode` files together.
- In Play mode a graph runs, reloads when you save it, and reports errors in the Log. An error in a graph names `file.vcode:line:`; **Go to the error** (and clicking the line) selects the node that wrote that line.
- **Write Lua** in the Graph panel writes `Name.lua` next to the graph: a readable copy, or a way out of the graph into text.

## The canvas

| Do | How |
|---|---|
| Add a node | right-click empty canvas, type to search, click |
| Move nodes | drag; shift-click adds to the selection; shift-drag on empty space boxes |
| Link | drag from a pin to a matching pin; drag an input pin away to move its link |
| Pan | drag empty space or use the wheel |
| Zoom | Ctrl+wheel (about the mouse), or the **-**, **+** and **Fit** buttons above the canvas; the percentage button resets to 100% |
| Breakpoint | click the dot at a node's left edge, press `F9` on the selected nodes, or right-click a node: Set breakpoint |
| Remove | select, `Delete` (a link: click it first) |
| Node menu | right-click a node: Delete, Set breakpoint, Disconnect all, Duplicate |
| Edit properties | select a node: its properties and the values of unconnected inputs appear in the side column |

Every edit is one undo step in the normal Undo/Redo (Ctrl+Z). Save with the Graph panel's **Save** or Ctrl+S (saves the project and open graphs).

## Pins

A white triangle is **flow** (what runs next); a circle is a **value**. Colours: green number, red bool, pink text, cyan entity, yellow vector, grey any value. Flow links to flow and values to values. A flow output has one link; a value output can feed many inputs; an input takes one link. A value input with nothing linked uses the value typed in the side column (or its default).

## Nodes

- **Events** (where flow starts): Start, Update (gives `dt`), Stop, and **Method**, which is any function the engine calls on a script: `on_pressed`, `on_toggled`, `on_collision`... Name it in the side column (`other` is the argument).
- **Flow**: Branch, Sequence, For (index), While, **For each entity with** (a component name), **Wait** (seconds; the flow resumes later, other events keep running).
- **Variables**: add them in the side column; **Get/Set variable** nodes read and write `self.v.name` (per entity). Add menu also lists "Get x / Set x" for your variables.
- **Values, Math, Logic, Vector**: constants, key codes, add/multiply/lerp/clamp, random, comparisons, and/or/not, join text, make/split vectors.
- **Entity**: Get/Set field of a component (`component` and `field`, e.g. `Transform` / `position.y`), has/add/remove component, create/destroy entity, get/set position.
- **One node for every engine function** marked for Lua (`Input.KeyDown`, `Terrain.HeightAt`, `Audio.Play`, `AnimationGraph.SetFloat` ...), grouped by module in the add menu. Each takes the function's arguments and gives its results.
- **Call Lua function**: any Lua function by name (`Events.emit`, `Inventory.add`, your own globals), up to four arguments.

Wait example: Start, Wait 2 s, Set field. The For/While loops and the instruction limit apply as in Lua (an endless While stops with an error).

## Running nodes and breakpoints

While the game plays, a node glows green for a moment each time it runs. A **breakpoint** (a red dot on the node) pauses Play when that node runs: the node gets an orange frame, its inputs show the values they had (in orange), and the side column lists them with the script's variables, plus **Resume** and **Step** (the same as F6 and F7). With the breakpoint still set, Resume stops again the next time the node runs; clear it (click the dot) to let the game go on.

Notes: Play pauses after the frame in which the node ran, because a graph runs as Lua and cannot stop in the middle of a frame, so the rest of that frame has already happened; the values shown are those at the moment the node was reached. Breakpoints are kept while the editor runs, not saved with the graph. They work only in the editor; exported games carry no breakpoint code.

At small zoom the text is hidden (text keeps one size): below 60% the nodes show only their shape and pins, below 40% not even the title.

The **Third Person** template has a small sample, `assets/scripts/bob.vcode`: the Bobbing Marker entity moves up and down with a graph. Open it in the Graph panel and set a breakpoint on **Set field** to see the values.

## Limits

- Variables are per entity but not set per entity in the inspector yet.
- A node type unknown to this version (graph from a newer one) is shown as `? type` and stops compiling with a message.
- Breakpoints do not stop the frame midway (see above) and are not saved.
