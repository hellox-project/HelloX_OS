// terminal.h - Terminal emulator interface

#ifndef __TERMINAL_H__
#define __TERMINAL_H__

#include "gshell.h"

// Attribute values for per-cell color tracking.
// Stored in term_cell_t.attr.
#define ATTR_OUTPUT  0   // bright white (command output)
#define ATTR_PROMPT  1   // green (prompt text)
#define ATTR_INPUT   2   // blue (user typed input)

// Set the default attribute for subsequent term_putchar calls.
void term_set_attr(int attr);

// Initialize terminal buffer
void term_init(void);

// Write a character at current cursor position
void term_putchar(unsigned char ch);

// Write a string at current position
void term_puts(const char* str);

// Move cursor to newline
void term_newline(void);

// Backspace
void term_backspace(void);

// Record current cursor position as the prompt start
void term_mark_prompt(void);

// Set scroll offset (0 = latest, positive = scroll up)
void term_scroll_to(int offset);

// Get current scroll offset
int term_get_scroll_offset(void);

// Adjust scroll by delta (+ = scroll down, - = scroll up), clamped to valid range
void term_scroll_by(int delta);

// Reset scroll to 0 (show latest content)
void term_scroll_reset(void);

// Get current content for a visible row
// Returns pointer to cell array for the given visible row (0 = top)
const term_cell_t* term_get_visible_row(int vis_row);

// Get total number of lines in buffer
int term_get_total_lines(void);

// Get number of visible rows
int term_get_visible_rows(void);

// Get current cursor position (row, col) relative to visible area
int term_get_cursor_row(void);
int term_get_cursor_col(void);

// Get length of the current prompt (chars protected from backspace)
int term_get_prompt_len(void);

// Mark dirty region for a given cell (row, col in buffer)
void term_mark_dirty(int buf_row, int col);

// Render a cell at pixel position (used for partial update)
void term_render_cell(int buf_row, int col);

// Render a full line at pixel position
void term_render_line(int buf_row);

// Clear terminal: reset buffer to empty, scroll to bottom
void term_clear(void);

// Check and reset dirty flag
int term_has_dirty(void);
dirty_rect_t term_get_dirty(void);

#endif // __TERMINAL_H__
