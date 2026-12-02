// window.c - Simple window system for HelloX Graphic Shell
//
// Draws: title bar, window border, scrollbar with draggable thumb.
// Uses render.c functions for all pixel operations.

#include "window.h"
#include "render.h"
#include "ttf_font.h"
#include <string.h>

#define TITLE_TEXT "HelloX OS Graphic shell"

// Initialize window system
void win_init(void) {
    // Nothing to allocate yet
}

// Draw the window frame: title bar + border + scrollbar background
void win_draw_frame(void) {
    // Background (dark)
    fill_rect(0, 0, g_screen_width, g_screen_height, COLOR_DARK);

    // Window border
    draw_rect(WINDOW_BORDER, g_title_h, 
              g_screen_width - 2*WINDOW_BORDER, 
              g_screen_height - g_title_h - WINDOW_BORDER,
              COLOR_BORDER);

    // Title bar background
    fill_rect(WINDOW_BORDER, 0, 
              g_screen_width - 2*WINDOW_BORDER, g_title_h,
              COLOR_TITLE_BG);

    // Title bar bottom line
    draw_hline(WINDOW_BORDER, g_title_h - 1,
               g_screen_width - 2*WINDOW_BORDER,
               COLOR_BORDER);

    // Scrollbar background
    fill_rect(g_scrollbar_x, g_scrollbar_y, g_scrollbar_w, g_scrollbar_h,
              COLOR_SCROLL_BG);

    // Scrollbar border
    draw_rect(g_scrollbar_x - 1, g_scrollbar_y, 
              g_scrollbar_w + 2, g_scrollbar_h,
              COLOR_BORDER);
}

// Draw the title bar text (centered using TTF metrics)
void win_draw_title(const char* title) {
    if (!title) title = TITLE_TEXT;

    // Re-draw title bar background to clear any old text
    fill_rect(WINDOW_BORDER, 0,
              g_screen_width - 2 * WINDOW_BORDER, g_title_h,
              COLOR_TITLE_BG);

    // Calculate text pixel width using TTF advance widths
    int text_width = 0;
    const char* p = title;
    while (*p) {
        text_width += ttf_get_char_advance((unsigned char)*p);
        p++;
    }

    // Horizontal centering
    int text_x = (g_screen_width - text_width) / 2;
    if (text_x < 0) text_x = 0;

    // Vertical centering: baseline = (title_bar_height - font_height)/2 + baseline_offset
    int font_h = ttf_get_font_height();
    int baseline = ttf_get_baseline();
    int text_y = (g_title_h - font_h) / 2 + baseline;
    if (text_y < baseline) text_y = baseline;

    draw_string(text_x, text_y, title,
                COLOR_TITLE_FG, COLOR_TITLE_BG);
}

// Draw the scrollbar thumb
void win_draw_scrollbar(int scroll_offset, int total_lines) {
    if (total_lines <= 0) return;

    int visible = g_term_rows_vis;
    if (total_lines <= visible) {
        // No scrolling needed - hide thumb
        fill_rect(g_scrollbar_x, g_scrollbar_y, g_scrollbar_w, g_scrollbar_h,
                  COLOR_SCROLL_BG);
        return;
    }

    // Calculate thumb height proportional to visible/total ratio
    int thumb_h = (g_scrollbar_h * visible) / total_lines;
    if (thumb_h < 8) thumb_h = 8;  // minimum thumb size

    // Calculate thumb position (inverted: top = oldest/max offset, bottom = newest/offset 0)
    int scrollable = total_lines - visible;
    int thumb_y = g_scrollbar_y + ((scrollable - scroll_offset) * (g_scrollbar_h - thumb_h)) / scrollable;

    // Clamp
    if (thumb_y < g_scrollbar_y) thumb_y = g_scrollbar_y;
    if (thumb_y + thumb_h > g_scrollbar_y + g_scrollbar_h) 
        thumb_y = g_scrollbar_y + g_scrollbar_h - thumb_h;

    // Draw thumb
    fill_rect(g_scrollbar_x, g_scrollbar_y, g_scrollbar_w, g_scrollbar_h,
              COLOR_SCROLL_BG);  // clear background
    fill_rect(g_scrollbar_x + 2, thumb_y, g_scrollbar_w - 4, thumb_h,
              COLOR_SCROLL_BAR);
}

// Handle mouse click on scrollbar
int win_handle_scrollbar_click(int mouse_x, int mouse_y, int total_lines) {
    if (mouse_x < g_scrollbar_x || mouse_x >= g_scrollbar_x + g_scrollbar_w)
        return -1;
    if (mouse_y < g_scrollbar_y || mouse_y >= g_scrollbar_y + g_scrollbar_h)
        return -1;

    if (total_lines <= g_term_rows_vis) return 0;

    // Calculate click position as fraction of scrollbar height
    int rel_y = mouse_y - g_scrollbar_y;
    if (rel_y < 0) rel_y = 0;
    if (rel_y >= g_scrollbar_h) rel_y = g_scrollbar_h - 1;

    int scrollable = total_lines - g_term_rows_vis;
    // Inverted: top of scrollbar = oldest content (max offset), bottom = newest (offset 0)
    int new_offset = scrollable - (rel_y * scrollable) / g_scrollbar_h;

    if (new_offset < 0) new_offset = 0;
    if (new_offset > scrollable) new_offset = scrollable;

    return new_offset;
}

// Get scrollbar rect
void win_get_scrollbar_rect(int* x, int* y, int* w, int* h) {
    if (x) *x = g_scrollbar_x;
    if (y) *y = g_scrollbar_y;
    if (w) *w = g_scrollbar_w;
    if (h) *h = g_scrollbar_h;
}

// Mark scrollbar area as dirty
void win_mark_scrollbar_dirty(void) {
    // For now, we don't have a dirty rect system in window layer
    // Just redraw will happen on next frame
}
