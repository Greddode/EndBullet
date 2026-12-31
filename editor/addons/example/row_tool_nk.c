// Nuklear's code for the row_tool add-on: an add-on compiles its own copy, with the editor's settings (ui/nk_config.h).
// nk_config.h asks for one number-to-text function, EbNk_Dtoa, which the editor defines for itself, so the add-on does too.
#include <stdio.h>
char *EbNk_Dtoa(char *s, double n) { snprintf(s, 64, "%g", n); return s; }   // 64 is Nuklear's number buffer
#define NK_IMPLEMENTATION
#include "ui/nk_config.h"
