# Capturing video

Render a game to a numbered picture sequence at a fixed step, with the interface left out. The footage is smooth however heavy the scene is, because the game does not run in real time: every picture is exactly one step of the clock later than the one before. Camera paths (a [timeline](timeline.md)), animation, particles and physics play out the same on a weak computer and a strong one, and the same on every run.

## From the game's program

Set environment variables before starting the game (the exported program, or `ebplayer` in a project folder). No code is needed.

| Variable | Meaning |
| --- | --- |
| `EB_CAPTURE` | The folder for the pictures. Turns capture on |
| `EB_CAPTURE_FPS` | Pictures per second of video, 1 to 240 (default 30) |
| `EB_CAPTURE_SECONDS` | How many seconds to record; the game then closes by itself. Without it, until you close the game |
| `EB_CAPTURE_SIZE` | The picture size, for example `1920x1080`, a window of exactly that size. The window must fit on the screen |
| `EB_CAPTURE_UI` | `1` keeps the game's own UI in the pictures (it is left out by default) |

```
EB_CAPTURE=shots/flythrough EB_CAPTURE_FPS=30 EB_CAPTURE_SECONDS=40 EB_CAPTURE_SIZE=1920x1080 ./MyGame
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
App_CaptureStop();
App_Capturing();  App_CaptureFrames();
```

## Good to know

- The pictures are the window's size, taken from the screen, so the window has to fit on the screen. While it is not yet that size, or if you resize it, nothing is written and the game waits.
- Drawing takes as long as it takes: a heavy scene captures slowly, but the video is smooth.
- Turn the sound off (`EB_MUTE=1`) while recording, and add sound in the video editor.
- Not in the editor's Play mode: use the game's program.
- Camera moves on a timeline go in straight lines between keys, eased: add keys on bends.
