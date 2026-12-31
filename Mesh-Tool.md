# Mesh Tool

The mesh tool builds and edits level geometry inside the editor: blockouts, rooms, stairs, arches and simple props. It can also combine meshes with booleans, sculpt and paint them, place UVs by hand, and scripts can make meshes too. It is a built-in [[add-on|Add-ons]] and is on by default.

## Meshes in a scene

An editable mesh is an `.emesh` file (JSON, in `assets/meshes/`). An entity uses it with the **EditMeshRef** component, which names the file and can add a **Box** or **Mesh** collider. The engine turns the mesh into a model when the scene loads, in the editor and in exported games, so nothing extra needs to be baked by hand.

## Making a mesh

Right-click in the 3D view, or use **Create** or **Tools**, and pick a shape: Cube, Plane, Cylinder, Cone, Sphere, Torus, Stairs, Arch or Prism. The **Mesh Tool** panel's **New shape** section lets you set the size, segments, steps and collider first. Every shape stands on the ground at the point you clicked.

**Draw mesh shape** (in the same menus, or **Draw shape** in the panel) makes a shape from an outline: click points on the ground (Ctrl snaps to the snap step), then click the first point again or press **Enter**. The outline is raised to the panel's **Height**; a height of 0 makes one flat face. Backspace takes back the last point, Esc cancels.

## Editing

Select an entity with an EditMeshRef and press **Edit mesh** in the inspector, or use **Tools > Mesh tool**. Then:

| Key | Does |
|---|---|
| 1 / 2 / 3 | Vertex / Edge / Face mode |
| 4 | Sculpt mode |
| Esc | Back to object mode |
| Click, Shift+click | Select, add to the selection |
| Drag on empty space | Box select |
| W / E / R | Move / rotate / scale handles (Ctrl snaps) |
| Ctrl+E | Extrude faces or edges |
| Ctrl+I | Inset faces |
| Ctrl+B | Bevel edges |
| Ctrl+A | Select all |
| Del | Delete the selection |
| K | Cut tool: click points on edges; each joins the last across a face (Ctrl snaps along the edge; K or Esc ends) |

The panel also has subdivide, connect, weld, bridge, flip, detach, material slot and smooth settings, and amounts for extrude, inset and bevel.

## Surfaces

In face mode the panel sets, for the selected faces:
- **Material slot**: each slot becomes its own part of the model. Give each slot a material by selecting the `.emesh` file in **Files**.
- **Smooth group**: faces in the same group share smoothed normals; Flat gives hard edges.
- **Colour**: baked into the mesh's vertex colours, which tint the material. New faces made by extrude or inset keep their face's colour.

In vertex mode, **Vertex colour > Paint** gives the selected vertices their own colour, which blends across the faces around them. It multiplies with the face colour. **Clear all** takes every vertex colour off again.
- **UVs**: textures are projected along each face's main axis at 1 unit a metre. Scale, offset and rotation change that per face; **From face** copies a face's settings into the panel. For UVs placed by hand, open the UV Editor (below). Every edit can be undone, and the view shows it straight away. **Ctrl+S** saves the scene and the meshes.

## OBJ

**Export OBJ** writes a `.obj` next to the `.emesh`, with one material slot per `usemtl`. **Import OBJ** reads one into the mesh being edited. **Make editable** turns an entity's model into an `.emesh`. An `.obj` keeps its polygons and material slots; any other model (glTF, FBX and so on) is rebuilt from its triangles, with flat pairs joined back into quads, and its UVs are projected again.

## Booleans

Booleans combine two meshes into one. Select the mesh to keep, then Ctrl+click a second mesh entity in **Scene**. The **Booleans** section of the Mesh Tool panel (in object mode) then offers:
- **Union**: both solids as one.
- **Subtract**: the second one cut out of the first.
- **Intersect**: only where they overlap.

The result replaces the first mesh, placed as both entities stand, so you can move, turn and scale them first. The second entity then stops drawing its mesh: its Model, EditMeshRef and Collider come off, and you can delete it or keep it. Tick **Keep drawing the other mesh** to leave it as it is. The whole operation is one undo step.

Each face keeps its material slot, smoothing, UVs and colour, and pieces of one face are joined back together where they can be. The result is closed and its faces share their vertices, so it can be edited, sculpted and used as a mesh collider. Both meshes should be closed solids (every shape is).

## Sculpting and painting

Press **4** over the view, or **Sculpt** in the panel, to sculpt the selected mesh with a round brush. Hold the left button on the surface:

| Brush | Does |
|---|---|
| Raise / Lower | Pushes vertices out or in along their normals |
| Smooth | Evens out bumps |
| Flatten | Pulls vertices onto the plane under the brush |
| Pinch | Draws vertices toward the middle of the brush |
| Paint | Paints vertex colours with the brush colour |

**Ctrl** swaps Raise and Lower while held, **Shift** smooths, and **[** and **]** make the brush smaller or bigger. **Radius** is in metres, **Strength** sets how fast it works, and **Hardness** sets how much of the brush works at full strength before it fades out at the edge. The brush moves vertices that are already there, so for finer detail press **Subdivide all** first (or subdivide some faces in face mode). Each stroke is one undo step.

## UV Editor

The **UV Editor** panel (**Tools > UV editor**, or the button in the panel's UV section) shows the UVs of the selected faces, or of every face when none are selected, on a checker square from 0 to 1.

- Click a corner to select it, Shift+click to add or take off, and drag on empty space to box-select. Corners that share a vertex and a UV are picked together, so seams stay joined.
- Drag selected corners to move them (Ctrl moves in steps of 1/32). Right-drag pans and the wheel zooms.
- **Planar** projects all the faces along their average direction, **Box** projects each face along its main axis, and both then fit the result into 0..1. **Fit 0..1** scales and moves the UVs into the square.
- **Turn**, **Flip U**, **Flip V** and **Scale** work on the selected corners, or on all the shown faces when no corner is selected.
- **Reset** sends the faces back to the projected UVs.

A face whose UVs are moved here keeps its own UVs from then on (they are saved in the `.emesh`), and the projection settings no longer change it until you press Reset. Every change is one undo step.

## Meshes from Lua

Scripts can build and change meshes with the `Mesh` table, save them as `.emesh` files and show them on entities. Vertex and face numbers count from 1.

```lua
-- an arch with a hole through it, made when the game starts
local wall = Mesh.Shape("Cube", { 4, 3, 0.5 })
local hole = Mesh.Shape("Cylinder", { Radius = 0.8, Height = 2 }):Rotate(vector3(1, 0, 0), 90)
local arch = wall:Subtract(hole, vector3(0, 1.2, -1))
arch:SetColor(nil, color(180, 170, 150, 255))
arch:Show(world:spawn("Arch"))          -- the entity draws it
arch:Save("assets/meshes/arch.emesh")   -- or keep it as a file
```

| Function | Does |
|---|---|
| `Mesh.New()`, `Mesh.Shape(name [, params])`, `Mesh.Shapes()` | An empty mesh; a built-in shape (params by position or by name, as in the panel); the shape names |
| `Mesh.FromOutline(points, height)`, `Mesh.Load(path)` | A solid raised from a ground outline of `vector2(x, z)` points; a `.emesh` file (nil and a message if it cannot be read) |
| `m:AddVertex(v)`, `m:Vertex(i)`, `m:SetVertex(i, v)`, `m:VertexCount()` | Vertices |
| `m:AddFace({i, j, k, ...})`, `m:Face(f)`, `m:FaceNormal(f)`, `m:FaceCenter(f)`, `m:FaceCount()`, `m:Bounds()` | Faces (counter-clockwise seen from the front) and the bounding box |
| `m:Extrude(faces, d)`, `m:Inset(faces, d)`, `m:Subdivide(faces)`, `m:Flip(faces)`, `m:Detach(faces)`, `m:DeleteFaces(faces)`, `m:Bevel({{a, b}, ...}, d)`, `m:Weld(d)` | The editor's operations. `faces` is one face number, a table of them, or nil for all faces |
| `m:Move(v)`, `m:Scale(s)`, `m:Rotate(axis, degrees)` | Change every vertex; each returns the mesh, so calls can be chained |
| `m:Union(other [, offset])`, `m:Subtract(...)`, `m:Intersect(...)` | Booleans: a new mesh; `other` moved by `offset` first |
| `m:Append(other [, offset])`, `m:Copy()` | Adds another mesh's faces; a copy |
| `m:SetColor(faces, c)`, `m:SetMaterial(faces, slot)`, `m:SetSmooth(faces [, group])`, `m:SetVertexColor(i, c)`, `m:VertexColor(i)` | Surfaces |
| `m:Unwrap(faces, "planar" or "box")`, `m:UV(f, corner)`, `m:SetUV(f, corner, uv)` | UVs |
| `m:Brush{mode, center, normal, radius, strength, hardness, color}` | One dab of a sculpt brush (`"raise"`, `"lower"`, `"smooth"`, `"flatten"`, `"pinch"`, `"paint"`); returns the vertices it changed |
| `m:Raycast(ray)` | The first face hit, the distance and the point, or nil |
| `m:Show(entity)` | The entity draws the mesh as it is now (call it again after more changes) |
| `m:Save(path)` | Writes an `.emesh` inside the project |

A shown mesh lives in memory while the game runs and is not saved with the scene. To keep one, save it and point an EditMeshRef at the file.
