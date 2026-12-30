#ifndef MATERIAL_PREVIEW_H
#define MATERIAL_PREVIEW_H
// The picture of a material at the top of its settings in the Inspector: drag it to turn the shape.
#include "ui/nk_config.h"

void MaterialPreview_Draw(struct nk_context *ctx, const char *rel);   // in the Inspector, while a .mat is shown
void MaterialPreview_Changed(void);                                   // the material looks different now
void MaterialPreview_Render(void);                                    // before the viewport: draws it again if it has to
void MaterialPreview_Clear(void);                                     // another project, or the editor closes
#endif
