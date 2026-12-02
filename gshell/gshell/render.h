// render.h - Framebuffer rendering functions

#ifndef __RENDER_H__
#define __RENDER_H__

#include "gshell.h"

// Initialize graphic mode (default: 1024x768, 24bpp, adapted at runtime)
// Returns 0 on success, -1 on failure.
int render_init(void);

// Restore text mode
void render_shutdown(void);

// Double buffering: switch all drawing to an off-screen back buffer.
// All put_pixel/fill_rect calls after this go to the back buffer.
// Call at the start of each frame before any drawing.
void render_begin_frame(void);

// Double buffering: copy the back buffer content area to the real
// framebuffer. Only the region [dirty_x, dirty_y, dirty_w, dirty_h]
// is copied. Pass (0,0,0,0) to copy the entire screen.
// Call after all drawing for the frame is done.
void render_end_frame(int dirty_x, int dirty_y, int dirty_w, int dirty_h);

// Put a single pixel
void put_pixel(int x, int y, unsigned char r, unsigned char g, unsigned char b);

// Fill a rectangle with a solid color
void fill_rect(int x, int y, int w, int h,
               unsigned char r, unsigned char g, unsigned char b);

// Draw a horizontal line
void draw_hline(int x, int y, int len,
                unsigned char r, unsigned char g, unsigned char b);

// Draw a vertical line
void draw_vline(int x, int y, int len,
                unsigned char r, unsigned char g, unsigned char b);

// Draw a rectangle outline (border)
void draw_rect(int x, int y, int w, int h,
               unsigned char r, unsigned char g, unsigned char b);

// Draw a character at (x, y) pixel position
void draw_char(int x, int y, unsigned char ch,
               unsigned char fg_r, unsigned char fg_g, unsigned char fg_b,
               unsigned char bg_r, unsigned char bg_g, unsigned char bg_b);

// Draw a string at (x, y) pixel position
void draw_string(int x, int y, const char* str,
                 unsigned char fg_r, unsigned char fg_g, unsigned char fg_b,
                 unsigned char bg_r, unsigned char bg_g, unsigned char bg_b);

// Draw a UTF-8 string with CJK character support
void draw_utf8_string(int x, int y, const char* str,
                      unsigned char fg_r, unsigned char fg_g, unsigned char fg_b,
                      unsigned char bg_r, unsigned char bg_g, unsigned char bg_b);

// Draw CJK character (HZK16) at pixel position
void cjk_hzk_char(int x, int y, unsigned short gb2312_code,
                  unsigned char fg_r, unsigned char fg_g, unsigned char fg_b,
                  unsigned char bg_r, unsigned char bg_g, unsigned char bg_b);

// Draw UTF-8 text with mixed ASCII/CJK (low-level, uses font.h functions)
void font_draw_text(int x, int y, const char* str,
                    unsigned char fg_r, unsigned char fg_g, unsigned char fg_b,
                    unsigned char bg_r, unsigned char bg_g, unsigned char bg_b);

// Convert terminal row/col to pixel position
int term_col_to_x(int col);
int term_row_to_y(int row);

// Fallback: render ASCII using 8x16 bitmap font (no TTF dependency)
int draw_ascii_fallback(int x, int y, const char* str,
                        unsigned char fg_r, unsigned char fg_g, unsigned char fg_b,
                        unsigned char bg_r, unsigned char bg_g, unsigned char bg_b);

#endif // __RENDER_H__
