// gshell.h - Graphic Shell for HelloX
// Common structures and definitions.

#ifndef __GSHELL_H__
#define __GSHELL_H__

#include "hellox.h"
#include "font.h"

/* gshell version string. */
#define HELLOX_GSHELL_TITLE "HelloX OS Graphic Shell[0.5.4]"

// VBE mode defaults (overridden at runtime by render_init).
#define SCREEN_WIDTH_DEFAULT   1024
#define SCREEN_HEIGHT_DEFAULT  768
#define SCREEN_BPP_DEFAULT     24
#define SCREEN_PITCH_DEFAULT   (SCREEN_WIDTH_DEFAULT * 3)

// Character cell size (using font.h constants)
// Defined in font.h: CHAR_WIDTH, CHAR_HEIGHT, CHAR_STEP_X, CHAR_STEP_Y

// Terminal dimensions (80 cols)
#define TERM_COLS       80
#define TERM_BUF_LINES  1024

// Window layout defaults
#define WINDOW_TITLE_H_DEFAULT  24    // title bar height
#define WINDOW_BORDER      2          // border width (rarely changes)
#define SCROLLBAR_W_DEFAULT 16        // scrollbar width

// Runtime layout variables (set by render_init after SwitchToGraphic)
extern int g_screen_width;
extern int g_screen_height;
extern int g_term_rows_vis;
extern int g_content_x;
extern int g_content_y;
extern int g_content_w;
extern int g_content_h;
extern int g_scrollbar_x;
extern int g_scrollbar_y;
extern int g_scrollbar_w;
extern int g_scrollbar_h;
extern int g_title_h;

// Terminal
#define PROMPT "[system-view] "

// Ubuntu terminal color scheme
#define COLOR_BLACK     0x00, 0x00, 0x00
#define COLOR_BLACK_R   0x00
#define COLOR_BLACK_G   0x00
#define COLOR_BLACK_B   0x00
#define COLOR_WHITE     0xFF, 0xFF, 0xFF
#define COLOR_GREEN     0x00, 0xFF, 0x00

// Terminal background: black (classic terminal look)
#define COLOR_DARK      0x00, 0x00, 0x00

// Title bar: dark purple (#2D0922 → BGR: 0x22, 0x09, 0x2D)
#define COLOR_TITLE_BG  0x22, 0x09, 0x2D
#define COLOR_TITLE_FG  0xCC, 0xCC, 0xCC

// Border: purple tint to match title
#define COLOR_BORDER    0x3A, 0x15, 0x35

// Scrollbar: subtle dark
#define COLOR_SCROLL_BG     0x10, 0x05, 0x12
#define COLOR_SCROLL_BAR    0x44, 0x18, 0x3A

// Cursor: light green underscore (Ubuntu cursor style)
#define COLOR_CURSOR    0x44, 0xFF, 0x44

// Prompt: Ubuntu terminal green `\e[01;32m`
#define COLOR_PROMPT        0x44, 0xBB, 0x44
#define COLOR_PROMPT_R      0x44
#define COLOR_PROMPT_G      0xBB
#define COLOR_PROMPT_B      0x44

// User input text: bright blue (like modern terminals)
#define COLOR_INPUT         0x66, 0xAA, 0xFF
#define COLOR_INPUT_R       0x66
#define COLOR_INPUT_G       0xAA
#define COLOR_INPUT_B       0xFF

// Command output text: bright white
#define COLOR_OUTPUT        0xFF, 0xFF, 0xFF
#define COLOR_OUTPUT_R      0xFF
#define COLOR_OUTPUT_G      0xFF
#define COLOR_OUTPUT_B      0xFF

// Dim/status text
#define COLOR_STATUS    0x66, 0x66, 0x66

// Colors as packed struct nk_color-style
typedef struct {
    unsigned char b, g, r, a;
} gs_color_t;

#define GS_COLOR(r, g, b) {(unsigned char)(b), (unsigned char)(g), (unsigned char)(r), 255}

// Terminal cell: one character on screen
typedef struct {
    unsigned char ch;       // ASCII character (0 = empty)
    unsigned char attr;     // attribute flags (future use)
} term_cell_t;

// Dirty rectangle for partial update
typedef struct {
    int x1, y1, x2, y2;    // inclusive coordinates
} dirty_rect_t;

// Font data structure
typedef struct {
    unsigned char data[16];  // 16 bytes per character (8x16 bitmap)
} font_char_t;

// Display state (passed around)
typedef struct {
    unsigned char* fb;       // framebuffer pointer
    int width, height;
    int pitch;
    int bpp;
} display_t;

// Global display info (extern)
extern display_t g_display;

#endif // __GSHELL_H__
