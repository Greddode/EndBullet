#ifndef MATERIAL_PREVIEW_H
#define MATERIAL_PREVIEW_H
// The picture of a material at the top of its settings in the Inspector, and beside a shader graph: drag it to turn the shape.
#include "ui/nk_config.h"

typedef enum { PREVIEW_INSPECTOR, PREVIEW_GRAPH, PREVIEW_PLACES } PreviewPlace;
void MaterialPreview_Draw(struct nk_context *ctx, PreviewPlace place, const char *rel, bool moves);   // moves: drawn all the time (a shader that uses the time)
void MaterialPreview_Changed(void);                                   // the material looks different now
void MaterialPreview_Render(void);                                    // before the viewport: draws it again if it has to
void MaterialPreview_Clear(void);                                     // another project, or the editor closes
#endif
