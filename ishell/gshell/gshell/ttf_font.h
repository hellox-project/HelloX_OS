// ttf_font.h - TrueType font rendering API for HelloX gshell
//
// Wraps stb_truetype.h with a simple C interface.
// Font file is loaded from filesystem (font.ttf, Ubuntu Sans Mono).
// Requires FPU to be initialized before use.

#ifndef __TTF_FONT_H__
#define __TTF_FONT_H__

#ifdef __cplusplus
extern "C" {
#endif

// ================================================================
// Font metrics (configurable)
// ================================================================

// Current font pixel height for display
#define TTF_FONT_PIXEL_HEIGHT  23

// Max glyph dimensions (for buffer allocation)
#define TTF_GLYPH_MAX_W        32
#define TTF_GLYPH_MAX_H        40

// ================================================================
// Initialization
// ================================================================

// Initialize the TTF font system.
// Loads font file from filesystem path \font.ttf
// Returns 0 on success, -1 on failure.
int ttf_init(void);

// Shutdown: free font data
void ttf_shutdown(void);

// ================================================================
// Metrics
// ================================================================

// Get the font height in pixels (ascent + descent)
int ttf_get_font_height(void);

// Get the baseline offset (ascent * scale, in pixels).
// This is the distance from the row top to the typographic baseline.
// Pass row_top_y + ttf_get_baseline() as the 'y' to draw_utf8_string.
int ttf_get_baseline(void);

// Get the advance width for a Unicode codepoint
int ttf_get_char_advance(int unicode_codepoint);

// ================================================================
// Rendering
// ================================================================

// Render a Unicode codepoint to a 8bpp grayscale bitmap.
// The bitmap is allocated and must be freed with ttf_free_bitmap().
// Returns 0 on success, -1 on failure (glyph not found, etc.)
int ttf_render_glyph(int unicode_codepoint,
                     unsigned char** out_bitmap,
                     int* out_w, int* out_h,
                     int* out_xoff, int* out_yoff);

// Free a bitmap allocated by ttf_render_glyph
void ttf_free_bitmap(unsigned char* bitmap);

// ================================================================
// Query
// ================================================================

// Returns 1 if TTF system is initialized and ready, 0 otherwise
int ttf_is_ready(void);

// Check if a glyph (Unicode codepoint) exists in the loaded font.
// Returns 1 if the glyph exists, 0 if not (or if font not loaded).
int ttf_has_glyph(int unicode_codepoint);

#ifdef __cplusplus
}
#endif

#endif // __TTF_FONT_H__
