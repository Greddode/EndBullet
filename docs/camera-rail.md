# Camera on a curve

A camera that flies along a curve, for flythroughs, intros and film shots. The flight is the same on every run.

Give the camera entity a **CameraRail** component (Inspector > Add component) and set **Path** to an entity that holds a `Spline` (create one, then shape it with its points and handles). Keep the camera at the top of the hierarchy, not inside another entity. Press Play: the camera flies the curve.

| Field | Meaning |
| --- | --- |
| Path | The entity with the Spline |
| Look at | An entity to keep in view (a tower, a hero). Empty: the camera looks the way the curve goes |
| Duration | Seconds for the whole curve |
| Time | Seconds flown so far. A [timeline](timeline.md) can animate it (a property track on `CameraRail`, field `time`) with your own pacing; then switch **Playing** off |
| Playing, Loop | Flies by itself when the game starts; stops at the end unless it loops |
| Ease | Linear, Ease in, Ease out, Ease in-out: how the speed changes over the flight |
| Height | Metres above the curve |
| Look ahead | With nothing to look at, the camera looks this far ahead on the curve: more gives wider, calmer turns |

Put the Spline's points where the shot goes, add a few to bend it, and use **Look at** to keep a building framed while the camera circles it. Timeline camera moves go in straight lines between keys; a rail gives smooth curves.

It works while the game runs (Play in the editor, or the game's program), not in the editor's own view. A camera with a `FollowCamera` follows its character instead.
