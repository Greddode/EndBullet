#ifndef MODEL_DRAW_H
#define MODEL_DRAW_H
// Drawing a loaded raylib Model (the engine's model asset in memory) through eb_render.
#include "engine/render.h"

// Each mesh with its material's diffuse colour (times tint) and diffuse map (into the shader's
// main texture). shader {0}: an unlit one (texture * colour * vertex colour).
void ModelDraw(const Model *m, Matrix world, Color tint, RenderShader shader);
void ModelDraw_Shutdown(void);

#endif
