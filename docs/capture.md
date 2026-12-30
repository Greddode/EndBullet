# Capturing video

Render a game to a numbered picture sequence at a fixed step, with the interface left out. The footage is smooth however heavy the scene is, because the game does not run in real time: every picture is exactly one step of the clock later than the one before. Camera paths (a [timeline](timeline.md)), animation, particles and physics play out the same on a weak computer and a strong one, and the same on every run.

## From the game's program

Set environment variables before starting the game (the exported program, or `ebplayer` in a project folder). No code is needed.

| Variable | Meaning |
| --- | --- |
| `EB_CAPTURE` | The folder for the pictures. Turns capture on |
| `EB_CAPTURE_FPS` | Pictures per second of video, 1 to 240 (default 30) |
| `EB_CAPTURE_SECONDS` | How many seconds to record; the game then closes by itself. Without it, until you close the game |
| `EB_CAPTURE_SIZE` | The picture size, for example `3840x2160`. The game is drawn into a picture of that size, so it may be larger than your screen; the window shows a small copy. Without it the pictures are the window's size |
| `EB_CAPTURE_SCALE` | Supersampling, 1 to 4 (default 1). Each picture is drawn that many times as wide and high, then averaged down: smooth edges, calm leaves and fences, no shimmer. 2 is a big step up for 4 times the drawing; 4K at 2 draws 8K, which needs about 1 GB of graphics memory |
| `EB_CAPTURE_UI` | `1` keeps the game's own UI in the pictures (it is left out by default) |

```
EB_CAPTURE=shots/flythrough EB_CAPTURE_FPS=30 EB_CAPTURE_SECONDS=40 EB_CAPTURE_SIZE=3840x2160 EB_CAPTURE_SCALE=2 ./MyGame
```

Pictures are named `frame_000001.png`, `frame_000002.png` and so on. Play a timeline that moves the camera (a `Timeline` component on an entity starts with the game) and the whole flythrough is in the folder.

## Into a video

DaVinci Resolve opens a picture sequence as one clip: import the first picture with "Image Sequence" ticked, then set the clip's frame rate to the one you recorded at. With ffmpeg:

```
ffmpeg -framerate 30 -i frame_%06d.png -c:v libx264 -pix_fmt yuv420p -crf 14 flythrough.mp4
```

## From code

```c
App_CaptureStart("shots/intro", 30, 12, true);   // folder, pictures a second, seconds (0: until stopped), hide the UI
App_CaptureSize(3840, 2160, 2);                  // optional: size (0, 0: the window's) and supersampling
App_CaptureStop();
App_Capturing();  App_CaptureFrames();
```

## Good to know

- Without a size the pictures are the window's, and nothing is written, and the game waits, while you resize it. With a size they are always that size, whatever the window does. At most 16384 pixels each way (times the supersampling) and what your graphics card has room for.
- A picture drawn this way has no multisampled edges of its own: use supersampling (and the temporal smoothing of a `PostFx`) instead.
- Drawing takes as long as it takes: a heavy scene captures slowly, but the video is smooth.
- Turn the sound off (`EB_MUTE=1`) while recording, and add sound in the video editor.
- Not in the editor's Play mode: use the game's program.

## A camera that flies along a curve

Give the camera entity a **CameraRail** component (Inspector > Add component) and set **Path** to an entity that holds a `Spline` (right-click > create a spline in the Scene panel, then shape it with its points and handles). Keep the camera at the top of the hierarchy, not inside another entity.

| Field | Meaning |
| --- | --- |
| Path | The entity with the Spline |
| Look at | An entity to keep in view (a tower, a hero). Empty: the camera looks the way the curve goes |
| Duration | Seconds for the whole curve |
| Time | Seconds flown so far. A timeline can animate it (a property track on `CameraRail`, field `time`) with your own pacing, and then switch **Playing** off |
| Playing, Loop | Flies by itself when the game starts; stops at the end unless it loops |
| Ease | Linear, Ease in, Ease out, Ease in-out: how the speed changes over the flight |
| Height | Metres above the curve |
| Look ahead | With nothing to look at, the camera looks this far ahead on the curve: more gives wider, calmer turns |

The flight is the same every time, and with capture it is smooth whatever the scene costs. Put the Spline's points where the shot goes, add a few to bend it, and use the Look at entity to keep a building framed while the camera circles it. Camera moves can also be done on a [timeline](timeline.md), where they go straight between keys.
