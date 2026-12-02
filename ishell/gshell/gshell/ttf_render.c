// ttf_render.c - High-level TTF font rendering on framebuffer
//
// Provides draw_char(), draw_string(), and draw_utf8_string() using
// the TrueType font system from ttf_font.c.
//
// All drawing renders to the linear framebuffer via put_pixel(),
// using alpha blending from 8bpp grayscale glyph bitmaps.

// ================================================================
// Implementation note: stb_truetype.h produces 8bpp anti-aliased
// bitmaps. A value of 0 = transparent, 255 = fully opaque.
// For each pixel in the rendered glyph:
//   pixel_brightness = bitmap[y * stride + x]
//   final_r = (foreground_r * brightness + background_r * (255 - brightness)) / 255
//   final_g = (foreground_g * brightness + background_g * (255 - brightness)) / 255
//   final_b = (foreground_b * brightness + background_b * (255 - brightness)) / 255
// ================================================================

#include "gshell.h"
#include "render.h"
#include "ttf_font.h"
#include "font.h"     // for CHAR_STEP_X
#include <string.h>
#include <stdlib.h>

// ================================================================
// Forward declarations
// ================================================================

// ================================================================
// Internal: render a single codepoint at baseline position
// ================================================================

// Low-level: blend a grayscale glyph bitmap onto framebuffer at (x,y)
static void blend_glyph(int x, int y,
                        const unsigned char* bitmap, int w, int h,
                        unsigned char fg_r, unsigned char fg_g, unsigned char fg_b,
                        unsigned char bg_r, unsigned char bg_g, unsigned char bg_b);

// ================================================================
// Public API
// ================================================================

void draw_char(int x, int y, unsigned char ch,
               unsigned char fg_r, unsigned char fg_g, unsigned char fg_b,
               unsigned char bg_r, unsigned char bg_g, unsigned char bg_b) {
    unsigned char* bitmap = NULL;
    int w, h, xoff, yoff;

    if (!ttf_is_ready()) return;

    // Render the character
    if (ttf_render_glyph((int)ch, &bitmap, &w, &h, &xoff, &yoff) != 0) {
        return;
    }

    // Blend onto framebuffer with sub-pixel offset compensation
    blend_glyph(x + xoff, y + yoff, bitmap, w, h,
                fg_r, fg_g, fg_b, bg_r, bg_g, bg_b);

    ttf_free_bitmap(bitmap);
}

void draw_string(int x, int y, const char* str,
                 unsigned char fg_r, unsigned char fg_g, unsigned char fg_b,
                 unsigned char bg_r, unsigned char bg_g, unsigned char bg_b) {
    int cur_x = x;

    if (!ttf_is_ready() || !str) return;

    while (*str) {
        unsigned char ch = (unsigned char)*str;
        draw_char(cur_x, y, ch, fg_r, fg_g, fg_b, bg_r, bg_g, bg_b);
        cur_x += ttf_get_char_advance((int)ch);
        str++;
    }
}

void draw_utf8_string(int x, int y, const char* str,
                      unsigned char fg_r, unsigned char fg_g, unsigned char fg_b,
                      unsigned char bg_r, unsigned char bg_g, unsigned char bg_b) {
    int cur_x = x;
    int codepoint;
    unsigned char advance;

    if (!ttf_is_ready() || !str) return;

    while (*str) {
        unsigned char b = (unsigned char)*str;

        if (b < 0x80) {
            // ASCII (1 byte)
            codepoint = (int)b;
            advance = 1;
        } else if ((b & 0xE0) == 0xC0) {
            // UTF-8 2-byte sequence
            if ((str[1] & 0xC0) != 0x80) { str++; continue; }
            codepoint = ((int)(b & 0x1F) << 6) | (int)(str[1] & 0x3F);
            advance = 2;
        } else if ((b & 0xF0) == 0xE0) {
            // UTF-8 3-byte sequence (CJK range)
            if ((str[1] & 0xC0) != 0x80 || (str[2] & 0xC0) != 0x80) { str++; continue; }
            codepoint = ((int)(b & 0x0F) << 12) |
                        ((int)(str[1] & 0x3F) << 6) |
                        (int)(str[2] & 0x3F);
            advance = 3;
        } else if ((b & 0xF8) == 0xF0) {
            // UTF-8 4-byte sequence
            if ((str[1] & 0xC0) != 0x80 || (str[2] & 0xC0) != 0x80 || (str[3] & 0xC0) != 0x80) { str++; continue; }
            codepoint = ((int)(b & 0x07) << 18) |
                        ((int)(str[1] & 0x3F) << 12) |
                        ((int)(str[2] & 0x3F) << 6) |
                        (int)(str[3] & 0x3F);
            advance = 4;
        } else {
            str++;
            continue;
        }

        // Render the Unicode codepoint with stbtt
        unsigned char* bitmap = NULL;
        int w, h, xoff, yoff;

        if (ttf_render_glyph(codepoint, &bitmap, &w, &h, &xoff, &yoff) == 0) {
            blend_glyph(cur_x + xoff, y + yoff, bitmap, w, h,
                        fg_r, fg_g, fg_b, bg_r, bg_g, bg_b);
            ttf_free_bitmap(bitmap);
        }

        cur_x += ttf_get_char_advance(codepoint);
        str += advance;
    }
}

// ================================================================
// Remaining stub functions (kept for compatibility, redirected to TTF)
// ================================================================

// cjk_hzk_char is no longer used - all rendering goes through TTF now.
void cjk_hzk_char(int x, int y, unsigned short gb2312_code,
                  unsigned char fg_r, unsigned char fg_g, unsigned char fg_b,
                  unsigned char bg_r, unsigned char bg_g, unsigned char bg_b) {
    // Redirect to UTF-8 rendering (just renders nothing meaningful)
    // Kept as stub for compilation compatibility.
    (void)x; (void)y; (void)gb2312_code;
    (void)fg_r; (void)fg_g; (void)fg_b;
    (void)bg_r; (void)bg_g; (void)bg_b;
}

void font_draw_text(int x, int y, const char* str,
                    unsigned char fg_r, unsigned char fg_g, unsigned char fg_b,
                    unsigned char bg_r, unsigned char bg_g, unsigned char bg_b) {
    int baseline;
    if (!ttf_is_ready()) {
        draw_utf8_string(x, y, str, fg_r, fg_g, fg_b, bg_r, bg_g, bg_b);
        return;
    }
    // y is row top; convert to baseline
    baseline = ttf_get_baseline();
    y += baseline;

    // Terminal rendering: use fixed CHAR_STEP_X for consistent spacing.
    // This avoids precision loss from truncating scaled advance values.
    if (!str) return;
    while (*str) {
        unsigned char ch = (unsigned char)*str;
        if (ch) {
            unsigned char* bitmap = NULL;
            int w, h, xoff, yoff;
            if (ttf_render_glyph((int)ch, &bitmap, &w, &h, &xoff, &yoff) == 0) {
                blend_glyph(x + xoff, y + yoff, bitmap, w, h,
                            fg_r, fg_g, fg_b, bg_r, bg_g, bg_b);
                ttf_free_bitmap(bitmap);
            }
        }
        x += CHAR_STEP_X;
        str++;
    }
}

// ================================================================
// Internal: blend glyph bitmap onto framebuffer
// ================================================================

static void blend_glyph(int x, int y,
                        const unsigned char* bitmap, int w, int h,
                        unsigned char fg_r, unsigned char fg_g, unsigned char fg_b,
                        unsigned char bg_r, unsigned char bg_g, unsigned char bg_b) {
    int row, col;

    for (row = 0; row < h; row++) {
        for (col = 0; col < w; col++) {
            int alpha = (int)bitmap[row * w + col];
            if (alpha == 0) {
                // Fully transparent: always fill background (even black)
                put_pixel(x + col, y + row, bg_r, bg_g, bg_b);
                continue;
            }

            if (alpha >= 255) {
                // Fully opaque: draw foreground
                put_pixel(x + col, y + row, fg_r, fg_g, fg_b);
            } else {
                // Anti-aliased alpha blending
                int inv_alpha = 255 - alpha;
                int pr = (fg_r * alpha + bg_r * inv_alpha) / 255;
                int pg = (fg_g * alpha + bg_g * inv_alpha) / 255;
                int pb = (fg_b * alpha + bg_b * inv_alpha) / 255;
                put_pixel(x + col, y + row,
                          (unsigned char)pr,
                          (unsigned char)pg,
                          (unsigned char)pb);
            }
        }
    }
}

// ================================================================
// Fallback: 8x16 bitmap font rendering (used when TTF is not available)
// ================================================================

// External font bitmap from font_data.c (95 ASCII glyphs, 32-126, 16 bytes each)
extern const unsigned char g_font_ascii[95][16];

// Render an ASCII string using 8x16 bitmap font.
// Does NOT depend on TTF. Returns the number of characters rendered.
int draw_ascii_fallback(int x, int y, const char* str,
                        unsigned char fg_r, unsigned char fg_g, unsigned char fg_b,
                        unsigned char bg_r, unsigned char bg_g, unsigned char bg_b) {
    int count = 0;
    if (!str) return 0;

    while (*str) {
        unsigned char ch = (unsigned char)*str;
        if (ch >= 32 && ch <= 126) {
            int idx = ch - 32;
            int row, col;
            for (row = 0; row < 16; row++) {
                unsigned char bits = g_font_ascii[idx][row];
                for (col = 0; col < 8; col++) {
                    if (bits & (0x80 >> col))
                        put_pixel(x + col, y + row, fg_r, fg_g, fg_b);
                    else
                        put_pixel(x + col, y + row, bg_r, bg_g, bg_b);
                }
            }
            x += 8 + 1;  // 8px char + 1px spacing
            count++;
        } else if (ch == ' ') {
            x += 8 + 1;
        }
        str++;
    }
    return count;
}
