// terminal.c - Terminal emulator for HelloX Graphic Shell
//
// Implements a circular line buffer (1024 lines x 80 cols) with
// cursor tracking, scrolling, and partial-rendering support.

#include "terminal.h"
#include "render.h"
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>

// Terminal buffer: circular array of lines
static term_cell_t* g_buffer;       // [TERM_BUF_LINES][TERM_COLS]
static int g_head;                   // oldest line in buffer
static int g_tail;                   // current write position (next newline goes here)
static int g_buf_len;               // total lines in buffer (<= TERM_BUF_LINES)
static int g_cursor_x;              // current column in current line
static int g_scroll_offset;         // scroll offset (0 = latest, positive = scroll up)
static int g_initialized = 0;
static int g_prompt_len = 0;
static int g_prompt_line = 0;       // buffer line index where last prompt was written
static int g_cur_attr = ATTR_OUTPUT; // default attribute for new cells

// Initialize terminal buffer
void term_init(void) {
    g_buffer = (term_cell_t*)_hx_malloc(TERM_BUF_LINES * TERM_COLS * sizeof(term_cell_t));
    if (!g_buffer) return;
    int i;
    for (i = 0; i < TERM_BUF_LINES * TERM_COLS; i++) {
        g_buffer[i].ch = 0;
        g_buffer[i].attr = 0;
    }
    g_head = 0;
    g_tail = 0;
    g_buf_len = 1;
    g_cursor_x = 0;
    g_scroll_offset = 0;
    g_initialized = 1;
    g_prompt_len = 0;
    g_prompt_line = 0;
    g_cur_attr = ATTR_OUTPUT;
}

void term_set_attr(int attr) {
    g_cur_attr = attr;
}

// Get a pointer to a specific cell in the buffer
static term_cell_t* term_get_cell(int buf_idx, int col) {
    if (!g_initialized) return NULL;
    if (buf_idx < 0 || buf_idx >= TERM_BUF_LINES || col < 0 || col >= TERM_COLS) return NULL;
    return &g_buffer[buf_idx * TERM_COLS + col];
}

// Map an absolute buffer index to circular buffer index (kept for compatibility)
static int abs_to_buf(int abs_idx) {
    (void)abs_idx;
    return 0;
}

// Return the row number after applying scroll offset.
// Visible row 0 = oldest visible line in the window.
// When g_scroll_offset=0, the newest line (g_tail) is at the bottom.
// When g_scroll_offset>0, the visible window is shifted up by that many lines.
static int visible_to_buf(int vis_row) {
    if (!g_initialized || vis_row < 0 || vis_row >= g_term_rows_vis) return -1;

    int num_vis = (g_buf_len < g_term_rows_vis) ? g_buf_len : g_term_rows_vis;
    if (vis_row >= num_vis) return -1;

    // bottom = the lowest line of the visible window in buffer coordinates
    int bottom = g_tail - g_scroll_offset;
    // vis_row=0 -> oldest visible = bottom - num_vis + 1
    // vis_row=N -> newest visible = bottom - num_vis + 1 + N = bottom
    int idx = bottom - (num_vis - 1 - vis_row);
    idx %= TERM_BUF_LINES;
    if (idx < 0) idx += TERM_BUF_LINES;
    return idx;
}

// Write a character to the terminal
void term_putchar(unsigned char ch) {
    if (!g_initialized) return;

    switch (ch) {
    case '\r':
        g_cursor_x = 0;
        break;

    case '\n':
        g_cursor_x = 0;
        g_tail = (g_tail + 1) % TERM_BUF_LINES;
        if (g_tail == g_head) {
            g_head = (g_head + 1) % TERM_BUF_LINES;
        } else {
            if (g_buf_len < TERM_BUF_LINES) g_buf_len++;
        }
        // Clear the new line
        int col;
        for (col = 0; col < TERM_COLS; col++) {
            term_cell_t* cell = term_get_cell(g_tail, col);
            if (cell) { cell->ch = 0; cell->attr = 0; }
        }
        break;

    case '\b':
    case 127:
        if (g_cursor_x > 0) {
            // Only protect prompt on the line where it was written
            if ((g_tail != g_prompt_line) || (g_cursor_x > g_prompt_len)) {
                g_cursor_x--;
                term_cell_t* cell = term_get_cell(g_tail, g_cursor_x);
                if (cell) { cell->ch = 0; cell->attr = 0; }
            }
        }
        break;

    default:
        if (ch >= 32 || (ch >= 0x80 && ch < 0xC0)) {
            // Auto-wrap: full line, advance to next line without modifying prompt tracking
            if (g_cursor_x >= TERM_COLS) {
                int saved_prompt_len = g_prompt_len;
                int saved_prompt_line = g_prompt_line;
                g_cursor_x = 0;
                g_tail = (g_tail + 1) % TERM_BUF_LINES;
                if (g_tail == g_head) {
                    g_head = (g_head + 1) % TERM_BUF_LINES;
                } else {
                    if (g_buf_len < TERM_BUF_LINES) g_buf_len++;
                }
                memset(term_get_cell(g_tail, 0), 0, TERM_COLS * sizeof(term_cell_t));
                g_prompt_len = saved_prompt_len;
                g_prompt_line = saved_prompt_line;
            }
            term_cell_t* cell = term_get_cell(g_tail, g_cursor_x);
            if (cell) { cell->ch = ch; cell->attr = (unsigned char)g_cur_attr; }
            g_cursor_x++;
        } else if (ch >= 0xC0) {
            // UTF-8 lead byte: auto-wrap like ASCII
            if (g_cursor_x >= TERM_COLS) {
                int saved_prompt_len = g_prompt_len;
                int saved_prompt_line = g_prompt_line;
                g_cursor_x = 0;
                g_tail = (g_tail + 1) % TERM_BUF_LINES;
                if (g_tail == g_head) {
                    g_head = (g_head + 1) % TERM_BUF_LINES;
                } else {
                    if (g_buf_len < TERM_BUF_LINES) g_buf_len++;
                }
                memset(term_get_cell(g_tail, 0), 0, TERM_COLS * sizeof(term_cell_t));
                g_prompt_len = saved_prompt_len;
                g_prompt_line = saved_prompt_line;
            }
            term_cell_t* cell = term_get_cell(g_tail, g_cursor_x);
            if (cell) { cell->ch = ch; cell->attr = (unsigned char)g_cur_attr; }
            g_cursor_x++;
        }
        break;
    }
}

void term_puts(const char* str) {
    while (*str) {
        term_putchar((unsigned char)*str);
        str++;
    }
}

void term_newline(void) {
    term_putchar('\n');
}

void term_backspace(void) {
    term_putchar('\b');
}

void term_mark_prompt(void) {
    g_prompt_len = g_cursor_x;
    g_prompt_line = g_tail;
}

int term_get_total_lines(void) {
    return g_buf_len;
}

int term_get_visible_rows(void) {
    return (g_buf_len < g_term_rows_vis) ? g_buf_len : g_term_rows_vis;
}

const term_cell_t* term_get_visible_row(int vis_row) {
    int buf_idx = visible_to_buf(vis_row);
    if (buf_idx < 0) return NULL;
    return term_get_cell(buf_idx, 0);
}

int term_get_cursor_row(void) {
    // Cursor is on g_tail line. Calculate its visible row index.
    int num_vis = (g_buf_len < g_term_rows_vis) ? g_buf_len : g_term_rows_vis;
    // g_tail is the last line. In visible ordering, the last visible row
    // is the most recent data, which corresponds to tail.
    // So cursor visible row = num_vis - 1 (the bottom-most visible row).
    int vis = num_vis - 1;
    if (vis < 0 || vis >= g_term_rows_vis) return -1;
    return vis;
}

int term_get_cursor_col(void) {
    return g_cursor_x;
}

int term_get_prompt_len(void) {
    return g_prompt_len;
}

void term_scroll_to(int offset) {
    if (offset < 0) offset = 0;
    int max_offset = g_buf_len - 1;
    if (offset > max_offset) offset = max_offset;
    g_scroll_offset = offset;
}

int term_get_scroll_offset(void) {
    return g_scroll_offset;
}

void term_scroll_by(int delta) {
    int new_offset = g_scroll_offset + delta;
    if (new_offset < 0) new_offset = 0;
    int max_offset = g_buf_len - 1;
    if (new_offset > max_offset) new_offset = max_offset;
    g_scroll_offset = new_offset;
}

void term_scroll_reset(void) {
    g_scroll_offset = 0;
}

void term_clear(void) {
    if (!g_initialized) return;
    // Wipe the entire buffer without reallocating
    int i;
    for (i = 0; i < TERM_BUF_LINES * TERM_COLS; i++) {
        g_buffer[i].ch = 0;
        g_buffer[i].attr = 0;
    }
    g_head = 0;
    g_tail = 0;
    g_buf_len = 1;
    g_cursor_x = 0;
    g_scroll_offset = 0;
    g_prompt_len = 0;
    g_prompt_line = 0;
}
