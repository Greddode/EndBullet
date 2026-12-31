# Smooth edges, exposure, areas, colour tables and flares

All of these are settings of a `PostFx` (right-click > "Create post-processing"). Occlusion, focus, screen reflections, sun rays and motion blur are in [Depth and Screen Effects](Depth-and-Screen-Effects), mist in [Mist](Mist).

## Smooth edges

A scene with a `PostFx` is drawn into an image of its own, without the window's smoothing. **Antialiasing** takes its place:

| Setting | What it does |
|---|---|
| Auto | Edges; nothing with a flat (orthographic) camera, so that pixel art stays crisp |
| None | Off |
| Edges | Finds jagged edges in the finished picture and softens them. Cheap |
| Temporal | Draws each frame a part of a pixel further and puts several together. The smoothest, and it calms leaves, fences and shiny bumps that flicker |

Temporal follows the camera and models that move. It does not know how limbs move inside an animation, so a fast arm is a little softer. The quality setting `antialiasing` limits it: 0 none, 1 at most Edges, 2 all.

## Automatic exposure

Like an eye: a dark cave gets brighter after a moment, and stepping out into the sun is dazzling at first.

| Field | What it does |
|---|---|
| Auto exposure level | The brightness the middle of the picture is brought to |
| Auto exposure min, max | How far it may darken and brighten. A lower max keeps the night dark |
| Auto exposure speed | How fast. Getting used to light is quicker than getting used to the dark |

**Exposure** still multiplies the result. When the picture cuts to another view, it adapts at once.

## Effect areas

Another look for a room, a cave or a swamp. Right-click where it should be > **Create effect area here**: a box with a `PostFxArea` and a `PostFx` that starts as a copy of the scene's. Change that one. It applies while the camera is in the box, and comes in over **Blend** metres inside the sides.

- Numbers and colours are mixed on the way in. An effect that only one side has fades in or out. Tone mapping curves and colour tables cross over too.
- A `PostEffect` on the same entity (a tint, grain, your own shader) also belongs to the area.
- Where areas overlap, the one with the higher **Order** lies over the other.
- An area needs no `PostFx` elsewhere in the scene. `PostFx` components without an area work as before.
- In the editor, areas go by the editor's camera: fly in to see it.

## Colour tables

**Lut** gives the picture the colours of a grade made in another program. Two kinds of file work:

- a `.cube` file with a 3D table of up to 65 colours a side, for display colours (Rec.709 or sRGB, 0 to 1);
- a picture of the table: 256 x 16, 1024 x 32, or a 512 x 512 square. Take a neutral one, put it in a corner of a screenshot, grade the screenshot in a paint program and cut the table out again.

It is applied after tone mapping. **Lut amount** mixes it with the ungraded picture. The file is read again when it changes.

## Lens flares

Switch on **Flares**. The sun (the Directional light) then has one. A lamp gets one when its `Light` has a **Flare** above 0; the eight nearest are drawn, and spot and area lights only from the front. A flare goes when something solid stands before the light.

| Field | What it does |
|---|---|
| Flares intensity | All of it |
| Flares ghosts | The discs and the ring across the picture |
| Flares streak | A line of light to both sides, as wide film lenses give |

The quality setting `flares` switches them off on slow computers; Low does so at first.
