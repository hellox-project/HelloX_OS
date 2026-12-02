// window.h - Simple window manager for graphic shell

#ifndef __WINDOW_H__
#define __WINDOW_H__

#include "gshell.h"

// Initialize window system
void win_init(void);

// Draw the window frame (title bar, border, scrollbar background)
void win_draw_frame(void);

// Draw the scrollbar thumb (position based on terminal scroll offset)
void win_draw_scrollbar(int scroll_offset, int total_lines);

// Draw the title bar text
void win_draw_title(const char* title);

// Handle mouse click on scrollbar
// Returns new scroll offset, or -1 if not on scrollbar
int win_handle_scrollbar_click(int mouse_x, int mouse_y, int total_lines);

// Get scrollbar area
void win_get_scrollbar_rect(int* x, int* y, int* w, int* h);

// Mark scrollbar area as dirty
void win_mark_scrollbar_dirty(void);

#endif // __WINDOW_H__
