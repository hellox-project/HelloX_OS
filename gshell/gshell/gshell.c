// gshell.c - Graphic Shell for HelloX

#include "gshell.h"
#include "render.h"
#include "terminal.h"
#include "window.h"
#include "font.h"
#include "ttf_font.h"
#include "cmd.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

int font_test_init(void);
// font_test_render is no longer needed; font_test only validates init.

#define INPUT_BUF_SIZE 256
static char g_input_buf[INPUT_BUF_SIZE];
static int g_input_len = 0;
static int g_exit = 0;
static int g_ctrl_down = 0;       // Ctrl key held
static int g_scroll_changed = 0;  // scroll offset changed by navigation

extern display_t g_display;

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

static int col_to_px(int vis_row, int col) {
    (void)vis_row;
    if (col <= 0) return g_content_x;
    // Fixed width: each column is CHAR_STEP_X wide, with character centered
    // inside the cell at (CHAR_STEP_X - CHAR_WIDTH) / 2 offset.
    return g_content_x + col * CHAR_STEP_X + (CHAR_STEP_X - CHAR_WIDTH) / 2;
}

static void draw_row(int vis_row) {
    const term_cell_t* cells = term_get_visible_row(vis_row);
    if (!cells) return;
    char buf[TERM_COLS * 3 + 1];
    build_line_string(cells, buf, sizeof(buf));
    if (!buf[0]) return;

    int y = term_row_to_y(vis_row);

    // Scan cells for first attribute change.
    // The common pattern is PROMPT zone followed by INPUT zone on the same row.
    int first_attr = cells[0].attr;
    int split_col = 0;
    for (int c = 1; c < TERM_COLS && cells[c].ch != 0; c++) {
        if (cells[c].attr != first_attr) {
            split_col = c;
            break;
        }
    }

    if (split_col > 0) {
        // Draw first segment
        int split_px = col_to_px(vis_row, split_col);
        char saved = buf[split_col];
        buf[split_col] = '\0';
        unsigned char fr, fg, fb;
        if (first_attr == ATTR_PROMPT) {
            fr = COLOR_PROMPT_R; fg = COLOR_PROMPT_G; fb = COLOR_PROMPT_B;
        } else if (first_attr == ATTR_INPUT) {
            fr = COLOR_INPUT_R;  fg = COLOR_INPUT_G;  fb = COLOR_INPUT_B;
        } else {
            fr = COLOR_OUTPUT_R; fg = COLOR_OUTPUT_G; fb = COLOR_OUTPUT_B;
        }
        font_draw_text(g_content_x, y, buf, fr, fg, fb,
                       COLOR_BLACK_R, COLOR_BLACK_G, COLOR_BLACK_B);
        buf[split_col] = saved;

        // Draw second segment
        if (buf[split_col]) {
            int attr2 = cells[split_col].attr;
            if (attr2 == ATTR_PROMPT) {
                fr = COLOR_PROMPT_R; fg = COLOR_PROMPT_G; fb = COLOR_PROMPT_B;
            } else if (attr2 == ATTR_INPUT) {
                fr = COLOR_INPUT_R;  fg = COLOR_INPUT_G;  fb = COLOR_INPUT_B;
            } else {
                fr = COLOR_OUTPUT_R; fg = COLOR_OUTPUT_G; fb = COLOR_OUTPUT_B;
            }
            font_draw_text(split_px, y, buf + split_col, fr, fg, fb,
                           COLOR_BLACK_R, COLOR_BLACK_G, COLOR_BLACK_B);
        }
    } else {
        // Uniform attribute row
        unsigned char fr, fg, fb;
        if (first_attr == ATTR_PROMPT) {
            fr = COLOR_PROMPT_R; fg = COLOR_PROMPT_G; fb = COLOR_PROMPT_B;
        } else if (first_attr == ATTR_INPUT) {
            fr = COLOR_INPUT_R;  fg = COLOR_INPUT_G;  fb = COLOR_INPUT_B;
        } else {
            fr = COLOR_OUTPUT_R; fg = COLOR_OUTPUT_G; fb = COLOR_OUTPUT_B;
        }
        font_draw_text(g_content_x, y, buf, fr, fg, fb,
                       COLOR_BLACK_R, COLOR_BLACK_G, COLOR_BLACK_B);
    }
}

// Partial row update: only clear from 'start_col' onward and redraw from that column.
// This avoids flashing the entire line on every keystroke.
static void draw_row_from(int vis_row, int start_col) {
    const term_cell_t* cells = term_get_visible_row(vis_row);
    if (!cells) return;
    // Compute exact pixel position of start_col using TTF advances.
    int px = col_to_px(vis_row, start_col);
    int max_right = g_content_x + g_content_w;
    int row_w = (TERM_COLS - start_col) * CHAR_STEP_X;
    if (px + row_w > max_right) row_w = max_right - px;
    if (row_w > 0) {
        fill_rect(px, term_row_to_y(vis_row) - 2, row_w, CHAR_STEP_Y + 4,
                  COLOR_BLACK_R, COLOR_BLACK_G, COLOR_BLACK_B);
    }
    // Redraw from start_col onward
    char buf[TERM_COLS * 3 + 1];
    build_line_string(cells, buf, sizeof(buf));
    if (buf[start_col]) {
        font_draw_text(px, term_row_to_y(vis_row), buf + start_col,
                       COLOR_INPUT_R, COLOR_INPUT_G, COLOR_INPUT_B,
                       COLOR_BLACK_R, COLOR_BLACK_G, COLOR_BLACK_B);
    }
}

// Full row clear: must be called before drawing a row to remove old cursor line.
// Clear 2 extra pixels above and below to cover any TTF glyph bleed.
static void clear_row_fb(int vis_row) {
    fill_rect(g_content_x, term_row_to_y(vis_row) - 2, g_content_w, CHAR_STEP_Y + 4,
              COLOR_BLACK_R, COLOR_BLACK_G, COLOR_BLACK_B);
}

static void draw_initial_content(void) {
    int n = term_get_visible_rows();
    if (n <= 0) return;
    for (int r = 0; r < n; r++) {
        clear_row_fb(r);
        draw_row(r);
    }
}

static void scroll_fb_up(void) {
    int fb_pitch = g_display.pitch;
    int bpp = g_display.bpp / 8;
    unsigned char* fb_base = g_display.fb + g_content_y * fb_pitch + g_content_x * bpp;
    int scroll_bytes = CHAR_STEP_Y * fb_pitch;
    int move_rows = (g_term_rows_vis - 1) * CHAR_STEP_Y;
    if (move_rows <= 0) return;
    memmove(fb_base, fb_base + scroll_bytes, (size_t)(move_rows * fb_pitch));
    int last_row = term_get_visible_rows() - 1;
    if (last_row >= 0) clear_row_fb(last_row);
}

// Redraw all visible rows (scrolling changed)
static void redraw_all_visible(void) {
    int n = term_get_visible_rows();
    for (int r = 0; r < n; r++) {
        clear_row_fb(r);
        draw_row(r);
    }
}

static void draw_cursor(void) {
    int cr = term_get_cursor_row(), cc = term_get_cursor_col();
    if (cr < 0) return;
    // Fixed-width columns: cursor position uses CHAR_STEP_X
    int px = g_content_x + cc * CHAR_STEP_X + (CHAR_STEP_X - CHAR_WIDTH) / 2;
    int py = term_row_to_y(cr) + ttf_get_baseline();
    fill_rect(px, py + 2, CHAR_WIDTH, 2, COLOR_CURSOR);
}

static void process_key(MSG* msg) {
    unsigned short vk = (unsigned short)(msg->lParam & 0xFFFF);
    if (msg->command == KERNEL_MESSAGE_AKDOWN) {
        // Any AKDOWN key resets scroll to bottom (regular typing)
        if (term_get_scroll_offset() > 0) {
            term_scroll_reset();
            g_scroll_changed = 1;
        }
        if (vk >= 32 && vk <= 126) {
            term_set_attr(ATTR_INPUT);
            term_putchar((unsigned char)vk);
            if (g_input_len < INPUT_BUF_SIZE - 1) {
                g_input_buf[g_input_len++] = (char)vk;
                g_input_buf[g_input_len] = '\0';
            }
        } else {
            switch (vk) {
            case 13: case 10:
                term_newline();
                // Dispatch command (output attr), then print prompt
                if (g_input_len > 0) {
                    term_set_attr(ATTR_OUTPUT);
                    cmd_dispatch(g_input_buf);
                }
                g_input_len = 0; g_input_buf[0] = '\0';
                term_set_attr(ATTR_PROMPT);
                term_puts(PROMPT);
                term_mark_prompt();
                break;
            case 8: case 127:
                if (g_input_len > 0) { g_input_len--; g_input_buf[g_input_len] = '\0'; }
                term_backspace();
                break;
            case 27: g_exit = 1; break;
            }
        }
    } else if (msg->command == KERNEL_MESSAGE_VKDOWN) {
        // Navigation keys (PageUp/Down, Ctrl+Arrow) do NOT reset scroll
        switch (vk) {
        case VK_ESC:    g_exit = 1; break;
        case VK_RETURN:
            // Enter while scrolled: reset scroll to bottom first
            if (term_get_scroll_offset() > 0) {
                term_scroll_reset();
                g_scroll_changed = 1;
            }
            term_newline();
            g_input_len = 0; g_input_buf[0] = '\0';
            term_set_attr(ATTR_PROMPT);
            term_puts(PROMPT);
            term_mark_prompt();
            break;
        case VK_BACKSPACE:
            // Backspace while scrolled: reset scroll first
            if (term_get_scroll_offset() > 0) {
                term_scroll_reset();
                g_scroll_changed = 1;
            }
            if (g_input_len > 0) { g_input_len--; g_input_buf[g_input_len] = '\0'; }
            term_backspace();
            break;
        case VK_CONTROL:
            g_ctrl_down = 1;
            break;
        case VK_PAGEUP:
            // PageUp: increase offset = show older content
            term_scroll_by(g_term_rows_vis);
            g_scroll_changed = 1;
            break;
        case VK_PAGEDOWN:
            // PageDown: decrease offset = show newer content
            term_scroll_by(-g_term_rows_vis);
            g_scroll_changed = 1;
            break;
        case VK_UPARROW:
            if (g_ctrl_down) {
                // Ctrl+Up: scroll up one line (show older)
                term_scroll_by(1);
                g_scroll_changed = 1;
            }
            break;
        case VK_DOWNARROW:
            if (g_ctrl_down) {
                // Ctrl+Down: scroll down one line (show newer)
                term_scroll_by(-1);
                g_scroll_changed = 1;
            }
            break;
        default:
            // Any other VK key while scrolled: reset scroll
            if (term_get_scroll_offset() > 0) {
                term_scroll_reset();
                g_scroll_changed = 1;
            }
            break;
        }
    }
}

static void process_mouse(MSG* msg) {
    int mx = (int)(msg->lParam & 0xFFFF);
    int my = (int)((msg->lParam >> 16) & 0xFFFF);
    if (msg->command == KERNEL_MESSAGE_LBUTTONDOWN) {
        int ns = win_handle_scrollbar_click(mx, my, term_get_total_lines());
        if (ns >= 0) term_scroll_to(ns);
    }
}

int main(int argc, char* argv[]) {
    MSG msg;

    if (render_init() != 0) { PrintLine("gshell: FAILED!"); return -1; }

    term_init();
    win_init();
    win_draw_frame();

    // TTF must be initialized before any text is drawn
    int ttf_result = font_test_init();
    BOOL bTtfOk = (ttf_result == 0);

    // Draw title (TTF metrics needed for proper centering)
    win_draw_title(HELLOX_GSHELL_TITLE);

    // Use double buffering for initial screen render (full screen flip).
    render_begin_frame();
    draw_initial_content();
    draw_cursor();
    win_draw_scrollbar(0, term_get_total_lines());
    render_end_frame(0, 0, 0, 0);  // full screen

    if (!bTtfOk) {
        // Show error info using fallback bitmap font (draw directly to screen,
        // no double buffering since this is a one-shot error overlay).
        render_begin_frame();
        draw_ascii_fallback(20, 200, "TTF init FAILED", 0xFF, 0x40, 0x40, 0x20, 0x20, 0x28);
        char err_buf[32];
        const char* err_reason = "";
        if (ttf_result == -1) err_reason = " (file not found)";
        if (ttf_result == -2) err_reason = " (bad ttf offset)";
        if (ttf_result == -3) err_reason = " (stbtt init fail)";
        int ei = 0;
        err_buf[ei++] = 'E'; err_buf[ei++] = 'R'; err_buf[ei++] = 'R'; err_buf[ei++] = '=';
        err_buf[ei++] = '-'; err_buf[ei++] = '0' + (char)(-ttf_result);
        while (*err_reason && ei < 30) err_buf[ei++] = *err_reason++;
        err_buf[ei] = '\0';
        draw_ascii_fallback(20, 218, err_buf, 0xFF, 0x88, 0x00, 0x20, 0x20, 0x28);
        render_end_frame(0, 0, 0, 0);
    }

    while (!g_exit) {
        if (GetMessage(&msg)) {
            switch (msg.command) {
            case KERNEL_MESSAGE_VKUP: {
                unsigned short vk = (unsigned short)(msg.lParam & 0xFFFF);
                if (vk == VK_CONTROL) g_ctrl_down = 0;
                break;
            }
            case KERNEL_MESSAGE_AKDOWN:
            case KERNEL_MESSAGE_VKDOWN: {
                unsigned short vk = (unsigned short)(msg.lParam & 0xFFFF);
                int cc_before = term_get_cursor_col();
                int cr_before = term_get_cursor_row();

                // Snapshot old cursor pixel position BEFORE process_key modifies the buffer.
                int old_cursor_px = -1, old_cursor_py = -1;
                if (cr_before >= 0 && cc_before > 0) {
                    old_cursor_px = g_content_x + cc_before * CHAR_STEP_X + (CHAR_STEP_X - CHAR_WIDTH) / 2;
                    old_cursor_py = term_row_to_y(cr_before) + ttf_get_baseline();
                }

                // Snapshot input_len before process_key for empty-Enter detection.
                int input_len_before = g_input_len;

                g_scroll_changed = 0;
                process_key(&msg);
                int cc_after = term_get_cursor_col();
                int cr = term_get_cursor_row();

                int is_newline = (vk == 13 || vk == 10);
                int is_backspace = (vk == 8 || vk == 127);
                int wrapped = (cc_after < cc_before) && !is_backspace && !is_newline;
                int is_empty_enter = is_newline && (input_len_before == 0);

                // Determine dirty rect and draw into back buffer.
                render_begin_frame();

                if (g_scroll_changed) {
                    // Navigation/scroll-reset: full content redraw.
                    if (old_cursor_px >= 0) {
                        fill_rect(old_cursor_px, old_cursor_py + 2, CHAR_WIDTH, 2, COLOR_BLACK);
                    }
                    redraw_all_visible();
                    if (term_get_scroll_offset() == 0) {
                        draw_cursor();
                    }
                    win_draw_scrollbar(term_get_scroll_offset(), term_get_total_lines());
                    // Flip entire content area + scrollbar.
                    render_end_frame(g_content_x, g_content_y,
                                     g_screen_width - g_content_x,
                                     g_content_h);
                } else {
                    if (wrapped) {
                        // Auto-wrap: erase cursor BEFORE scroll_fb_up,
                        // otherwise scroll moves the cursor pixels up a row
                        // and they become a permanent ghost.
                        if (old_cursor_px >= 0) {
                            fill_rect(old_cursor_px, old_cursor_py + 2, CHAR_WIDTH, 2, COLOR_BLACK);
                        }
                        if (term_get_total_lines() > g_term_rows_vis) {
                            scroll_fb_up();
                        }
                        if (cr > 0) {
                            clear_row_fb(cr - 1);
                            draw_row(cr - 1);
                        }
                        if (cr >= 0) {
                            clear_row_fb(cr);
                            draw_row(cr);
                        }
                        draw_cursor();
                        win_draw_scrollbar(term_get_scroll_offset(), term_get_total_lines());
                        // scroll_fb_up moved everything, flip full content.
                        render_end_frame(g_content_x, g_content_y,
                                         g_screen_width - g_content_x,
                                         g_content_h);
                    } else if (is_empty_enter) {
                        // No command: only scroll + redraw last row.
                        // Erase cursor BEFORE scroll to avoid ghosting.
                        if (old_cursor_px >= 0) {
                            fill_rect(old_cursor_px, old_cursor_py + 2, CHAR_WIDTH, 2, COLOR_BLACK);
                        }
                        if (term_get_total_lines() > g_term_rows_vis) {
                            scroll_fb_up();
                        }
                        int last_row = term_get_visible_rows() - 1;
                        if (last_row >= 0) {
                            clear_row_fb(last_row);
                            draw_row(last_row);
                        }
                        draw_cursor();
                        win_draw_scrollbar(term_get_scroll_offset(), term_get_total_lines());
                        render_end_frame(g_content_x, g_content_y,
                                         g_screen_width - g_content_x,
                                         g_content_h);
                    } else if (is_newline) {
                        // Enter with command: full redraw.
                        // Erase cursor BEFORE scroll to avoid ghosting.
                        if (old_cursor_px >= 0) {
                            fill_rect(old_cursor_px, old_cursor_py + 2, CHAR_WIDTH, 2, COLOR_BLACK);
                        }
                        if (term_get_total_lines() > g_term_rows_vis) {
                            scroll_fb_up();
                        }
                        if (term_get_total_lines() == 1) {
                            fill_rect(g_content_x, g_content_y, g_content_w, g_content_h,
                                      COLOR_BLACK_R, COLOR_BLACK_G, COLOR_BLACK_B);
                        }
                        redraw_all_visible();
                        draw_cursor();
                        win_draw_scrollbar(term_get_scroll_offset(), term_get_total_lines());
                        render_end_frame(g_content_x, g_content_y,
                                         g_screen_width - g_content_x,
                                         g_content_h);
                    } else if (is_backspace) {
                        // Backspace: redraw the row + erase old cursor.
                        if (cr >= 0) {
                            clear_row_fb(cr);
                            draw_row(cr);
                        }
                        if (cr >= 0 && old_cursor_px >= 0) {
                            fill_rect(old_cursor_px, old_cursor_py + 2, CHAR_WIDTH, 2, COLOR_BLACK);
                        }
                        draw_cursor();
                        win_draw_scrollbar(term_get_scroll_offset(), term_get_total_lines());
                        // Dirty: only the modified row (including scrollbar area).
                        int row_y = term_row_to_y(cr) - 2;
                        render_end_frame(g_content_x, row_y,
                                         g_screen_width - g_content_x,
                                         CHAR_STEP_Y + 4);
                    } else {
                        // Normal char: partial row update + cursor.
                        if (cr >= 0 && old_cursor_px >= 0) {
                            fill_rect(old_cursor_px, old_cursor_py + 2, CHAR_WIDTH, 2, COLOR_BLACK);
                        }
                        if (cr >= 0) {
                            draw_row_from(cr, cc_before);
                        }
                        draw_cursor();
                        win_draw_scrollbar(term_get_scroll_offset(), term_get_total_lines());
                        // Dirty: the modified row (from cc_before to end of content).
                        int row_y = term_row_to_y(cr) - 2;
                        render_end_frame(g_content_x, row_y,
                                         g_screen_width - g_content_x,
                                         CHAR_STEP_Y + 4);
                    }
                }
                break;
            }
            case KERNEL_MESSAGE_LBUTTONDOWN:
                render_begin_frame();
                process_mouse(&msg);
                redraw_all_visible();
                if (term_get_scroll_offset() == 0) {
                    draw_cursor();
                }
                win_draw_scrollbar(term_get_scroll_offset(), term_get_total_lines());
                render_end_frame(g_content_x, g_content_y,
                                 g_screen_width - g_content_x,
                                 g_content_h);
                break;
            default:
                break;
            }
        }
    }

    render_shutdown();
    return 0;
}
