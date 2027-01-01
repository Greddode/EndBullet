#ifndef ENGINE_LOADING_H
#define ENGINE_LOADING_H
#include <stdbool.h>
#include "raylib.h"

// The loading screen: shown while a big scene or level is read in slices, so the window keeps answering and the
// player sees how far it is. The engine draws a plain one (a background, a title, a bar, what it is doing, a tip);
// a game changes its look with Loading.style{...} in Lua or the "loading_title", "loading_tip", "loading_image",
// "loading_background", "loading_accent" and "loading_text" (colours as "#rrggbb") settings in project.json, or
// hides it with Loading.style{ hide = true }. A scene file under 256 KB loads at once, with no screen.
//
// A host does:  Loading_Begin("Forest");  then, each frame until done:  Loading_Update(fraction, detail);
// Loading_Draw(w, h) over the frame;  and at the end Loading_End(). Game levels and the editor do this themselves.

typedef struct {
    char  title[96];          // big text in the middle ("" = the name of what is loading)
    char  tip[256];           // one line of small text near the bottom
    char  image[128];         // a picture behind everything, project-relative ("" = none); it is stretched to fill
    char  font[128];          // a font file ("" = the built-in one)
    Color background, accent, text;
    bool  hide;               // draw nothing: the game shows its own
} LoadingStyle;

void          Loading_Begin(const char *name);           // name: what is loading, shown when the style has no title
void          Loading_Update(float fraction, const char *detail);   // fraction 0 to 1
void          Loading_End(void);
bool          Loading_Active(void);
float         Loading_Progress(void);                    // 0 to 1, as last set
const char   *Loading_Detail(void);
const char   *Loading_Name(void);
double        Loading_Elapsed(void);                     // seconds since Begin (0 when not loading)
LoadingStyle *Loading_Style(void);                       // editable; reset to the default by Loading_ResetStyle
void          Loading_ResetStyle(void);
// Draws the screen (nothing when not active or hidden). The bar eases toward the progress, so it never jumps.
void          Loading_Draw(int width, int height, float dt);

#endif
