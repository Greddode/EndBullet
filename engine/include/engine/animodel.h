#ifndef ENGINE_ANIMODEL_H
#define ENGINE_ANIMODEL_H
#include <stdbool.h>
#include <raylib.h>

// Animated models: a 3D model file (.glb / .gltf) with its skeleton and animation clips,
// loaded once and shared by everything that draws it. Forty deer use one deer model.
//
// A model does not remember which clip is playing or how far along it is: that belongs to
// whoever draws it (one deer is grazing while another runs). The caller keeps a clip number
// and a time, and passes them to AnimationModel_Draw every frame.
//
//   AnimationModel_Load      load a file (the same path twice gives the same model); NULL if missing
//   AnimationModel_FindClip  a clip's number from its name ("Walk"), -1 if the file has none
//   AnimationModel_Draw      pose the model at that moment of that clip and draw it (inside BeginMode3D)
//
// The loader reads the skeleton and the clips' bone poses from the file itself, because
// raylib handles a skeleton whose parent node is turned or scaled (FBX exports often have a
// 100x scale and a -90 degree turn there) badly, and differently in 5.5 and 6.x. It works
// in the skeleton's own space and puts the parent's turn back when drawing. It also
// converts glTF material colours (stored linear) to screen colours. Works with raylib 5.5
// and 6.x.

typedef struct AnimationModel AnimationModel;      // opaque: the engine owns it

AnimationModel  *AnimationModel_Load(const char *path);
void        AnimationModel_UnloadAll(void);

int         AnimationModel_ClipCount(const AnimationModel *m);
int         AnimationModel_FindClip(const AnimationModel *m, const char *name);
float       AnimationModel_ClipLength(const AnimationModel *m, int clip);     // seconds (0 if no such clip)
const char *AnimationModel_ClipName(const AnimationModel *m, int clip);       // "" if no such clip
BoundingBox AnimationModel_Bounds(const AnimationModel *m);                   // rest pose, in the model's units

// Draw the model posed 'time' seconds into 'clip' (-1 = the rest pose). With 'loop' the clip
// repeats; without, it stops on its last frame (a death). 'transform' places it in the world
// (scale, turn, position); 'tint' multiplies its colours (daylight, a red hurt flash).
void        AnimationModel_Draw(AnimationModel *m, int clip, float time, bool loop, Matrix transform, Color tint);

#endif