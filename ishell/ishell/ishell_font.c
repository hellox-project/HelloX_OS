/* ishell_font.c - CJK-aware font rendering for gshell terminal
 *
 * Replaces font_draw_text with a version that handles UTF-8 multi-byte
 * sequences (Chinese, Japanese, emoji) while maintaining exact pixel
 * alignment with the terminal buffer model.
 *
 * KEY RULE: The terminal buffer stores one byte per cell. Each cell
 * advances CHAR_STEP_X = 8px. UTF-8 multi-byte sequences span multiple
 * cells. The renderer MUST advance CHAR_STEP_X per cell to stay aligned.
 *
 * For multi-byte sequences: the combined glyph is rendered on the first
 * cell's position (with centering), and the remaining trail-byte cells
 * are skipped (advance by CHAR_STEP_X each, no rendering).
 *
 * IMPORTANT: This function does NOT fill background — it only renders
 * glyphs, exactly like the original font_draw_text. Background clearing
 * is handled by draw_row() / draw_row_from() / clear_row_fb() in gshell.c
 * via fill_rect calls.
 */

#include "../gshell/gshell/gshell.h"
#include "../gshell/gshell/render.h"
#include "../gshell/gshell/terminal.h"
#include "../gshell/gshell/window.h"
#include "../gshell/gshell/font.h"
#include "../gshell/gshell/ttf_font.h"

#include <string.h>
#include <stdlib.h>

/* ===================================================================
 * UTF-8 helpers
 * =================================================================== */

static int utf8_seq_len(unsigned char lead) {
    if (lead < 0x80) return 1;
    if ((lead & 0xE0) == 0xC0) return 2;
    if ((lead & 0xF0) == 0xE0) return 3;
    if ((lead & 0xF8) == 0xF0) return 4;
    return 1;
}

static int utf8_decode(const unsigned char* bytes, int* codepoint) {
    unsigned char b = bytes[0];
    if (b < 0x80) { *codepoint = (int)b; return 1; }
    if ((b & 0xE0) == 0xC0 && (bytes[1] & 0xC0) == 0x80) {
        *codepoint = ((int)(b & 0x1F) << 6) | (int)(bytes[1] & 0x3F);
        return 2;
    }
    if ((b & 0xF0) == 0xE0 && (bytes[1] & 0xC0) == 0x80 &&
        (bytes[2] & 0xC0) == 0x80) {
        *codepoint = ((int)(b & 0x0F) << 12) |
                     ((int)(bytes[1] & 0x3F) << 6) |
                     (int)(bytes[2] & 0x3F);
        return 3;
    }
    if ((b & 0xF8) == 0xF0 && (bytes[1] & 0xC0) == 0x80 &&
        (bytes[2] & 0xC0) == 0x80 && (bytes[3] & 0xC0) == 0x80) {
        *codepoint = ((int)(b & 0x07) << 18) |
                     ((int)(bytes[1] & 0x3F) << 12) |
                     ((int)(bytes[2] & 0x3F) << 6) |
                     (int)(bytes[3] & 0x3F);
        return 4;
    }
    return 0;
}

static int is_wide_codepoint(int cp) {
    return (cp >= 0x4E00 && cp <= 0x9FFF) ||
           (cp >= 0x3400 && cp <= 0x4DBF) ||
           (cp >= 0x20000 && cp <= 0x2A6DF) ||
           (cp >= 0x2E80 && cp <= 0x2EFF) ||
           (cp >= 0x3000 && cp <= 0x303F) ||
           (cp >= 0xFF00 && cp <= 0xFFEF) ||
           (cp >= 0xFE30 && cp <= 0xFE4F) ||
           (cp >= 0x2FF0 && cp <= 0x2FFF) ||
           (cp >= 0x2600 && cp <= 0x26FF) ||
           (cp >= 0x2700 && cp <= 0x27BF) ||
           (cp >= 0x1F300 && cp <= 0x1F9FF);
}

/* ===================================================================
 * Forward declaration: blend_glyph from ttf_render.c
 * =================================================================== */

/* ttf_render_render.h has the declarations */
// Actually ttf_render.h should declare draw_char/draw_string/draw_utf8_string
// We'll call draw_utf8_string as a fallback and use the original
// font_draw_text-like approach with proper xoff/yoff.

/* ===================================================================
 * ishell_font_draw_text - UTF-8/CJK aware renderer
 *
 * Matches original font_draw_text signature and behavior EXCEPT:
 * - Detects UTF-8 multi-byte sequences and renders combined glyph
 * - Uses blend_glyph with proper xoff/yoff for sub-pixel positioning
 * - Does NOT fill any background (same as original)
 *
 * Advance rule: always CHAR_STEP_X per cell consumed.
 * =================================================================== */

void ishell_font_draw_text(int x, int y, const char* str,
                           unsigned char fg_r, unsigned char fg_g, unsigned char fg_b,
                           unsigned char bg_r, unsigned char bg_g, unsigned char bg_b) {
    int cur_x = x;
    const unsigned char* p = (const unsigned char*)str;
    int baseline = ttf_get_baseline();
    int baseline_y = y + baseline;

    if (!ttf_is_ready()) {
        draw_utf8_string(cur_x, baseline_y, str,
                         fg_r, fg_g, fg_b, bg_r, bg_g, bg_b);
        return;
    }

    while (*p) {
        int codepoint;
        int seq_len = utf8_decode(p, &codepoint);
        if (seq_len <= 0) { p++; cur_x += CHAR_STEP_X; continue; }

        int is_wide = is_wide_codepoint(codepoint);

        /* Determine rendering position:
         * For CJK: center in a 2-cell span (16px wide)
         * For ASCII/multi-byte: center in 1 cell (8px wide) */
        int render_x;
        if (is_wide) {
            render_x = cur_x + (CHAR_STEP_X * 2 - CHAR_WIDTH) / 2;
        } else {
            render_x = cur_x + (CHAR_STEP_X - CHAR_WIDTH) / 2;
        }

        /* Render glyph with proper xoff/yoff from FreeType.
         * Only render if the glyph actually exists in the font.
         * Skip if .notdef (tofu rectangle) to avoid ugly boxes for missing CJK. */
        {
            unsigned char* bitmap = NULL;
            int w, h, xoff, yoff;
            if (ttf_has_glyph(codepoint) &&
                ttf_render_glyph(codepoint, &bitmap, &w, &h, &xoff, &yoff) == 0) {
                if (bitmap && w > 0 && h > 0) {
                /* Inline blend_glyph logic: draw at (render_x + xoff, baseline_y + yoff)
                 * This matches what draw_char() does for ASCII + the xoff/yoff from FreeType,
                 * but works for any codepoint (not truncated to unsigned char). */
                int glyph_px = render_x + xoff;
                int glyph_py = baseline_y + yoff;
                for (int row = 0; row < h; row++) {
                    for (int col = 0; col < w; col++) {
                        int alpha = (int)bitmap[row * w + col];
                        if (alpha == 0) {
                            put_pixel(glyph_px + col, glyph_py + row, bg_r, bg_g, bg_b);
                        } else if (alpha >= 255) {
                            put_pixel(glyph_px + col, glyph_py + row, fg_r, fg_g, fg_b);
                        } else {
                            int inv_alpha = 255 - alpha;
                            int pr = (fg_r * alpha + bg_r * inv_alpha) / 255;
                            int pg = (fg_g * alpha + bg_g * inv_alpha) / 255;
                            int pb = (fg_b * alpha + bg_b * inv_alpha) / 255;
                            put_pixel(glyph_px + col, glyph_py + row,
                                      (unsigned char)pr, (unsigned char)pg, (unsigned char)pb);
                        }
                    }
                }
            }
            ttf_free_bitmap(bitmap);
        }
        }

        /* Advance by seq_len cells (CHAR_STEP_X each) */
        cur_x += CHAR_STEP_X * seq_len;
        p += seq_len;
    }
}

/* ===================================================================
 * Build line string from terminal cells
 * =================================================================== */

static void build_line_string(const term_cell_t* cells, char* buf, int max_len) {
    int bi = 0, col;
    for (col = 0; col < TERM_COLS && bi < max_len - 4; col++) {
        unsigned char b = cells[col].ch;
        if (b == 0) break;
        buf[bi++] = b;
        if (b >= 0x80) {
            int trail;
            if ((b & 0xE0) == 0xC0) trail = 1;
            else if ((b & 0xF0) == 0xE0) trail = 2;
            else if ((b & 0xF8) == 0xF0) trail = 3;
            else trail = 0;
            while (trail > 0 && col + 1 < TERM_COLS && bi < max_len - 1) {
                col++;
                unsigned char n = cells[col].ch;
                if (n == 0) break;
                buf[bi++] = n;
                trail--;
            }
        }
    }
    buf[bi] = '\0';
}

/* ===================================================================
 * Row rendering (matches original draw_row/draw_row_from signature)
 * =================================================================== */

void ishell_draw_row(int vis_row) {
    const term_cell_t* cells = term_get_visible_row(vis_row);
    if (!cells) return;
    char buf[TERM_COLS * 3 + 1];
    build_line_string(cells, buf, sizeof(buf));
    if (!buf[0]) return;

    int y = term_row_to_y(vis_row);

    int first_attr = cells[0].attr;
    int split_col = 0;
    for (int c = 1; c < TERM_COLS && cells[c].ch != 0; c++) {
        if (cells[c].attr != first_attr) {
            split_col = c;
            break;
        }
    }

    int split_px = g_content_x + split_col * CHAR_STEP_X + (CHAR_STEP_X - CHAR_WIDTH) / 2;
    unsigned char fr, fg, fb;

    if (split_col > 0) {
        char saved = buf[split_col];
        buf[split_col] = '\0';

        if (first_attr == ATTR_PROMPT) {
            fr = COLOR_PROMPT_R; fg = COLOR_PROMPT_G; fb = COLOR_PROMPT_B;
        } else if (first_attr == ATTR_INPUT) {
            fr = COLOR_INPUT_R;  fg = COLOR_INPUT_G;  fb = COLOR_INPUT_B;
        } else {
            fr = COLOR_OUTPUT_R; fg = COLOR_OUTPUT_G; fb = COLOR_OUTPUT_B;
        }
        ishell_font_draw_text(g_content_x, y, buf, fr, fg, fb,
                              COLOR_BLACK_R, COLOR_BLACK_G, COLOR_BLACK_B);
        buf[split_col] = saved;

        if (buf[split_col]) {
            int attr2 = cells[split_col].attr;
            if (attr2 == ATTR_PROMPT) {
                fr = COLOR_PROMPT_R; fg = COLOR_PROMPT_G; fb = COLOR_PROMPT_B;
            } else if (attr2 == ATTR_INPUT) {
                fr = COLOR_INPUT_R;  fg = COLOR_INPUT_G;  fb = COLOR_INPUT_B;
            } else {
                fr = COLOR_OUTPUT_R; fg = COLOR_OUTPUT_G; fb = COLOR_OUTPUT_B;
            }
            ishell_font_draw_text(split_px, y, buf + split_col, fr, fg, fb,
                                  COLOR_BLACK_R, COLOR_BLACK_G, COLOR_BLACK_B);
        }
    } else {
        if (first_attr == ATTR_PROMPT) {
            fr = COLOR_PROMPT_R; fg = COLOR_PROMPT_G; fb = COLOR_PROMPT_B;
        } else if (first_attr == ATTR_INPUT) {
            fr = COLOR_INPUT_R;  fg = COLOR_INPUT_G;  fb = COLOR_INPUT_B;
        } else {
            fr = COLOR_OUTPUT_R; fg = COLOR_OUTPUT_G; fb = COLOR_OUTPUT_B;
        }
        ishell_font_draw_text(g_content_x, y, buf, fr, fg, fb,
                              COLOR_BLACK_R, COLOR_BLACK_G, COLOR_BLACK_B);
    }
}

void ishell_draw_row_from(int vis_row, int start_col) {
    const term_cell_t* cells = term_get_visible_row(vis_row);
    if (!cells) return;

    int px = g_content_x + start_col * CHAR_STEP_X + (CHAR_STEP_X - CHAR_WIDTH) / 2;
    int max_right = g_content_x + g_content_w;
    int row_w = (TERM_COLS - start_col) * CHAR_STEP_X;
    if (px + row_w > max_right) row_w = max_right - px;
    if (row_w > 0) {
        fill_rect(px, term_row_to_y(vis_row) - 2, row_w, CHAR_STEP_Y + 4,
                  COLOR_BLACK_R, COLOR_BLACK_G, COLOR_BLACK_B);
    }

    char buf[TERM_COLS * 3 + 1];
    build_line_string(cells, buf, sizeof(buf));
    if (buf[start_col]) {
        ishell_font_draw_text(px, term_row_to_y(vis_row), buf + start_col,
                              COLOR_INPUT_R, COLOR_INPUT_G, COLOR_INPUT_B,
                              COLOR_BLACK_R, COLOR_BLACK_G, COLOR_BLACK_B);
    }
}
