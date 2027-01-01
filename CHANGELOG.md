# Changelog

All notable changes to EndBullet. The version is set once, in the top `CMakeLists.txt`.
Entries are grouped by what you can see: the editor, the game's Lua API, and the engine.

## After 0.5 (unreleased)

- **Visual scripting: functions, macros and custom events.** A graph can define its own **Function** (parameters, returned values, **Return**), **Macro** (several flow exits, written out where it is used) and **Custom event** (with parameters; other scripts can call it like an engine event). Their pins come from a `name:kind` list in the node's properties; calls follow a rename. Functions also have local variables, custom events can be bound to named dispatchers and called together, and pin lists are edited as rows in the side column. Existing `.vcode` graphs work unchanged.
- **Visual scripting: arrays, maps and structs.** New pin kinds and a **Collections** group of nodes (add, get, set, insert, remove, sort, find, for each, map lookups, make/break struct); variables can be arrays, maps or structs.
- **Visual scripting: easier to read and build.** Comment boxes (drag the title to move what is inside), reroute points on wires, copy/cut/paste/duplicate of node groups with the wires among them (`Ctrl+C/X/V/D`, as text on the clipboard), and dropping a wire on empty canvas opens a menu of only the nodes that fit, already joined. Nodes that cannot work (a call of something that is gone, a wire to a pin that is gone) are marked red with the reason, listed in the panel and named in the Log when Play starts. See the wiki page Visual Scripting.
- **The platform layer has its own name.** `engine/rlcompat` is now `engine/platform` and its CMake target `eb_platform` (header `eb_platform.h`); the docs no longer describe it as a Raylib layer. Nothing breaks: `#include <raylib.h>`, the `raylib` CMake target and every function name still work, and `rlcompat.h` forwards to the new header. Credit and the zlib licence for the raylib-derived code stay in `engine/platform/`.
- **Plugin Store.** Edit > Plugin Store opens a window of its own where plugins are installed, updated and removed. JavaScript, Python and the engine's source for C game code are no longer in the main download (about 5 MB less): install them from the store when a project needs them. Packages are checked against their SHA-256 and work offline once installed. See `docs/plugin-store.md`.
- **A second example add-on and an easier build for native add-ons.** `editor/addons/example/row_tool.c` shows a panel drawn with the editor's UI library, an action and a viewport tool; `eb_add_addon(name source...)` in `editor/CMakeLists.txt` builds an add-on library with the right headers and links. The wiki has a step-by-step guide to making an add-on.
- **Fixed:** with no plugins folder yet, the editor logged "Directory cannot be opened" every frame.
- **Plugins.** Features for one kind of game (strategy tools, the tile grid, inventory/dialogue/shop) can be switched off per project with a `"plugins"` list in `project.json`. A project without the list has them all on, so older projects run as before; exporting one lists the plugins it uses. See `docs/plugins.md`.
- **Change stamps in the ECS.** Every component remembers when it was added and when it was last written. A system asks for only what is new since it last looked (`World_ChangeScan`, `World_QueryChanged`, `World_QueryAdded`) instead of checking everything. Writes through Lua component views and the editor's inspector and undo are stamped by themselves. See `docs/change-tracking.md`.
- **Component events.** `World_Observe` calls a function when a component is added, is about to be removed (also when its entity is destroyed) or is announced as written (`World_Modified`).
- **Shared scratch images for post effects.** Depth of field, motion blur, occlusion, sun rays and mist now take their working images from one small pool, sharing images of the same size and format, and give them back once an effect has been off for about 90 frames. `PostFx_ScratchBytes()` says how much they hold.
- **Command palette.** Ctrl+K opens a search box over every editor action that can run right now; type a few letters of its name (they need not be next to each other), move with the arrow keys and press Enter. The shortcut is rebindable like any other (`editor.palette`).
- **Groups.** A `Groups` component holds names an entity belongs to (`enemy flying`); scripts and C find, count and walk the members with `Groups.Has/Add/Remove/Count/Nth`, so a game needs no lists of its own. See `docs/groups.md`.
- **Colliders and navigation while playing.** View > Show colliders while playing and Show navigation while playing draw the colliders and the baked navigation mesh over the game's picture. Not saved with the project; also found through the command palette.
- **Hook order.** `Hooks_Order("first", "second")` makes one system hook run before another (and `Hooks_OrderDraw` for draw hooks), so add-ons no longer depend on the order they were loaded in. See `docs/extension-points.md`.
- **More material looks.** `anisotropy` (brushed metal, hair), `sheen` (cloth, velvet, dust), `ior` (how reflective non-metals are), `absorption` (tinted glass) and `specular_aa` (calmer highlights on bumpy surfaces). Highlights from lamps also keep the light a rough surface loses between its bumps, so rough metal is a little brighter. See `docs/materials.md`.
- **Steadier physics.** Stacks stand still and boxes rest flat on each other, on ground of any fineness and on things narrower than they are. Contacts are remembered from step to step, bodies move in smaller steps, and boxes meet face to face instead of corner by corner. Things slide over the seams of a tiled floor without catching. Heavy things on light ones, and chains with a heavy end, hold much better.
- **Bodies fall asleep and wake as a group.** A pile that touches rests as one, and costs nothing until something touches it. Bodies asleep now wake when the still thing under them moves or goes away, and when the game puts them somewhere else. So do bodies on terrain or voxel ground that is dug, raised, cut open or undone under them.
- Bodies and characters no longer drop through voxel ground that has loaded but is still being worked out in the background.
- **Fast bodies stop at thin walls**, whatever their shape. They are swept along their way.
- **Big levels cost less physics time.** Still colliders are kept apart from moving ones, so spawning a body or opening a door no longer works through the whole level.
- A door or lift that a script moves pushes bodies along without them sinking in. (Give it a RigidBody with mass 0 and a velocity to also carry them sideways.)
- Balls and capsules resist rolling a little, so they come to rest.
- `bench_physics` measures all of this.

## 0.5 (unreleased)

- **Security fix: add-on packages.** In versions 0.3.0 to 0.4.4, installing or updating an add-on package (`.ebaddon`) that had been made with a harmful name could delete the project folder it was installed into. Add-on names that are folder names are now refused. If you use an affected version, install add-on packages only from people you trust until you update.

- **Hidden things are not drawn.** Models, Scatter copies and grass behind walls, houses and hills are left out, by themselves and without baking. See `docs/hidden-objects.md`.
- **Mirrored models look right.** A model scaled by a negative number was drawn inside out. Lighting is also right on models that are stretched unevenly and drawn many at once.
- **Sharp baked shadows.** `LightVolume` has a **Detail**: a bake now also works out the light on the surfaces themselves, every 5 cm unless you change it, so baked lamps throw sharp shadows and things sit on the ground. Models need no extra UVs. Bake again to get it; it takes longer. Bakes also know the realistic sky. See `docs/baked-lighting.md`.
- **A realistic sky with moving clouds.** `Sky` mode **Realistic**: the colours follow the sun, from blue noon to a red dusk and a night with stars. Clouds drift with the wind and throw shadows on the ground. Create > sky now makes one. See `docs/clouds-and-water.md`.
- **Better water.** Give a `Water` a **Clarity** (or use the new Create > water): waves, ripples, a bottom that fades with depth, foam at the shore, lines of sunlight on the ground, flowing rivers, and a view from below. `Water.WaveAt(x, z)` is the surface with its waves, for things that float. Water you already have looks the same.
- **Materials for a whole asset pack.** Right-click a folder > **Make materials from pictures**: `T_Wall_BC`, `T_Wall_N` and `T_Wall_ORM` become the material `Wall`, and models whose slots are called `M_Wall` get it. It works out which way normal maps point and which pictures have holes. See `docs/asset-packs.md`.
- **Compressed textures.** Pictures of materials are compressed for the graphics card and take a quarter of its memory (greyscale maps an eighth). It happens once for each picture, on other threads; the result is kept, and exported games come with it. Each picture can have a largest size, and the quality levels limit it for weaker cards.
- **Materials read more kinds of maps.** Normal maps with green down, smoothness instead of roughness, and four more orders for a packed map.
- **`.dds` pictures** can be used in materials (BC1, 3, 4, 5, 7 and plain).
- **Large models load.** glTF meshes with more than 65,535 vertices came out broken. FBX and OBJ models take much less memory, because corners that are the same now share a vertex. Models are cooked again once.
- **Wind.** Give a material **Wind** and its models lean and sway, their shadows too; **Wind flutter** makes leaves tremble. A `Wind` component sets the direction, strength and gusts of the scene. No shader needed. See `docs/foliage.md`.
- **Grass.** A `Grass` component covers the ground with blades, or with flowers and ferns of your own, wherever a terrain layer is painted. It grows around the camera, moves in the wind and thins out in the distance.
- **Bigger forests.** A `Scatter` can switch to a simpler model farther away, and then to flat pictures of the tree that turn to the camera and are lit like it. The engine makes the pictures by itself. Copies can vary in colour.
- **Eight ground layers, made from materials.** A terrain has eight layers instead of four, and a layer can be a material: its colour, bumps, roughness, dark creases and height are used. **Blend** lets stones stand out of the sand where two layers meet, **Cliffs** keeps pictures from being stretched down steep ground, and **Variation** hides that they repeat. New terrains have them on; the ones you have look the same until you raise them. See `docs/terrain-layers.md`.
- **Leaves cast shadows with holes.** Materials with **Cutout** used to throw the shadow of the whole card.
- glTF models that move or scale their textures (`KHR_texture_transform`) look right. The Inspector shows the names of a model's slots.
- **A camera that flies along a curve.** Add a `CameraRail` to a camera and name an entity with a `Spline`: the camera flies the curve in the time you set, with easing, looking where it goes or at an entity you name. A timeline can drive its `time`. See `docs/camera-rail.md`.
- **The sky lights the scene.** A `Sky` has a **Light** setting: above 0, every surface gets the light of the part of the sky or ground it faces instead of one flat colour, and metal, water and other shiny things reflect the sky, sharp or blurred by their roughness. It is 0 in scenes you already have, so they look the same until you raise it; new skies and new projects have it on. See `docs/sky-lighting.md`.
- **A gradient sky.** The new `Gradient` mode goes from the horizon's colour to another straight up, with a ground colour below and the sun where the Directional light comes from.
- **Reflection probes.** A `ReflectionProbe` in a room, cave or street takes a picture of its surroundings, lights what is inside its box with it and shows it in reflections, lined up with the walls. Taken once, or all the time for moving things. Scripts can ask for a new picture with `ReflectionProbe.Capture`.
- **Baked lighting.** A `LightVolume` is a box whose light is worked out in the editor: light that bounces from walls and ground and takes their colour, dark corners, rooms that the sky does not reach, glowing materials. Press Bake in the Inspector. Still and moving things inside it are lit by it. Lamps marked **Baked** are part of it and cost nothing in the game. See `docs/baked-lighting.md`.
- **Richer materials.** A material can have a metallic map, an occlusion map (dark creases), an emission map (glow in colours), one packed map for occlusion, roughness and metallic together, a height map that makes bricks and cobbles stand out in relief, a clear coat (car paint, varnish), translucency (light through leaves and cloth), and detail maps for a fine pattern seen up close. Materials you already have look the same. See `docs/materials.md`.
- **A material preview.** The Inspector shows a material on a ball, a box or a flat card that you can turn, and the scene follows while you drag a slider. Materials have thumbnails in the Files panel.
- **glTF models use the maps in their file.** Metallic, roughness, normal, occlusion and emission maps were read but not drawn. **Models without a `.mat` can look different: usually as their maker meant them.** Models are cooked again once.
- **Darker creases (ambient occlusion).** Switch on **Occlusion** in a `PostFx`: corners, cracks and the places where things stand on the ground get darker, so they no longer seem to float. It lies under water, glass and particles, and fades with the fog.
- **Background blur (depth of field).** Switch on **Focus** in a `PostFx`: what is nearer or farther than the focus is blurred. The focus is a distance, or an entity it follows. In the editor it shows during Play and while the component is selected.
- **Screen reflections.** Switch on **Screen reflections** in a `PostFx`: smooth floors, water and metal reflect the things that are on the screen. Where a reflection would need something that is not, the sky's or a probe's is used.
- **Sun rays.** Shafts of light past whatever stands before the sun (the Directional light).
- **Motion blur.** Smears moving models, and the picture when the camera turns. A character the camera follows stays sharp.
- **Shader graphs.** Make a material's shader by linking nodes: noise, cells, bricks, textures by place, edge glow, moving coordinates, maths and more, into colour, bumps, glow, holes, clear coat and even the shape. The Graph panel shows the result on a ball while you work, and the scene follows. Values and pictures you name become settings of each material. Works on OpenGL and Direct3D 11. See `docs/shader-graph.md`.
- **Graphics quality levels.** Low, Medium, High and Ultra leave out shadows, effects, distance and resolution on weaker computers, without changing the scene. The Project panel sets what each level means, which one players start with on Windows and on Linux, and shows any of them in the view. Scripts offer the choice with `Quality.SetLevel` and `Quality.Set`, and it is remembered. See `docs/graphics-quality.md`.
- **Smooth edges with post-processing.** A scene with a `PostFx` used to lose its smooth edges. **Antialiasing** brings them back: Edges is cheap and on by itself (not with a flat camera), Temporal puts several frames together and also calms flickering leaves and fences. See `docs/post-processing-options.md`.
- **Automatic exposure.** The picture adapts like an eye, from a dark cave to the sun and back, within limits you set.
- **Effect areas.** A `PostFxArea` is a box with a look of its own, for a room or a swamp, that comes in as the camera enters. Right-click > "Create effect area here".
- **Colour tables.** A `PostFx` can use a `.cube` file, or a picture of a table, graded in another program.
- **Lens flares** from the sun and from lamps with a **Flare**, gone when something stands before them.
- **Skin, wax and marble.** Materials have **Subsurface**, with a colour and a radius: light spreads under the surface, so faces are soft where the light ends, with a red edge to shadows, and have two highlights. Works on animated models, Scatter copies and in shader graphs. See `docs/materials.md`.
- **Mist that light shows in (volumetric fog).** Switch on **Mist** in a `PostFx`: shafts of sun between trees, cones of spot lights, glowing lamps, shadows in the air. It can lie low over the ground and drift in patches. A `MistVolume` is a box with more of it, or with none. See `docs/mist.md`.
- **Hundreds of lamps.** Up to 1024 point, spot and area lights are drawn at once instead of 64, and a pixel only pays for the ones that reach it. The nearest lamps that ask for shadows get them first. See `docs/lights.md`.
- **Decals on any surface.** A `Decal` lays a material over models, terrain and voxel ground, lit like the rest: posters, cracks, blood, tracks. Right-click a surface and choose **Create decal here**, or call `Decal.Place` where a ray hit. It can fade away after a time. See `docs/decals-and-glass.md`.
- **Glass.** Transparent materials have **Refraction** and **Thickness**: they bend what is seen through them, and roughness frosts it. A new blend, **Additive**, adds light: holograms and beams.
- **Outlines and silhouettes.** An `ExtraPass` draws a model once more: a rim around it, a silhouette where a wall hides it, a layer over its surface, or on top of everything.
- **See-through things are drawn in the right order.** Water is sorted with glass, the parts of one model are sorted each by itself, and two-sided glass shows its far side behind its near one. Voxel ground is drawn before water and glass, and gets ambient occlusion.
- **More draw hooks:** `DRAW_AFTER_SOLIDS` and `DRAW_AFTER_POST`. `PostFx_Behind`, `sceneMap` in a material's own shader, and the node **What is behind it** in a shader graph give the picture behind a see-through thing and how far away it is.
- **Leaves and other cutout materials** no longer blend with what is behind them at their edges.
- **Fixed: outlines, gizmos and other tools were not drawn in the 3D view** while a post-processing effect was on. The view's right-click menu fits low windows.
- **Your own post effects can read depth.** `scene_depth(uv)` in a `.postfx` file is how many metres away a pixel is. In C, `Render_TargetDepth` gives a target's depth as an image.
- The log no longer lists the values a shader declares but does not use as warnings.
- **Fixed: no shadows on Direct3D 11.** Neither the sun nor lamps cast any in the Direct3D 11 version.
- **Fixed: the ground's own shader (`surface`) could not be used on Direct3D 11**, because it needed more texture samplers than there are.
- **Splines: walls, roads, rivers, fences and pipes along a curve.** An entity with a `Spline` component is a smooth curve through up to 64 points. In the 3D view, drag a point to move it along the ground (Shift lifts it), drag the blue handles to bend the curve, Ctrl+click on the curve to add a point (or on the ground to add one at the end), and press Delete to remove the selected point. Click the curve to select its entity. Create > "wall / road / pipe along a curve" in the right-click menu makes one ready to use. A `SplineMesh` component builds one mesh along the curve, which follows every edit: a **Ribbon** (a road or river, which can follow the terrain's height), a **Box** (a wall), a **Pipe**, **Bend** (your own model repeated end to end and bent to follow the curve, so stone wall pieces turn corners; long polygons are cut only where the curve turns) or **Repeat** (your model placed again and again, for posts and lamps). A `point_piece` model can also stand at every point, for towers on a wall's corners. The mesh can collide (`collider`), and the terrain can be levelled and painted along the curve with one button, or by taking the curve into the Terrain tool's Road mode ("Use the selected spline"), so roads follow smooth curves. Scripts can follow a curve (`Spline.Length`, `Spline.PointAt`, `Spline.Closest`) and move its points (`Spline.SetPoint`, `Spline.AddPoint`, `Spline.RemovePoint`). Scene files hold only the points a curve uses.
- **Normal maps.** A material (.mat) has a `normal_map` and a `normal_strength`. The map bends the surface normal pixel by pixel, so lighting shows bumps, grooves and seams without more triangles. It works on plain models, Scatter copies and animated models, and needs no tangents in the model (they are worked out when drawing). Green is up, as glTF and Blender export it.
- **Your own shader on a whole forest.** A Scatter's material can now have a shader of its own (it used to be ignored). Put a line `//@instance` at the top of the shader's vertex section (OpenGL) and the copies are drawn many at a time: write `mat4 m = eb_instance();` for each copy's matrix and `eb_viewproj()` for the camera's, and the trees can sway in the wind (`userTime`). On Direct3D 11 the vertex section also needs `float4 vertexTangent : TANGENT; uint iid : SV_InstanceID;` in its input and calls `eb_instance(i.iid, i.vertexTangent)`. Without that line, each copy is drawn one by one with the same shader. Shadows still come from the standard depth shader, so they do not sway.
- **Your own shader for the ground.** The Terrain component has a `surface` field, a shader file (`.glsl`, OpenGL) with one function, `terrain_surface(inout vec3 albedo, inout vec3 N, inout float rough, vec3 P, vec4 splat, vec2 uv)`, that the standard terrain shader calls for every pixel after the layers are blended. Use it for snow on flat ground, moss on the north side, or better blending. `param0..3`, `map0..3` and `userTime` reach it like they do for a material's shader, and the file is read again when it changes. On Direct3D 11 the file is `.hlsl` and the function takes `float3`/`float4`/`float2`.
- **Seasons for the ground.** `Terrain.SetLayerTint(layer, color)` changes the colour of a painted layer (0 to 3) at once, and `Terrain.LayerTint(layer)` reads it. Whole saves and parked levels keep it.
- **Fixed: pale edges on leaves.** What is left of a Cutout material is now solid. Before, the soft edge of a leaf was mixed with what was behind it, so trees got pale rims against the sky.
- **Fixed: trees that a script removed stayed on screen.** `Scatter.Erase`, `Add`, `Clear` and `Fill` changed another copy of the scatter file than the one that is drawn. A game that calls `Scatter_SetRoot` itself no longer needs to.

## 0.4.4 (2026-12-29)

- **Fixed: streamed music turned into noise at full level after about 1.5 seconds.** This affected `Audio.PlayMusic` and every `AudioStream`. It was far louder than the computer's volume setting suggests.
- **A limit on loudness.** The finished mix is turned down while it is louder on average than usual music (above -14 dB), and never goes over full scale, so many sounds at once, or a mistake, cannot come out much louder than other programs. Normal and quiet sounds, and short hits, are not changed.
- **Fixed: ground markers stayed on a parked map.** Selection rings, order marks and other markers that showed when a level was parked were still on its ground when it came back. The same goes for a game saved whole.

## 0.4.3 (2026-12-28)

- **Fixed: animated models could be drawn in a twisted, doubled pose** when they switched between animation on the processor and on the graphics card.
- **Fixed: units left the ground on slopes.** Units of a squad (`Navigation.SetGroupTarget`) kept the height they started at, and units with their own path went in a straight line through hills between two way points. Both now stay on the navigation mesh's floor all the way, also when other units push them.
- **Fixed: units in a squad could freeze on open ground.** Two units with a `radius` that touched near the corner of a navigation cell were put back every frame and never got anywhere.
- **Fixed: a unit could step backwards when it got an order.** Its path began at the middle of the cell it stood in, which could be behind it. A unit that chases a target, and so gets a new path often, stuttered for the same reason.
- **Fixed: false Python errors in the editor.** Python files in a project's `tools` folder are for your computer's own Python and are no longer checked as game scripts, which know less of the language.
- **Fixed: a unit sent on its own could go to its squad's old target first.** `Navigation.SetTarget` now wins until the squad gets its next `Navigation.SetGroupTarget`. Orders use it, so they were affected too.
- **Fixed: a game could start paused or with old fog.** Pause, game speed, fog of war and the minimap's picture are reset when the game stops, so Play in the editor always starts fresh. Fog now belongs to its level: a newly loaded level has none until it calls `Fog.Setup`, and a parked level gets its own back, also from a saved game. **If a game set up its fog once and relied on it in later levels, it now has to call `Fog.Setup` in each.**
- **Fixed: loading a saved game could lose the explored map** when the level's own script calls `Fog.Setup` as it starts.
- **Fixed: clicks that place or cancel a building also reached the units.** They cleared the selection or sent the selected units there.
- **Fixed: `Fog.Clear` left things dark.** Hidden units stayed invisible and the ground stayed covered.
- **No more fixed limits on navigation.** More than 256 squad numbers, 2,048 walking agents, 8,192 agents that keep their distance and 512 obstacles that block paths now work; what went over was ignored without a word.
- For C: `NavigationMesh_HeightAt`, `NavigationMesh_Contains` and `Navigation_GroundHeight`; `Fog_Take`, `Fog_Put`, `Fog_ToBytes`, `Fog_FromBytes`, `Fog_ClearGround` and `GameSpeed_Reset`. `Fog_Clear` now takes the world, and `NAV_MAX_OBSTACLES` is gone.

## 0.4.2 (2026-12-28)

- **Fixed: a game with terrain could crash at startup.** Vertices on the far edge of a terrain tile (used for the smooth change between levels of detail) read heights past the edge of the tile, and on the last row of tiles past the end of the height data. The reads now stay inside the terrain. Play in the editor shared this code.

## 0.4.1 (2026-12-28)

- **Fixed: a game could only use 16 different model files.** The 17th was refused with "Too many models". The list of loaded models now grows as needed, so there is no fixed limit.

## 0.4.0 (2026-12-28)

### Overhead games (strategy, city builders, tactics)

- **Fixed: the starter game flew the overhead camera.** The built-in game (and the C template) flies the main camera with WASD and the mouse unless it has a `FollowCamera` or `Camera2D`; with an `OverheadCamera` it set the rotation back to level every frame, so the picture looked straight ahead and the keys fought the rig. It now leaves a camera with an `OverheadCamera` alone. A project with its own copy of that code (from the template) needs the same one-line check in its `update`.
- **Fixed: picking aimed at the wrong place.** `Physics.pick` and `Physics.screen_ray` lost too many digits inverting the projection, so a ray through a point off the middle of the screen could miss by metres; they now work from the camera's axes. `Physics.pick{ models = true }` also hit the camera itself (and any empty) at distance 0, so clicks selected nothing and move orders landed under the camera; it now looks only at models (`Scene_PickModel`), and never at a hidden one.

- **Overhead camera.** `OverheadCamera` on a Camera: WASD, arrows and the screen edges pan (faster when farther away), the wheel zooms toward the mouse, Q/E or a middle-button drag turn it, and the focus stays inside the map and on the ground.
- **Selecting units.** `Selection.enable{ team }`: click, shift-click, drag a box, double-click for every unit of the same type on screen, Ctrl+number / number for control groups, rings under the selected. Units carry a `Selectable`.
- **Orders.** `Orders.move / attack / patrol / hold / stop`, shift to queue; many units spread round a point; events when an order starts, ends or is in range to attack. `Orders.enable` gives the right click.
- **Fog of war.** `Fog.Setup`, a `Vision` component, three states per team (unexplored, explored, in sight), sight blocked by hills, shown on the terrain, hides other teams' units (`Model.hidden`), saved with the game.
- **Minimap.** A `Minimap` UI element: the baked ground, the fog, `MapIcon` markers and the camera's view; clicks move the camera or send orders.
- **Placing buildings.** `Placement`: a preview that snaps to a grid, turns, goes red where the ground is steep, uneven, outside, taken or unexplored, and blocks navigation once placed.
- **Game speed.** `GameSpeed.Set / Pause / Step`: scripts, physics, navigation and timers follow it; the UI and the camera keep real time.
- New: `docs/strategy.md`, `test_strategy`, `bench_strategy` (a window).
- **Fixed: `Model.hidden` was never obeyed.** Units that fog of war hides (`Vision.hide_in_fog`) were still drawn, cast shadows and could be picked with the mouse (picking is fixed with the mouse-picking change). Hidden models are now skipped by drawing and shadows.

### Mouse picking

- **What is under the mouse.** `Physics.pick([x, y,] [options])` returns the collider or ground spot under the cursor (or a pixel of the game view); `Physics.screen_ray` gives the ray, `UI.mouse_position` the cursor in the game's pixels. In C: `Scene_ScreenRay`. See `docs/mouse-picking.md`.

### Extension points

- **System hooks.** `Hooks_AddSystem(stage, name, fn, user)` runs a game's own C code at `HOOK_FRAME_START`, `HOOK_AFTER_SCRIPTS`, `HOOK_BEFORE_PHYSICS`, `HOOK_AFTER_PHYSICS` and `HOOK_FRAME_END` (`hooks.h`). The editor removes the hooks before a hot reload; a game adds them in `start()` and `reloaded()`.
- **Draw hooks.** `Hooks_AddDraw` runs a game's drawing after the terrain, after the models, before the post-processing and inside every shadow map (with the shader that writes it).
- **Your own shader in a material.** A `.mat` can name a `shader` file (`.glsl`, or `.hlsl` on Direct3D 11) with `//@vertex` and `//@fragment` sections, four `param0..3` vectors and four `map0..3` textures; `//@lighting` brings in the engine's lights.
- **Per-instance buffers and updatable data.** `RenderDraw.instance_attrs` makes attribute buffers step per instance, and `Render_UpdateDataImage` changes a data image's numbers (what a storage buffer would be for).
- New: `docs/extension-points.md`, `test_hooks`, and `bench_extensions` (a pixel check on a real GPU).

### Speed tests

- **Agents no longer fail on a target inside a building, or when they start inside one.** With `partial` on, a goal in the middle of an obstacle (or off the mesh) now walks to the nearest free spot; before, it failed when that spot was farther than a few metres. An agent caught inside an obstacle walks out through it. In `bench_nav` with 300 obstacles, 73 of 1,000 agents failed; now none do.

- **Orders to many squads no longer spike a frame.** Each squad's search now gets a small share (150 spans) of a frame instead of a floor of 2,000, so 40 squads ordered at once spread over several frames. The Battle scene's worst frame fell from about 20 ms to about 4 ms.

- **City and Battle scenes in `bench_stress`.** `--scene city` is 5,000 props, 200 walkers and an open 10,000-row table; `--scene battle` is 1,000 animated soldiers in 40 squads crossing a map with 300 obstacles. `--max-ms` makes the run fail when a frame's average work is over the limit, and CI runs both in the Release builds on Linux.

### Dedicated server

- **Fixed: the windowless loop drifted on Windows.** It slept to a fixed gap after each frame, so a long sleep added up and the rate fell behind; it now paces to fixed deadlines.

### Multiplayer

- **Shared data blocks.** The host can share named blobs of bytes (up to 32 of 512 MB): `Network.SetData`, `PatchData`, `GetData`, `DataReady`, `VerifyData` and the `network.data` event (and the C functions in `network.h`).
  Only the 4 KB chunks that differ are sent, a little each tick, so a changed block costs what changed and a late joiner is brought up to date without a stall (10 MB in about 150 frames at 4 MB/s). Checksums find and repair differences. See docs/shared-data.md.

### Game UI

- **Box selection and screen points.** `Scene_WorldToScreen` gives the pixel a world point lands on (perspective or orthographic main camera, false when it
  is behind it). `Scene_EntitiesInRect` and Lua `UI.entities_in_rect(x, y, w, h, component?)` return the entities (with a Model, or the named component)
  whose position falls inside a screen rectangle: drag a box over units.
### Navigation

- **Placing an obstacle no longer rebuilds the blocked layer.** Only the obstacles that came, went or moved are applied or taken back (`NavigationMesh_SetBlocks`, `NavigationMesh_Unblock`; blocked cells now count how many obstacles hold them),
  so a change costs the same on a 4-million-cell map as on a small one: about 0.1 ms with 300 obstacles (it was 2.4 ms at 640,000 cells and 4.2 ms at 2.5 million). Agents keep a path that no change touched
  (`NavigationMesh_ChangedAlong`) and look again only if one did.
- **Paths are found much faster on open ground.** The search leans a little toward the goal (weighted A*), so it no longer fans out over the whole map: 1,000 agents walking long routes across a 400 m map cost about 0.15 ms a frame (about 19 ms before).
  Routes can be a little longer than the shortest; the straightening afterwards takes out the bends. The default path budget is 3000 spans a frame (about 2 ms). `bench_nav [size] [obstacles] [agents]` measures it.
- **Squad flow fields are searched over several frames and faster.** A field no longer costs a whole frame to start: the search goes on each frame within the path budget,
  and an agent waits only until the search has reached it. The mesh's links are looked up once (not per search). The first frames of a 1000-agent crossing drop from about 6 ms to about 3 ms.
  `NavFlow_Advance`, `NavFlow_Done`, `NavFlow_Reaches` are new.
- **Crowd movement.** `NavAgent` gets `group`, `radius` and `slot`. `Navigation_SetGroupTarget(group, target)` (Lua `Navigation.set_group_target`)
  sends a whole squad along one shared flow field instead of a path each, every agent walking to the target plus its formation slot, turned to
  face the way the squad goes. Agents with a `radius` push each other apart (and keep to the mesh) instead of overlapping. In the test, 1,000 agents in 40
  squads crossing a 40 m field take 1.6 ms a frame on a 2-core cloud machine, and none gets closer than half a radius to another.
  Path searches are thread-safe now (each thread has its own scratch), so a game may call `Navigation_FindPath` from job threads.
  Searches near an agent look in its own column first, which makes agent updates about twice as fast.

### Speed

- **Background tasks** (`tasks.h`). Long work (a world simulation step, a generator, a big search) runs over many frames on its own threads, in steps, with progress, cancel and a result,
  without holding up the frame or the job system. The editor stops tasks between steps while it swaps a rebuilt game library, so tasks survive a hot reload (register the function in
  `start()` and `reloaded()`). See docs/background-tasks.md.
- **Animated crowds cast animated shadows.** Copies posed on the GPU are also posed in the sun's and local lights' shadow passes, so their shadows follow the animation
  (before, they used the rest pose).
- **Animation on the GPU.** Animated models with 4 or more copies in view (`Scene_SetGpuSkinning`, 0 turns it off) are skinned by the graphics card: the
  model's clips are baked into one float texture the first time (a row per frame, the bones' matrices across), and each copy is just which rows to read,
  so copies are drawn together, 64 to a call, each with its **own clip, time, crossfade and tint**. No vertex goes back to the GPU any more, and copies of a
  model no longer share one pose. In the stress scene, 1,000 animated copies cost 0.1 ms of animation work and 19 draw calls instead of 15.5 ms and 1,003.
  Far copies use simpler models through `ModelLod`, as before. Renderer: `Render_MakeDataImage` (RGBA32F textures read with `texelFetch`, in either
  shader stage: name the sampler `data...`), and two more vertex attributes, `vertexBoneIds` and `vertexBoneWeights`. The Direct3D 11 shader is written, not run.
  What still uses the old CPU pose: models with fewer copies, see-through animated models and first-person models. A crowd's shadows show the last CPU pose.

### Speed

- **Cascaded shadow maps.** A directional light has `shadow_cascades` (1 to 3). With 2 or 3, the realtime shadow is drawn into nearer, sharper maps
  around the camera plus a wide one, so close shadows stay crisp with a long `shadow_distance`. The pixel shader picks the map by distance. Each map costs one more
  shadow pass (about double the shadow time for 3). Baked shadows stay at 1. `bench_stress --cascades N --shadow-distance D --posts N` compares them.
- **Automatic instancing.** Opaque, still models with the same mesh and material are drawn together, up to 128 copies a draw call (the stress scene's
  172 visible models take 4 calls instead of 172). `Scene_DrawCalls()` counts them; `Scene_SetBatching(false)` and `bench_stress --no-batching` turn it off to compare.
  Animated models, see-through ones and first-person models are drawn one by one as before.
- **Fixed: instanced draws drew only the first copy** (Scatter copies and their shadows among them) when the mesh had every vertex attribute. The renderer
  now keeps an unused `vertexTangent` as a constant in instanced draws, which is what makes sokol draw the instances.

### Speed

- **Transforms skip what did not change.** `Scene_UpdateTransforms` finds the entities whose Transform or parent differs from what their world matrix
  was last made from (a Socket always counts) and redoes only those and what hangs under them. 50,000 entities standing still cost about
  0.5 ms per call on one thread (the scan runs on the job threads in big worlds), down from about 3 ms; in the stress scene the Transforms zone fell from 18 ms to 1.4 ms. A world matrix written by
  hand is kept until the Transform changes; `WorldTransform.seen_valid = false` makes it be worked out again.

### Game runtime

- **Parked levels go on exactly where they were.** The entities come back under the same handles and their scripts with every variable, table, function
  and coroutine, in all scripting languages; `start` and `stop` are not called. Timers, stat modifiers, event handlers, squads, dug voxels, world cell
  changes, `Content.data()` and what was inside a trigger wait and go on too. New script functions `on_parked` and `on_resumed`, and the event
  `level.resumed` (`level.loaded` is no longer emitted on a return). See docs/parking-levels.md.
- **Save while a level is parked.** `Save.game` in the middle of a battle now holds every level whole: the parked map and the battle, with all entities
  under the same handles, the scripts' variables in every language, timers that emit events, AI brains, squads and dug voxels. `Save.load_game` brings all
  of it back, in a later session too. Functions are not saved: scripts get the new `on_loaded` instead of `start` and add their event handlers again.
  `Save.game(slot, meta, { whole = true })` saves the running level like this when none is parked. Saves may be up to 512 MB (8 MB before). `Clock.restore`
  gives jobs the ids they had. See docs/parking-levels.md.
- **Changed ground, buildings and navigation are in a saved game.** A save with whole levels keeps what changed in the terrain (heights, paint, holes,
  overlays and decals; only the blocks that differ from the file), a navigation mesh that was baked or loaded while the game ran, tile map cells, scatter
  copies, and meshes that scripts made. Destroyed and added buildings were kept already.
- **Change the ground from scripts.** `Terrain.Raise` (a hill, or a crater), `Terrain.Flatten`, `Terrain.Paint`, `Terrain.CutHole`, `Terrain.SetSample` and
  `Terrain.SetHole`, in every language. The terrain's file never changes. `Level.load` of the level that is running now reads a changed terrain again, so
  a restarted level has no craters.
- What a game does to scatter while it plays in the editor is undone when it stops (before, it was saved with the scene).
- **Suspend and resume a level.** `Level.load(path, { park = "key" })` keeps the level being left (entities, terrain and navigation mesh) and
  `Level.resume("key")` brings it back as it was left, so a side level (a battle, an interior) can run and end without changing the one
  underneath. `Level.parked()` lists them and `Level.discard(key)` frees one; up to 8 at once.

### Game UI

- **DataTable, NodeView and LineChart** ([docs/data-widgets.md](docs/data-widgets.md)). Elements for more data than entities or text lines can hold.
  A **DataTable** keeps no rows: it asks the game for the ones on screen (`on_view`, `UI.set_cells`, or a C function), so a sortable table of
  10,000 rows scrolls for about 0.6 ms of CPU a frame (Release build, laptop); titles send `on_sort`. With no title row and one column it is a list of any length (a
  ListBox holds 2,048 bytes of text). A **NodeView** is a pan-and-zoom view of boxes joined by lines, for research trees and graphs. A **LineChart**
  draws up to eight series of up to a million points. Lua: `UI.set_row_count`, `set_cells`, `view`, `sort`, `set_nodes`, `frame_nodes`,
  `set_series`; C: `Gui_SetTableProvider`, `Gui_SetTableCells`, `Gui_SetNodes`, `Gui_SetChartSeries`. `bench_ui` measures them.

### Terrain

- **Overlays and decals** ([docs/terrain-overlays.md](docs/terrain-overlays.md)). A terrain can show up to two **overlays**, grids of numbers (up to 4096 x 4096) laid
  over a rectangle of the world and coloured through a ramp, and up to 64 **decals**, rings, discs, squares, frames or pictures projected straight
  down. Both are drawn by the terrain's own shader, so they follow the hills, take the light and fog and cost nothing while unchanged. Changing a part of
  an overlay converts only that part and uploads the picture once at the next draw (`bench_overlay`: 32 rows of a 1024 x 1024 overlay a frame
  cost 0.26 ms of CPU). C: `Terrain_SetOverlay`, `Terrain_UpdateOverlay`, `Terrain_SetOverlayRamp`, `Terrain_OverlayAt`, `Terrain_SetDecals`; Lua:
  `Terrain.SetOverlay`, `SetOverlayColors`, `FillOverlay`, `PaintOverlay`, `OverlayAt`, `SetDecal`, `ClearDecals`. The D3D11 shader is written but not run.

## 0.3.1 (2026-12-27)

### Large worlds

- **World cells** ([docs/world-cells.md](docs/world-cells.md)). A **WorldCells** component cuts a big world into a grid of scene
  files (`c<x>_<z>.scene` in a folder) and loads only the cells near the player (or the entity named in Follow, or the camera). Files are
  read and parsed on worker threads and a cell's entities are made one cell a frame; far cells unload. Only what changed is saved: when a
  cell unloads its entities are compared with the file by id and the difference (gone, new, changed) is kept; `Save.game` stores it and
  level changes keep it. An entity that walks into another loaded cell moves to it. Several WorldCells (a small one for dense areas)
  work side by side. Scripts: `WorldCells.LoadNow`, `IsLoaded`, `Loaded`, `Pending`, `RootAt`, `State`, `Restore`, `Forget` and
  `Split`, which cuts an existing scene into cell files. `bench_worldcells` measures a walk across a grid of cells.
- **World cells in the editor.** The viewport draws the grid of every WorldCells component around the camera, each cell tinted by how many of the
  open scene's entities fall in it (red: more than a cell should hold). A **World Cells** panel shows the fullest cell and cuts the open scene into
  cell files with one button (`WorldCells_CutScene`; cameras, lights, sky, terrain and WorldCells entities stay in the scene; it refuses a folder
  that already has cell files). Cells themselves still load only while a game runs.
- **Navigation per cell.** A world cell can have its own baked mesh, `c<x>_<z>.navmesh` next to its scene. It loads with the cell (on the worker
  thread) and goes with it, and while any are loaded agents and the `Navigation` functions use these **tiles** instead of the single mesh: a path inside
  a tile is that mesh's own, a path over several goes tile by tile and crosses where the edges meet (it tries the crossings nearest the straight way and
  skips ones that lead nowhere), and a target in a cell that is not loaded walks as near as the tiles reach. `Navigation.bake_cells()` (C:
  `WorldCells_BakeNav`) bakes every loaded cell with the first NavSurface's settings. Straight-line `Navigation.walkable` stays inside one tile.

### Physics

- **Joints** ([docs/joints.md](docs/joints.md)). A **Joint** component ties two rigid bodies together, or one body to the world:
  **Fixed**, **Ball**, **Hinge**, **Slider**, **Rope** (and rod) and **Spring**. Hinges and sliders have limits and a motor;
  any joint can **break** under a force or torque you choose; joined bodies can be kept from colliding. The viewport draws every
  joint, the inspector, undo and prefabs work as for any component, and scripts add and change joints like any other component.
  Chains, a body 100 times heavier than its links, stacks beside joints and a motor-driven car are covered by tests.

### Editor and engine

- **Voxel worlds as a scene component.** A **VoxelWorld** component makes a world of voxels around the camera, in the editor's viewport and in a game alike: pick a generator (Flat, Noise hills, a round Sphere world, or Custom, one your game registers with `VoxelWorld_RegisterGenerator`), set the seed, hills, sea level, how far chunks load and where far ground gets simpler, and it loads, builds (on worker threads) and draws chunks as the camera moves. Water fills low ground up to the sea level. Changing any field rebuilds the world. The entity's Transform is not used yet.
- **Voxels in scripts.** A script reads and changes a voxel world through the `VoxelWorld` functions: `GetDensity`, `GetMaterial`, `IsSolid`, `SetVoxel`, `Dig` and `Build` (round brushes), and `Raycast` to find the ground along a ray. They take the world and the entity that has the VoxelWorld component. `ChunkMap_SetMeshing(map, false)` and `VoxelWorlds_Update` let a world run with no GPU, for tests and servers.
- **A Lua function can make a voxel world.** Set a VoxelWorld to Custom and name a global Lua function in its Custom field: `function my_world(x, y, z) return density, material end`. The world is built on the main thread, a few chunks a frame, so keep the function cheap.
- **Voxel tool in the editor.** A **Voxels** button in the viewport's toolbar (and a Voxel Tools panel) digs and builds the selected VoxelWorld with a round brush: hold the left mouse to brush, one stroke is one undo step. What is dug is kept in the world's new **Edits** file (a `.voxels` file in the project, made on first use) and comes back with the scene; editing the component keeps the edits.
- **Voxel worlds that move and turn.** A VoxelWorld follows its entity's world transform: move or rotate the entity (or a parent) and the whole grid moves and turns, loading chunks around the camera as the grid sees it. Drawing, script functions (`VoxelWorld.Raycast`, `Dig`, `GetDensity`... take scene-space points), physics and the editor tool all follow it. Position and rotation only, no scale. Rigid bodies and grounded characters standing on the grid are carried along when it moves or turns (`VoxelWorlds_Carry`, once a frame before the physics step; a body that leaves the ground does not keep the grid's speed).
- **Light inside caves.** A VoxelWorld's new **Cave light** option makes what the sky does not reach dark: sky light (0 to 15 per voxel) comes down from the open air without fading, spreads sideways and down a step darker per voxel, and is baked into the chunk's mesh, so a tunnel fades to black going in and a shaft cut from the top lights what is below it. It is worked out when a chunk loads or is edited, with `ChunkMap_SetCaveLight` underneath. On a round world the sky is outwards: each chunk lets the light in through the side its "up" is mostly along (approximate where two sides meet). Chunks are about 5 KB bigger.
- **Physics collides with voxel ground.** A voxel world's ground now stops bodies, characters, rays, sweeps and overlap checks like terrain does (`Physics_SetVoxels`; the game runtime connects the first VoxelWorld by itself). Chunks keep their ground triangles for it, also with no GPU (`ChunkMap_SetMeshing(map, false)`). Cube blocks collide as the boxes they are drawn as. Only loaded chunks collide, and a body in an unloaded chunk next to a loaded one waits there.
- **Games can run without a window**, for a dedicated server ([docs/dedicated-server.md](docs/dedicated-server.md)). Start a
  game's program with `--server` (headless and hosting on port 7777), or `--headless` alone, with `--max-players`,
  `--password` and `--player-name`. There is no window, no graphics and no sound; the game's update, scripts, physics and
  network run at 60 a second and stop cleanly on Ctrl+C. `Network.IsDedicated()` tells a script it has no local player;
  the Multiplayer template uses it. In C: `App_SetHeadless(true)` before `App_Run`.
- The Multiplayer template no longer fails with "vertical_speed is read-only" when a player falls off the world.
- **Simpler distant voxel terrain.** `ChunkMap_SetLod(map, lod1, lod2, lod3)` meshes far chunks from every 2nd, 4th or 8th
  sample, starting that many chunks away. Vertices sit where the density really changes sign, and a skirt along each coarse
  chunk's edge hides the cracks to its finer neighbours. In a test view with levels from 3, 5 and 8 chunks the 1500 loaded
  chunks drew 52,618 triangles instead of 219,712. Cube blocks are left out of far chunks.
- **Voxel chunks can be built in the background.** `ChunkMap_SetBackground(map, true)` fills and meshes chunks on the job
  system's worker threads, so walking across a voxel world no longer stalls the frame. In a test walk at 90 m/s,
  the background map had 1170 chunks loaded where the main-thread one had 113, with a third of the time per frame. The
  world's `DensityFn`/`ChunkFillFn` must then be safe to call from other threads. Remeshing is now two calls too,
  `Chunk_BuildMesh` (any thread) and `Chunk_ApplyMesh` (main thread).
- **The voxel chunk limit is a setting.** `ChunkMap_SetLimit(map, n)`; the default rose from 1024 to 4096 (about 120 MB),
  and the chunk tables grow as needed instead of being fixed arrays.
- **Drawing stays steady far from the origin.** Past 1 km the renderer works out each model's position against the camera in
  double precision before drawing, so objects no longer wobble against each other. Measured on the position matrix: the error
  between two objects at 50 km was 10 mm before and 0.003 mm now. Positions kept by entities, physics and saves are unchanged.
  Immediate-mode lines and quads get the same treatment. Instanced drawing (scatter) still uses world positions.
- **Voxel chunks can load in a ball.** `ChunkMap_SetBall(map, radius)` loads every chunk within the radius in all three
  directions, nearest first, instead of a short cylinder. For worlds where down is not always -y, such as a round planet.
- **Smooth liquid surfaces.** Water is now a smooth surface that follows the ground's cut and whichever way is up, instead of
  level squares facing +y. Edges where water meets ground no longer need the separate shore strips. A liquid sample's density (-1 to 0) now says how
  full it is, so a game can fill an ocean gradually and get a smooth curved surface; all -1 (the default) gives the same level water as before.
- **Voxel worlds can be round.** `Voxel_SetUpFn` gives the voxel mesher a function that says which way is up at a point, so
  the top colour, the top tile and the baked light follow the ground around a planet. Without one, up is +y as before.
- **Timeline** ([docs/timeline.md](docs/timeline.md)). Cutscenes, camera moves and timed events without code, in 3D and 2D.
  A `.timeline` file holds tracks along one clock: **property** tracks (any number, vector, colour or on/off field of a
  component, with eases), **event** keys that reach the entity's script as `on_timeline_event`, **audio**, **animation**
  clips and **camera cuts**. A `Timeline` component plays it; `Timeline.Play`, `Pause`, `Seek`, `Stop`, `IsPlaying`,
  `Finished` and `Time` start and steer it from Lua, JavaScript, Python, C++ and Rust.
- **The Timeline panel** opens with a `.timeline` file (it starts closed). Drag the ruler to scrub: the scene shows that
  moment without changing the saved scene. **Record** turns a change made in the scene into a key. Drag keys, edit them
  below the tracks, undo and redo with everything else.

## 0.3.0 (2026-12-22)

### Breaking: clearer names

- Abbreviated Lua and C names are spelled out (`vec3` -> `vector3`, `Rng` -> `Random`, `Nav` -> `Navigation`, and more), with no
  aliases for the old ones. See [docs/migrating-names.md](docs/migrating-names.md) to update a project.

### Editor and engine

- **2D is a tab.** **2D** now sits at the top of the editor beside 3D, UI and Script instead of a button over the view. Terrain
  and tile tools switch back to 3D, and tile painting to 2D, as before.
- **A tidier default layout.** The editor opens with Scene, Files, Viewport, Inspector, Project, Game and Log. Terrain Tools,
  Terrain, Tile Tools, Profiler, Graph, Add-ons, Sprite Sheet and Tile Map start closed: the terrain and tile panels open when
  you pick that tool, the others when you open a file that needs them, and all of them from the **View** menu. Saved layouts
  are kept; a panel your layout does not list stays closed ("Reset layout" on a panel tab brings back the default). A layout
  saved by an older editor, which piled those panels into the Scene stack, has them taken out of it once, on the first start.
- **Multiplayer** ([docs/multiplayer.md](docs/multiplayer.md)). One player hosts and up to 64 join, over the internet or a
  local network. A `NetworkEntity` component shares an entity: where it is (smoothed), chosen components, and named values.
  `Network.Host`, `Join`, `Search`, `Spawn`, `Set`, `Send...` and `Call...` from Lua, JavaScript and visual scripts. The same
  scripts run a single-player game. Late joining, level changes, lost packets and passwords are handled.
- **Play with several players.** **Players** in the Game panel opens a window for each other player when you press Play
  (`ebeditor --players <n>`). A new project template, **Multiplayer**.
- **Fixed: the editor froze on Windows while it built** a C game. It now keeps drawing and fills the log as it goes,
  as on Linux, and closing it ends the build.
- **Fixed: New project on Windows** could not make the project's folder.
- **C game code from an installed editor.** The installer and the Linux packages now carry the engine's source, so
  **New project > C game code** works without a clone of the repository (CMake and a C compiler are still needed).
  `ebeditor --create <folder> <template> [c]` makes a project without opening a window.
- **2D: sprites and a 2D camera** (first step of the 2D suite, [docs/2d.md](docs/2d.md)). A `Sprite` component draws an
  image in the world's XY plane, sorted by layer, order and (optionally) height. A `Camera2D` looks straight at it, with
  optional pixel snap for pixel art. 2D and 3D things share one scene, and existing games draw sprites with no code
  change. A new project template, **2D**.
- **Editor 2D view.** The **2D** button (Ctrl+2) looks straight at the XY plane: pan, zoom at the mouse, click and drag
  to move things, drop an image onto the view to make a sprite, and create sprites and 2D cameras from the right-click
  menu. A scene whose main camera is a Camera2D opens in it.
- **Sprite animation.** A `.sheet` file cuts a picture into a grid and names clips of it; `SpriteAnimator` plays them, and
  scripts hear `on_animation_event` and `on_animation_end`. The **Sprite Sheet** panel edits them (double-click a sheet,
  or right click an image > New sprite sheet).
- **Tile maps.** A `TileMap` component draws a layer of tiles from a `.tileset` and a `.tilemap` file. The editor paints
  them in the 2D view (brush, erase, rectangle, fill, 16-tile autotiles; one undo step a stroke), and scripts read and
  change cells with `TileMap.Get`, `Set`, `Fill`, `Cell` and `Solid`.
- **2D physics.** `Collider2D` (box or circle, solid or trigger) and `Body2D` (dynamic with gravity, or kinematic), solid
  tiles, `Physics2D.MoveAndSlide`, raycasts and overlaps, and the same `on_collision` / `on_trigger_*` script callbacks
  as in 3D. Its own small solver in the XY plane; 3D physics is unchanged.
- **Visual scripting for 2D.** Animation event and animation ended nodes, and Make / Split 2D vector. The 2D functions
  are nodes too.
- **2D camera follow, limits, shake and parallax.** `Camera2D` can follow an entity with smoothing and stay inside
  limits; `Camera2D.Shake`; a `Parallax` component for backgrounds and foregrounds.
- **Optional build tools on Windows.** The installer can download CMake with the LLVM-MinGW C/C++ compiler, and Rust
  (both off by default; every download is checked against a SHA-256). **Edit > Settings > Build tools** shows what was
  found and can download them later; on Linux it gives the package-manager command. The system PATH is not changed.
- **Git-friendly scenes and prefabs.** Scene format 2: every entity keeps its own id for life, so adding, removing or
  moving one no longer renumbers the rest. Components are listed by name, lists of numbers sit on one line, floats are
  written short (`0.1`, not `0.10000000149011612`) and files end with a newline. Older files load as before and are
  rewritten when saved (or by the editor's project upgrade); an older engine cannot read format 2 properly. Also fixes a
  prefab update that could mix up an entity you added to an instance with one the prefab gained.
- **Groundwork for more script languages.** Everything scripts can call is now described in one place: the `EB_SCRIPT`
  headers and `engine/api/*.api`, which the build turns into `api.json`. A test compares it with a running game, so a new
  Lua function has to be added there too (`engine/api/README.md`). The script VM runs languages through
  `engine/script_language.h`; Lua is the first, and Lua scripts work as before.
- **JavaScript.** Scripts can be `.js` files, next to or instead of Lua, with the same functions, hot reload and
  error messages: `export default class Door extends EntityScript { update(dt) { ... } }`. `import` works between files
  and reloads with them, and `Lua.name` reaches what Lua scripts define. The editor makes, highlights and opens them, and
  writes `endbullet.d.ts` into projects that have some, so that editors such as VS Code complete every function and
  component. The runtime (QuickJS-ng, 1.2 MB) is a library that Export adds only to games with `.js` files; see
  `engine/languages/README.md`.
- **Python.** Scripts can be `.py` files too, next to Lua and JavaScript, with the same functions, hot reload and limits:
  `class Door(EntityScript): def update(self, dt): ...`. Parameters can be given by name, vectors calculate
  (`t.position += direction * speed * dt`), and `import` works between files. The editor makes, highlights and checks them, and writes
  `endbullet.pyi` into projects that have some, for completion in VS Code. The runtime (pocketpy, under 1 MB on Linux) is a small
  Python 3 without pip packages; Export adds it only to games with `.py` files.
- **C++ scripts.** `.cpp` files are scripts as well: `struct Door : EntityScript { void update(double dt) override { ... } };
  EB_ENTITY_SCRIPT(Door)`. Every engine function has its types, components are structs in the game's own memory
  (`world.get<Transform>(entity)->position`), and Lua and the other languages can call them and be called. Saving a file
  builds it, a running game takes up the new code and keeps the fields listed in `EB_KEEP`, and compile errors open at their
  line. A project with C++ scripts plays in a window and a process of its own, so a crash does not take the editor along.
  It needs a C++ 20 compiler and CMake (Edit > Settings > Build tools, or the Windows installer's downloads).
- **Rust scripts.** `.rs` files work the same way: `impl EntityScript for Door { fn update(&mut self, dt: f32) { ... } }`
  and `entity_script!(Door);`. Functions have their types and documentation, components are structs, a panic stops only
  its script and says the line, and `keep!(...)` lists the fields that outlive a build. `native/Cargo.toml` is the
  project's own, to add crates to. It needs Rust (the same downloads have it).
- **Player key rebinding.** Named actions (`Input.AddAction("fire", ...)`, `Input.ActionPressed("fire")`) with two keyboard or
  mouse bindings and a gamepad one, a "press a key" mode (`Input.StartRebind`), hold-or-toggle, look sensitivity and inverted
  look, saved in `controls.cfg`. The CharacterController uses the `move_*`, `run` and `jump` actions, so it now also walks with
  the left stick, jumps with pad A, and the FollowCamera turns with the right stick.
- **Accessibility options.** `Accessibility.SetTextScale`, `SetHighContrast` and `SetReduceMotion` apply to every game UI.
  The Third Person template has an options menu (F1 or pad Start) that offers all of it.
- **Draw distance and simpler far-away models.** A `Model` has a `draw_distance`, a game has a default
  (`"draw_distance"` in `project.json`, or `Scene.SetDrawDistance`), and a new `ModelLod` component draws one or two
  simpler files from the distances you give. Both apply to shadows too.
- **Faster culling, UI and pathfinding.** Models are tested against the view on the job threads with cheaper maths, the
  UI layout walks only the parts of the scene that hold UI, and navigation agents share a search budget per frame, so many
  new targets at once no longer freeze a frame: some agents wait a few frames for their path. `Navigation.SetPathBudget`
  changes the budget (default 15,000 floor spans; 0 removes the limit).
- **Faster scene loading and transforms.** Loading a scene took time with the square of its size (20,000 entities: 13 s,
  now 0.13 s on the same machine); saving no longer does either. World transforms are worked out with less arithmetic and,
  from 2,000 entities, on the job threads (scenes with `Socket` entities stay on one thread). `Level.load` now removes
  every old root, not only the first 4,096. `CHierarchy` gained a `last_child` field.
- **Large-world measurements.** The profiler has new zones (Transforms, Cull, Animation, Particles, Nav, AI, Physics sync,
  Scene load and unload; Nav is no longer counted under Characters), and `bench_stress` builds a world of 10,000 to 200,000
  entities and reports what each part of a frame costs (`engine/tests/bench_stress.c`).
- **Moving navigation obstacles.** A `NavObstacle` component (box or cylinder) blocks the navigation mesh wherever its entity
  moves, without a re-bake: agents path around it and look for a new way when it moves into their path. Lua gets
  `Nav.SetObstacle(entity, on)` and `Nav.blocked(point)`; the editor draws obstacle shapes and the cells they block.
- **Post-processing.** A new `PostFx` component (Create post-processing in the scene panel or viewport menu) sets
  exposure, tone mapping (None, Reinhard, ACES, Filmic), bloom, a vignette and distance fog. The scene is drawn into a
  16-bit float image and a fixed stack of passes writes the result; written for OpenGL and Direct3D 11 (the Direct3D 11 shader is untested on real hardware). Fog gained a
  start distance and can use the Sky's colour. Games made from the templates use it; custom game modules wrap their 3D
  drawing in `PostFx_Begin` / `PostFx_End` (`engine/postfx.h`).

- **Post-processing effect chain.** A `PostEffect` component (Create post effect) is one ordered pass on the finished
  picture: Grade, Blur, Sharpen, Pixelate, Chromatic aberration, Film grain, or a **Custom** shader file written once in
  HLSL-style words that runs on OpenGL and Direct3D 11 (reloaded on save). Works with or without `PostFx`; the built-in set
  (exposure, tone mapping, bloom, vignette, fog) stays as is. Call `PostFx_SetRoot` before `PostFx_Begin` in custom
  game modules.
- **Fog on particles, water and voxel meshes.** PostFx fog now covers them too: particles blend toward the fog colour
  (additive ones fade), voxels get `Voxel_SetFogExp`. Particles have a Fogged checkbox (on by default).

### Editor

- **Graph panel zoom and breakpoints.** Ctrl+wheel and the -, +, Fit buttons zoom the canvas (25% to 150%).
  A breakpoint (click the dot at a node's left edge, or F9) pauses Play after the frame in which the node ran and
  shows the values its inputs and the script's variables had, with Resume and Step. The Third Person template
  gained a sample visual script (`bob.vcode`) on a bobbing marker.
- **Lua add-ons, packages and a trust prompt.** An add-on can now be a folder with an `addon.json` and a Lua
  script: it gets an `editor` table (actions, menu items, panels with buttons, checkboxes, sliders and text fields,
  events, project files, creating entities) and runs in a sandbox with memory and time limits. Add-ons pack into
  one `.ebaddon` file (Package in the Add-ons panel, or `ebeditor --pack-addon`) and install from one. Add-ons that
  are not built in ask **Allow add-on to run** before they first run, and again when their files change; the answer
  is kept for the user, so a project cannot allow itself. Panels added by an add-on turned on later now appear in the
  View menu. See `editor/addons/example/hello_lua/`.
- **Profiler panel** (View > Show profiler, Ctrl+Shift+P): a graph of the last 240 frames and every timed zone
  with its average and worst time over the last second. Freeze keeps a picture to read, Copy puts the report on
  the clipboard. Zones cover the editor's update and draw, the viewport, the game's UI, scripts, audio, physics,
  characters, lights, shadow passes, terrain, models, water and particles.
- **Snapping for the gizmo**: a Snap toggle (Y) and steps for move (0.1 to 8 m), turn (1 to 90 degrees) and scale
  under the viewport's tools. Moves can land on the world grid or step from where the drag began; Ctrl flips
  snapping for one drag, and a snapping move shows its grid. The settings are kept in `editor.cfg`.
- **Checkboxes show plainly when they are on**: a ticked box is filled with the accent colour and outlined.


- NavSurface has a **Bake** button and **Frame the level**; the baked mesh and the bake box are drawn in the viewport.
- **Create variant** on a `.prefab` in the Files panel and **Save as prefab variant** on an instance in the Scene panel.
  Applying a change to a base prefab updates instances of its variants too.

- **Graph panel**: a node canvas for visual scripts (`.vcode`) and animation graphs (`.animgraph`). Right-click to add a
  node (with search), drag between pins to link, pan, box select, edit properties and unconnected input values in the
  side column, undo and redo with the normal history, **Write Lua** to leave a graph behind as text. Opens from the
  Files panel; compile errors and runtime errors select the node that caused them.

### Game Lua API and engine

- **Profiler** (`engine/profiler.h`): named zones timed with `Prof_Begin` / `Prof_End`, kept per frame in a ring
  of 240 frames, with `Prof_ZoneAverage`, `Prof_ZoneMax` and `Prof_Report` for a game's own display.

- **Navigation mesh.** A `NavSurface` component bakes the level's colliders and terrain into a walkable mesh (floors an
  agent-sized capsule fits on, linked across steps and ramps, several floors per spot), saved as a `.navmesh` file and
  loaded with the game. Paths are found with A* and straightened. A `NavAgent` component walks its entity to a target,
  steering a `CharacterController` when it has one, and calls `on_nav_arrived` / `on_nav_failed`. New Lua: `Nav.find`,
  `Nav.nearest`, `Nav.walkable`, `Nav.bake`, `Nav.save`, `Nav.load`, `Nav.ready`, `Nav.SetTarget`, `Nav.Stop`, `Nav.State`.
- **Prefab variants.** A prefab file can be a variant of another: it stores only its overrides and follows its base.
  Loading resolves it, so instances, `Prefab.spawn`, the content registry and exports need no changes.


- **Visual scripting.** A `.vcode` file is accepted anywhere a `.lua` file is on the Script component: the engine
  compiles it to Lua (`Graph_CompileLua`), so it shares the runtime, hot reload and errors. Event, flow (Branch,
  Sequence, For, While, For each, Wait), variable, maths, logic, vector and component nodes, plus **a node for every
  `EB_SCRIPT` function** (the binding generator now lists them: `Script_FunctionAt`).
- **Animation graphs.** `.animgraph` state machines with transitions (conditions over float, bool and trigger
  parameters, fade, minimum time), Blend states and Any-state transitions. The new `AnimGraph` component names the
  asset and holds the state and parameters; `AnimGraph_Update` runs before `Scene_Animate`. New Lua: `AnimGraph.SetFloat`,
  `SetBool`, `Trigger`, `GetFloat`, `State`.
- `GetRandomValue` in a game's C code froze on Windows when the range was larger than 32767. Any range works now.

### Game UI

- **Themes.** A `.theme` file gives every widget its look (colours, flat or nine-patch boxes, font, focus ring);
  a Canvas names one. A **Style** component keeps a widget's own colours, font or boxes. New in Files:
  *New UI theme*; the Inspector edits it live.
- **Nine-patch** Image mode (`patch_*` corner sizes) and nine-patch pictures in theme boxes.
- **New widgets:** ScrollBox (wheel, drag bars, either direction), ListBox, Dropdown and Tabs, with a `selected`
  event, `UI.selected / select / items / set_items / open`.
- **Keyboard and gamepad navigation** (Canvas `navigate`): arrows, d-pad, Tab, Enter / A, focus ring, a **Focus**
  component for explicit neighbours, `focus_entered` / `focus_exited` events, `UI.nav_focus`.
- **Tweens:** a `Tween` component and system that move any reflected number (`Control.modulate.a`,
  `Transform.position.y`, ...), 13 easings, loop and ping-pong; Lua `UI.tween`, `UI.stop_tweens`, `tween_finished`.
- **Rich text** for Labels: `[b] [u] [s] [color=...] [size=...] [img=...]`.
- **Translations:** `.csv` string tables, a **Localize** component, `UI.tr / set_language / language / languages /
  load_strings`.
- **UI workspace:** drag the anchor pins, snap to the parent and sibling edges with guide lines (Alt: off, Shift on a
  corner: keep the shape), Align and distribute menu, the new widgets in Add.
- Editor checkboxes: the ticked state is a larger, lighter square.

## 0.2.2 (2026-12-18)

Shadows, saved audio settings, smoother terrain detail and a hard test pass over everything since 0.2.0.

### Game Lua API and engine

- **Scatter copies cast shadows**, in the sun's shadow map and in point and spot light shadows (instanced depth
  passes, same culling and `cull_distance` as drawing; a baked sun map includes every copy).
- **First-person arms cast shadows** into the world: ViewModel gained `shadows` (on by default).
- **Audio bus volumes and mutes are saved.** They are remembered between runs in `audio.cfg` in the game's data
  folder (the project's `.saves` folder in the editor): loaded at start, saved shortly after a change and at stop.
  New Lua: `Audio.SaveSettings`, `Audio.LoadSettings`, `Audio.ResetBuses`.
- **Smoother terrain detail changes (geomorphing).** A tile's vertices slide in height onto the next coarser
  level's surface before the level is dropped, so detail levels no longer pop. Works for plain and streamed
  terrains; Direct3D 11 shader written the same way but untested.
- Fixes from the hard test pass: a Smooth brush across a streamed world's region border now matches the same edit on a
  plain map; `Audio.SetBusVolume` ignores NaN; `Scatter.Erase` with a zero or negative radius erases nothing.
- Feature descriptions in the docs, the changelog and the editor now use general engine terms instead of one game's
  wording.

### Website

- A project site for GitHub Pages (`website/`) with the download links for the release.

## 0.2.1 (2026-12-18)

The first milestone of engine work: everything since 0.2.0.

### Editor

- **Scatter brush** (Terrain Tools > "Brush places Scatter copies"): paint trees, grass and rocks on the
  terrain. Density, size range, steepest ground and spacing; Shift removes; one stroke is one undo step.
  Works on the selected entity's Scatter component (or the first one) and saves with the scene.

- **Streamed terrain worlds** (Terrain panel): terrain bigger than memory, such as an 8 x 8 km world. The
  **Regions** section shows the world as a grid (green loaded, blue on disk, orange changed, a white frame where the
  camera is); click a region to fly there. **Create empty world** makes a flat 2 x 2 to 16 x 16 grid of 512 m regions,
  and **Make this terrain region 0, 0 of a world** turns an existing map into one, keeping its ground, holes, paint and
  layers. Brushes, Level, Road, holes and undo work across region borders, and Save writes only the regions that
  changed. The status line shows how many regions are in memory. Importing a heightmap into a world is written as it goes
  and cannot be undone.
- **Level brush** (Terrain tool): a flat plateau at the height where you start the stroke, blending out by Falloff.
  For building sites. Undoable like every brush.
- **Road tool** (Terrain tool): click points along the road, Enter lays it. The ground is levelled along the line
  (with a soft shoulder each side) and a layer is painted on the road. One undo step.
- **Water**: add a `Water` component to an entity (its height is the water's surface).

- **Hole and Fill brushes** in the Terrain tool (shift swaps them). A hole is a whole cell with no ground, for
  dungeon entrances and cave mouths. Undo and redo work, and the terrain's Layer look has a **Surface** name field.
- **Import heightmap** reads 16-bit PNGs and square `.r16`/`.raw` files (World Machine, Gaea and so on) at full
  precision, so slopes no longer show 256-step terraces.

### Game Lua API and engine

- **Mesh colliders that stand still are no longer rebuilt every frame.** A 200 000 triangle level
  cost about 16 ms a frame in `Physics_Sync`; it now costs about 2 ms. A mesh that moves, turns,
  is stretched or changes layer is rebuilt as before.
- New tests (`test_collision`): the character on stairs (plain, stretched, turned, going down),
  steps that are too tall, thin walls at high speed, corners, scaled walls and triangle seams.

- **Pieces: hand-made rooms and vaults for dungeons** (`pieces.lua`). A `.piece` file is a small text map with a legend,
  tags, weight, a rotate flag, min and max counts and doors (connectors; by default every walkable cell on the edge).
  `Grid.stamp(piece, x, y, rot)` places one, and `Grid.generate{ pieces = {...}, count, required, start,
  corridor_max, seed }` assembles a whole level from them, joined door to door, turned in quarter turns, the same
  seed giving the same dungeon. The project's `pieces` setting lists the files to load at start.

- **Mesh colliders that stand still are no longer rebuilt every frame.** A 200 000 triangle level
  cost about 16 ms a frame in `Physics_Sync`; it now costs about 2 ms. A mesh that moves, turns,
  is stretched or changes layer is rebuilt as before.
- New tests (`test_collision`): the character on stairs (plain, stretched, turned, going down),
  steps that are too tall, thin walls at high speed, corners, scaled walls and triangle seams.

- `Scatter.Fill`, `Scatter.FillCircle2`, `Scatter.Add`, `Scatter.Erase`, `Scatter.Clear`, `Scatter.Count`,
  `Scatter.Save`: place copies from code (a town, a forest), given the entity that has the Scatter component.

- **Scatter: instanced drawing of thousands of copies of a model** (`scatter.h`). A Scatter component names a
  model and a `.scatter` file of instances (position, turn, size). Copies are drawn 128 to a draw call with the
  lit model shader, a 32 m chunk at a time, and chunks outside the view or beyond `cull_distance` are skipped.
  Instances are not entities. They do not cast shadows yet. `RenderDraw.instances` draws a mesh many times.
- **Frustum culling.** Models outside the view (and, in shadow passes, outside the light's view) and terrain
  tiles beside or behind the camera are no longer submitted to the GPU. `Scene_SetCulling(false)` turns it off;
  `Scene_CullStats()` says how many models were drawn and skipped (`frustum.h`).

- **Positional 3D audio and volume groups** (`audio.h`). Sounds play on a bus (master, music, sfx, voice,
  ambient, ui) with volumes the player can set (`Audio.SetBusVolume("music", 0.5)`, mute too). A sound with a
  position gets quieter with distance (linear or inverse rolloff between a near and a far distance) and is panned
  by where it is from the listener (an `AudioListener` component, else the main camera).
  `Audio.Play`, `Audio.PlayAt`, `Audio.PlayLoop`, `Audio.Stop`, `Audio.SetPosition`, `Audio.PlayMusic(path, fade)`
  with crossfades, and an **AudioSource** component that plays from an entity and follows it.
  Up to 48 voices at once; the quietest one-shot is reused. No audio device: everything runs, silently.

- **Animation crossfades**: `Animator.Play(entity, clip, fade)` (`Animator_Play` in C) switches clip by blending
  the old pose into the new over `fade` seconds, bone by bone (slerp for rotations), with eased progress. Playing
  the clip that is already playing changes nothing; `Animator.Clip` and `Animator.Fading` tell where it is.
- **Bone sockets**: a `Socket` component (a bone name) pins an entity to a bone of its parent's animated model,
  so a sword or torch follows the hand, and its own children follow it. Works in `Scene_UpdateTransforms` and
  `Scene_WorldMatrix`, including mid-crossfade.
- **First-person view models**: a `ViewModel` component (own field of view) marks an entity and everything under it
  as first person. `Scene_DrawViewModels` draws them after the world with the depth cleared (new
  `Render_ClearDepth`), so arms and weapons never sink into walls. They cast no shadow. Parent them to the camera.
- New `anim_pose.h`: sample, find and blend bones by hand.

- **Terrain streaming** (`terrain.h`, "Streaming"): a `Terrain` can be a world of up to 64 x 64 regions (16 x 16 of
  512 m at 1 m is 8 x 8 km), each its own terrain file beside a small index file (`"format": 3`). Only the regions
  around a point stay loaded (3 x 3 by default, about 40 MB with meshes); they are read on the job system and their
  meshes built a few tiles a frame, so nothing hitches. A coarse far mesh of the whole world fills in beyond them and
  fades into the fog. Every `Terrain_` function works across region borders (`HeightAt`, `NormalAt`, `Raycast`, `IsHole`,
  `SurfaceAt`, brushes, roads, undo). Over a region that is not loaded, queries find nothing (or load it, with
  `Terrain_SetQueryMode`), there is no collider, and characters and bodies stand still instead of falling.
  New: `Terrain_CreateWorld`, `Terrain_MakeWorld` (an old single-file terrain as part of a world), `Terrain_Stream`,
  `Terrain_StreamWait`, `Terrain_StreamSettings`, `Terrain_StreamInfo`, `Terrain_RegionState`, `Terrain_IsDirty`;
  Lua: `Terrain.IsLoadedAt(x, z)`, `Terrain.Regions()`, `Terrain.RegionCells()`. Single-file terrains load and
  behave as before. Saving to another path (autosave) writes only the changed regions.
- **Terrain meshes** are built one level of detail at a time, only for tiles in view, with the CPU copy freed after
  upload: much less memory for big maps, and far fewer draw calls.
- **Water** (`water.h`): a `Water` component draws a see-through, lit sheet (size, tint, opacity) at its entity's
  height. `Water.LevelAt(x, z)`, `Water.Contains(pos)` and `Water.Depth(pos)` tell where the water is (swimming,
  splashes and wading are the game's). Overlapping sheets: the highest wins.
- **Roads and plateaus in C**: `Terrain_ApplyRoad` and the `TERRAIN_BRUSH_LEVEL` brush.
- **Terrain holes**: nothing is drawn in a hole, rays and physics (bodies, characters, sweeps) pass through it.
  `Terrain.IsHole(x, z)`, `Terrain.HoleCount()`; in C also `Terrain_SetHole`/`Terrain_GetHole`. Saved with the terrain
  (a `.holes.raw` next to it, only when there are holes) and in game saves.
- **Ground type under a point**: every layer has a surface name (grass, dirt, rock, sand by default, renamable).
  `Terrain.SurfaceAt(x, z)` gives the name of the strongest layer, `Terrain.LayerAt` its number; both give "" / -1
  over a hole or off the map.
- `Terrain_ImportHeightFile` (C): the importer behind the editor button, no raylib `Image` needed.

## 0.2.0 (2026-12-17)

Everything since 0.1.2.

### Game UI

- **Game UI system** (`gui.h`): Godot-style UI elements that live in the scene as entities (a
  `Control` plus one element component): Label, Button, TextBox, Image, Panel, CheckBox, Slider,
  ProgressBar, and the layout containers Column, Row, Grid, Center and Margin. They are placed by
  anchors and offsets on a Canvas designed at 1280x720 that scales with the window. Layout, input
  and drawing are systems over plain-data components.
- **UI workspace** in the editor, next to 3D and Script (Ctrl+F4): the game's screen at a chosen
  size, where elements are added, picked, dragged, resized and anchored with Godot's presets, with
  snapping, zoom and pan.
- **Lua `UI` table**: `UI.find`, `UI.text`, `UI.set_text`, `UI.show`, `UI.hide`, `UI.visible`,
  `UI.rect`, `UI.focus`, `UI.wants_mouse`, `UI.wants_keyboard`, `UI.pressed`, `UI.create`,
  `UI.connect`, and `on_pressed`, `on_toggled`, `on_text_submitted` and similar callbacks on an
  element's own script. While a TextBox is typed in, the game sees no keys; over a button, no clicks.
- **UI kit additions**: drag and drop, scrolling lists, typewriter text, icons, and tooltips that
  follow the mouse.
- **Template HUDs**: Blank and Third Person build their help text and HUD from UI entities (a coin
  counter and `hud.lua` in Third Person, a help panel with a Hide button in Blank).
- The embedded Inter font moved into the engine (`engine/fonts`).

### Gameplay API (Lua)

- **Physics**: `Physics.raycast`, `Physics.sweep` (sphere and capsule), `Physics.overlap`,
  `Physics.inside`, `Physics.impulse`, `Physics.wake`, `Physics.gravity` and `Physics.set_gravity`,
  with layer masks and options. Trigger colliders call `on_trigger_enter` and `on_trigger_exit` on
  both scripts and emit `trigger.enter` and `trigger.exit` events.
- **Levels**: `Level.load` (keeping chosen entities such as the player), `Level.add`,
  `Level.current`. A level can be a scene file or built by code (`build = fn`). Each level scene can
  bring its own terrain, or none.
- **Saves**: `Save.write`, `Save.read`, `Save.list` and friends for Lua tables (the old file is kept
  as `.bak`), and `Save.game`, `Save.load_game` and `Save.info` for whole games: level, content
  entities, remembered levels, Rng, Clock and your own registered sections.
- **Game core**: `Rng` (seeded, repeatable, with dice rolls and separate streams), `Clock` (real-time
  ticks or turn-based `Clock.advance`, with a job scheduler), `Events` (a named event bus with
  wildcards, `post`, and owners), and `Stats` (named numbers with flat, percent, mult and set
  modifiers, min, max and timed sources).
- **Content registry**: items, monsters and anything else defined as data in `.json` or `.lua`
  files, with kinds, defaults and required fields. `Content.spawn`, `Content.data`, and a
  `ContentRef` component. Levels remember their content, so a monster killed there stays dead.
- **Grid**: tile levels made of entities (`GridCell`): `Grid.set`, `fill`, `box`, `walkable`,
  `opaque`, `los`, text maps with `Grid.load_map`, and generated dungeons with `Grid.generate` and
  `Grid.build`.
- **Inventory, Dialogue and Shop**: the rules for an inventory, branching dialogue with flags and
  conditions, and a store, with no UI in them, plus **Widgets**: a window, an item grid, a scroll
  list, a typed-out dialogue box, a tooltip and a shop screen.
- **Path and AI**: A* (`Path.find`, `Path.reachable`) and state-machine AI that thinks in real time
  or in turns, with the behaviours hunter, patrol, flee and ranged.
- **Input**: `Input.SetMouseLocked` and `Input.MouseLocked`. The Third Person template locks the
  mouse while playing; Tab frees it for the UI and a click takes it back.

### Rendering

- Up to **64 point, spot and area lights** at once (the nearest are used; was 16).
- **Shadows for point and spot lights**, off by default and switched on per light with
  `cast_shadows` (a shared atlas of depth maps: a spot light takes one tile, a point light six).

### Editor

- **Tile paint tool** for the game's Grid: a palette from the project's content files, paint, erase
  and rectangle modes, rotation, floors, and a cell size kept in `project.json`. One undo step per
  stroke.
- **New project page**: pick Blank or Third Person; each template is a folder in
  `editor/templates/projects`.
- The Start page forgets recent projects whose folder no longer exists, and checks again while it
  is open. It resizes with the window and scrolls.
- **Export** builds the game program when it is missing, and exported games load their scene and
  scripts from the `.pak`.

### Source layout

- `engine/src` and `editor/` are split into one folder per part (engine: core, ecs, assets, io,
  graphics, physics, scripting, gui, gameplay, runtime, world; editor: app, undo, scene, assets,
  viewport, script, ui). Each has a README listing its folders. Public headers stay in
  `engine/include/engine/`, so games include them as before.

### Fixed

- Events stopped calling handlers after the first 256 of one event.
- Loading a saved game in the start scene made duplicate content entities.
- A level built by code kept the previous level's terrain.
- `UI.pick` picked elements that ignore the mouse, so drag and drop never dropped; a drag ate the
  next click. `UI.mouse` returns nil outside the game view.
- `Grid.load_map` treated a one-line map as a file name.
- Scroll lists passed the wrong row index, dialogue choices went to the newest dialogue box, and
  item counts were hidden under their icons.
- The editor could swap out, lose the undo of, or save the edited terrain during Play.
- MSVC builds of `content.c` and `rng.c`.

- Deleting in the Files panel no longer crashes the list, and Delete must be confirmed on the same
  selection.
- A character sliding or being pushed out of a collider no longer keeps that speed as running speed,
  and the camera follows stair steps smoothly.
- Exported Lua games failed to start because the packed scene was looked up on disk.
- CMake: the embedded font is listed once as a configure input (Ninja error "defined as an output
  multiple times").

## 0.1.2

- **One version number**: set once in `project(EndBullet VERSION ...)` and shown in the editor's
  title, start screen and Help > About, logged at startup, and printed by `--version` (also in
  exported games).
- **Crash reports that are never silent** (`crash.h`): the editor and exported games write
  `log.txt` and, on a crash, `crash-<date>.txt` (version, system, backtrace, end of the log) and
  show a dialog saying where it is. A game also shows its first Lua error in a dialog.
  `ebeditor --crash-test` crashes on purpose.
- A larger message buffer in `crash.c` for GCC's Release truncation check.

## 0.1.1

Linux packages (`.deb`, Arch `PKGBUILD`, AppImage, tar.gz) in the tag release, and a local MSVC
build script (`packaging/windows/build-msvc.sh`). See the
[releases page](https://github.com/Greddode/EndBullet/releases) for earlier versions.
