# Texture streaming

An asset pack can hold hundreds of 4096 x 4096 pictures. Kept whole, one takes 21 MB on the graphics card as compressed blocks with its mipmaps (85 MB uncompressed). A wall on the far side of the map does not need it: it covers a few pixels.

Streaming keeps each picture as sharp as what shows it needs, and no sharper. It is on by default (`texture_streaming`, see `docs/graphics-quality.md`).

## How it works

1. A picture larger than 256 pixels is made ready once (compressed, with mipmaps) and kept as a `.dds` file in `.ebcache/`, or next to the picture in an exported game. The file holds the largest level first, so a smaller version is a read of its end.
2. A picture first appears at 64 pixels. While a frame is drawn, each model works out how many pixels across its pictures are on the screen: how large the model is there, how far its picture is stretched over it (from the model's own texture coordinates, so a picture shared by many parts of a model, like a trim sheet, is counted right), and how often the material repeats it.
3. A few times a second each picture is given the smallest level that is still as sharp as that. A sharper level is read on another thread and sent to the graphics card, a few megabytes a frame. A picture nothing needs keeps its level for a few seconds, and goes back to 64 pixels after five.
4. With `texture_budget` set, the pictures together never take more than that many megabytes. The largest ones give way first, those nothing shows before the others.

`texture_size` (and a picture's own `max_size`) still set the largest level a picture can have.

## What to know

- Only pictures of materials are streamed. Small pictures (256 pixels or less), sky pictures, particle pictures and pictures without a cache file are loaded whole. They do not count in `texture_budget`.
- A picture that comes into view shows for a moment at 64 pixels, then sharpens. The same happens in a reflection or a shadow pass that shows something the camera does not.
- Far-away pictures of scattered models (forests) keep at least 512 pixels for their flat pictures.
- A picture inside an exported pack is read on the main thread, one a frame.
- Switch `texture_streaming` off in a level to load everything whole, as before.
- `bench_streaming` (a program built with the engine) checks all this with made-up pictures.
