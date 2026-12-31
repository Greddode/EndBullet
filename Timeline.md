# Timeline

A timeline plays cutscenes, camera moves and timed events without code. It is a `.timeline` file made of **tracks**
that run along one clock, and a **Timeline** component that plays the file on an entity. It works the same in 3D and
2D scenes.

To try it, right click in Files and choose **New timeline**, or double-click a `.timeline` file. The **Timeline** panel
opens under the viewport. It is closed until a timeline is opened, like the Graph and Sprite Sheet panels.

## The tracks

| Track | What it does |
|---|---|
| **Property** | moves one field of one entity's component between keys: a Transform's position, rotation or scale, a Light's intensity, a Sprite's tint, a Camera's field of view. Any reflected number, vector, colour or on/off field works |
| **Event** | sends a name to the entity's script at its time (`on_timeline_event(name)`) |
| **Audio** | plays a sound at its time, on a bus, at a volume |
| **Animation** | starts a clip on the target's Animator (3D) or SpriteAnimator (2D) at its time, with a crossfade |
| **Camera cut** | makes the named entity's Camera or Camera2D the main one from that time on |

A property key has a value and an **ease** for the stretch up to the next key: linear, step (hold, then jump), ease in,
ease out or ease in-out. Rotations are written as angles in degrees. On/off and choice fields hold their value until the
next key instead of blending.

A track's **target** is the `Name` of an entity. It is looked for under the entity that has the Timeline first, then in
the whole scene. An empty target, or `self`, is the entity that has the Timeline.

## Playing it

Add a **Timeline** component (Add component in the Inspector) to any entity and set its `asset` to the file.

| Field | What it does |
|---|---|
| `asset` | the `.timeline` file |
| `speed` | 1 is normal; 2 is twice as fast |
| `playing` | starts when the game does. Turn it off for a cutscene that a script starts |
| `restore` | when it ends or is stopped, what it changed (properties and camera cuts) goes back as it was |

What a timeline sets at a moment depends only on that moment, so it can be paused, jumped and scrubbed. Events, sounds and
animation starts happen as time passes them, never when time is set: jumping over an event does not send it.

From scripts (Lua, JavaScript, Python, C++ and Rust):

```lua
Timeline.Play(self.entity, true)        -- from the start; false continues where it was paused
Timeline.Pause(self.entity)
Timeline.Seek(self.entity, 2.5)         -- the world is set to that time on the next update
Timeline.Stop(self.entity)              -- back to the start
if Timeline.Finished(self.entity) then ... end
local t = Timeline.Time(self.entity)

function Cutscene.on_timeline_event(self, name)   -- an Event track key
    if name == "door_open" then Audio.Play("assets/door.wav", "sfx", 1) end
end
function Cutscene.on_timeline_end(self) end       -- a timeline that does not loop reached its end
```

## The panel

- **Scrub** by dragging the ruler. With **Preview** on, the scene shows that moment. Nothing is changed for good: the scene
  is put back when the playhead moves, when the panel is hidden, before the scene is saved, and when Play starts.
  While previewing, the animated fields follow the timeline, so turn Preview off to edit them by hand.
- **>** plays the preview from the playhead and **|<** goes back to 0. The left and right arrow keys step by 0.05 s.
- **Add track** lists Move, Rotate and Scale for the selected entity, then Property, Event, Audio, Animation and
  Camera cut. A property track's component and field are chosen from the lists below the tracks.
- **Double-click** an empty spot in a track, or press **Key at playhead**, to add a key. Drag a key to move it; select
  it to edit its time, value, ease, text and amount below. **Delete** removes the selected key.
- **Record**: with Preview and Record on, change an animated field in the scene (drag the gizmo, type in the Inspector)
  and a key is set there at the playhead. **Key from scene** does the same for the selected key.
- Ctrl and the wheel zoom the ruler, Shift and the wheel (or a sideways wheel) scroll it, the wheel alone scrolls the tracks.
  The dot at the right of a track's name mutes it.
- Ctrl+Z and Ctrl+Y undo and redo timeline edits with everything else. The file is saved with the project (Ctrl+S) or by
  the **Save** button.

## The file

A `.timeline` is plain text (JSON) with keys in time order, so it diffs and merges well:

```json
{
  "length": 6,
  "loop": false,
  "tracks": [
    { "kind": "property", "name": "Platform rises", "target": "Platform", "component": "Transform", "field": "position",
      "width": 3, "keys": [ { "t": 0, "v": [262, 1.2, 241.5] }, { "t": 3, "v": [262, 6, 241.5], "ease": "inout" } ] },
    { "kind": "event", "keys": [ { "t": 3, "text": "platform_up" } ] },
    { "kind": "audio", "bus": "sfx", "keys": [ { "t": 0.25, "text": "assets/sounds/rumble.wav", "amount": 0.8 } ] },
    { "kind": "camera", "keys": [ { "t": 0, "text": "Player Camera" }, { "t": 1.5, "text": "Cutscene Camera" } ] }
  ]
}
```

A timeline holds up to 24 tracks of 64 keys each. Exported games include the `.timeline` files they use.

## Limits

- Property tracks animate a component's own number, vector, colour and on/off fields, not fields inside nested structs.
- A target is found by name, so give animated entities different names.
- An Animation track starts clips as time passes them; in the editor's preview it poses the target at the clip's time
  instead, and a sprite's frame is shown too.

![The Timeline panel under the viewport](timeline-panel.png)

![The Add track menu](timeline-add-track.png)
