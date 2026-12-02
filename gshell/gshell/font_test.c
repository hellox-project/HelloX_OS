// font_test.c - TrueType font rendering test for HelloX gshell
//
// Tests the stb_truetype-based font rendering system.
// Uses Ubuntu Mono for clean terminal rendering.

#include "gshell.h"
#include "render.h"
#include "ttf_font.h"
#include <string.h>
#include <stdlib.h>

extern void draw_string(int x, int y, const char* str,
                         unsigned char fg_r, unsigned char fg_g, unsigned char fg_b,
                         unsigned char bg_r, unsigned char bg_g, unsigned char bg_b);

void font_test_render(void) {
    // No-op: font_test only validates init
}

int font_test_init(void) {
    return ttf_init();
}
