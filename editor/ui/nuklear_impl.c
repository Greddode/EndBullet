// Nuklear and sokol_nuklear (vendored in third_party/) are compiled here, once, for the
// whole editor. The file builds without warning flags: the code is not ours to change.
#define NK_IMPLEMENTATION
#include "ui/nk_config.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#define SOKOL_NUKLEAR_IMPL
#include "sokol_nuklear.h"

#include <stdio.h>
#include <string.h>

// Fixed-point with trailing zeros removed, as Nuklear's (it trims decimals itself), and
// never more than its NK_MAX_NUMBER_BUFFER
char *EbNk_Dtoa(char *s, double n) {
    snprintf(s, NK_MAX_NUMBER_BUFFER, "%.6f", n);
    char *dot = strchr(s, '.');
    if (dot) {
        char *end = s + strlen(s) - 1;
        while (end > dot && *end == '0') *end-- = '\0';
        if (end == dot) *end = '\0';
    }
    return s;
}

// The UI scale can change while the editor runs (Settings): sokol_nuklear reads this for
// mouse positions and drawing
void EbNk_SetScale(float scale) { _snuklear.desc.dpi_scale = scale; }
