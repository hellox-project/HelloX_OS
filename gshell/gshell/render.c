// render.c - Framebuffer rendering for HelloX Graphic Shell
//
// Uses VBE Mode 0x118 (1024x768, 24bpp, BGR pixel order).
// Implements pixel plotting, shape drawing, and coordinate helpers.
// NOTE: Font rendering (draw_char, draw_string, etc.) is now in ttf_render.c

#include "render.h"
#include <string.h>

// Memory allocation: _hx_malloc / _hx_free provided by HelloX's ptmalloc.
extern void* _hx_malloc(unsigned int size);
extern void  _hx_free(void* ptr);

// Global display state
display_t g_display;

// Double buffering support.
// g_physical_fb holds the real framebuffer address.
// g_back_buffer is an off-screen buffer of the same total size.
// When double buffering is active, all drawing goes to g_back_buffer
// via g_display.fb, then render_flip() copies only the content area
// to the real framebuffer.
static unsigned char* g_physical_fb = NULL;  // real framebuffer address
static unsigned char* g_back_buffer = NULL;   // off-screen buffer
static int g_double_buffering = 0;            // 1 = active

// Runtime layout variables (computed from actual screen size)
int g_screen_width  = SCREEN_WIDTH_DEFAULT;
int g_screen_height = SCREEN_HEIGHT_DEFAULT;
int g_term_rows_vis = 0;
int g_content_x     = WINDOW_BORDER;
int g_content_y     = 0;
int g_content_w     = 0;
int g_content_h     = 0;
int g_scrollbar_x   = 0;
int g_scrollbar_y   = 0;
int g_scrollbar_w   = SCROLLBAR_W_DEFAULT;
int g_scrollbar_h   = 0;
int g_title_h       = WINDOW_TITLE_H_DEFAULT;

// ================================================================
// Implementation
// ================================================================

// Initialize graphic mode
int render_init(void) {
    __VBE_INFO vbe_info;
    memset(&vbe_info, 0, sizeof(vbe_info));
    vbe_info.IfInGraphic = 0;     // 0=request graphic mode switch
    vbe_info.GraphicNum = 0x118;  // 1024x768, 24bpp

    // SwitchToGraphic: kernel calls BIOS to set VBE mode.
    // Return value: TRUE(1)=success, FALSE(0)=failure.
    // NOTE: After boot the mode may already be set; subsequent calls
    // may return FALSE even though the mode IS set successfully.
    void* fb = SwitchToGraphic(&vbe_info);
    
    // Populate display info - try from vbe_info first, then hardcoded defaults
    g_display.width  = vbe_info.ModeInfo.xresolution;
    g_display.height = vbe_info.ModeInfo.yresolution;
    g_display.pitch  = vbe_info.ModeInfo.bytesperscanline;
    g_display.bpp    = vbe_info.ModeInfo.bitsperpixel;
    
    // Get framebuffer address: prefer physbaseptr from VBE info
    g_display.fb = (unsigned char*)(unsigned long)vbe_info.ModeInfo.physbaseptr;
    
    // Fallback to hardcoded defaults if VBE info not populated
    if (g_display.width == 0)  g_display.width = SCREEN_WIDTH_DEFAULT;
    if (g_display.height == 0) g_display.height = SCREEN_HEIGHT_DEFAULT;
    if (g_display.pitch == 0)  g_display.pitch = SCREEN_PITCH_DEFAULT;
    if (g_display.bpp == 0)    g_display.bpp = SCREEN_BPP_DEFAULT;
    
    // If fb is still invalid, try common framebuffer addresses
    if (!g_display.fb) {
        // Common LFB addresses: 0xE0000000 (VBE), 0xFD000000 (PCI/VGA)
        g_display.fb = (unsigned char*)0xE0000000;
    }

    // Even if SwitchToGraphic returned FALSE, the mode might already be set
    // from boot. Proceed anyway if we have a framebuffer and valid dimensions.
    if (!g_display.fb || g_display.fb == (void*)-1) {
        return -1;
    }

    // Save real physical framebuffer address for double buffering.
    g_physical_fb = g_display.fb;
    g_back_buffer = NULL;
    g_double_buffering = 0;

    // Compute runtime layout variables from actual screen dimensions.
    // This replaces the compile-time macros in gshell.h so that
    // any VBE mode resolution is handled correctly.
    g_screen_width  = g_display.width;
    g_screen_height = g_display.height;
    g_content_x     = WINDOW_BORDER;
    g_content_y     = g_title_h + WINDOW_BORDER;
    g_content_w     = g_screen_width - g_scrollbar_w - 3 * WINDOW_BORDER;
    g_content_h     = g_screen_height - g_content_y - WINDOW_BORDER;
    g_scrollbar_x   = g_screen_width - g_scrollbar_w - WINDOW_BORDER;
    g_scrollbar_y   = g_content_y;
    g_scrollbar_h   = g_content_h;
    g_term_rows_vis = (g_screen_height - 30) / CHAR_STEP_Y;

    return 0;
}

// Restore text mode
void render_shutdown(void) {
    // Restore real fb address.
    if (g_physical_fb) {
        g_display.fb = g_physical_fb;
    }
    // Free back buffer.
    if (g_back_buffer) {
        _hx_free(g_back_buffer);
        g_back_buffer = NULL;
    }
    g_double_buffering = 0;
    SwitchToText();
    g_display.fb = NULL;
}

// Begin a frame: switch all drawing to the off-screen back buffer.
// Call once at the start of each frame before any draw operations.
void render_begin_frame(void) {
    int total_size;
    if (!g_physical_fb) return;

    total_size = g_display.pitch * g_display.height;

    // Allocate back buffer on first use.
    if (!g_back_buffer) {
        g_back_buffer = (unsigned char*)_hx_malloc((size_t)total_size);
        if (!g_back_buffer) {
            // Fallback: no double buffering.
            g_double_buffering = 0;
            return;
        }
        // Initialize back buffer with current screen content.
        memcpy(g_back_buffer, g_physical_fb, (size_t)total_size);
    }

    g_double_buffering = 1;
    g_display.fb = g_back_buffer;
}

// End a frame: copy a region from back buffer to real framebuffer.
// dirty_x/y/w/h specify the region to copy (in screen coordinates).
// Pass (0,0,0,0) to copy the entire screen.
// For partial updates (single row, scrollbar, etc.), pass the minimal
// bounding rectangle of all changed pixels to reduce copy overhead.
void render_end_frame(int dirty_x, int dirty_y, int dirty_w, int dirty_h) {
    if (!g_double_buffering || !g_physical_fb || !g_back_buffer) {
        // Not in double buffering mode: restore fb just in case.
        if (g_physical_fb) g_display.fb = g_physical_fb;
        g_double_buffering = 0;
        return;
    }

    int bpp = g_display.bpp / 8;
    int pitch = g_display.pitch;

    // (0,0,0,0) means the entire screen.
    if (dirty_w == 0 && dirty_h == 0) {
        dirty_x = 0;
        dirty_y = 0;
        dirty_w = g_display.width;
        dirty_h = g_display.height;
    }

    // Clamp to screen bounds.
    int x1 = dirty_x < 0 ? 0 : dirty_x;
    int y1 = dirty_y < 0 ? 0 : dirty_y;
    int x2 = (dirty_x + dirty_w) > g_display.width ? g_display.width : (dirty_x + dirty_w);
    int y2 = (dirty_y + dirty_h) > g_display.height ? g_display.height : (dirty_y + dirty_h);

    if (y1 >= y2 || x1 >= x2) {
        g_display.fb = g_physical_fb;
        g_double_buffering = 0;
        return;
    }

    // Copy only the dirty rectangle row by row.
    int row;
    int copy_bytes = (x2 - x1) * bpp;
    for (row = y1; row < y2; row++) {
        unsigned char* src = g_back_buffer + row * pitch + x1 * bpp;
        unsigned char* dst = g_physical_fb + row * pitch + x1 * bpp;
        memcpy(dst, src, (size_t)copy_bytes);
    }

    // Restore fb pointer to physical buffer for next frame start.
    g_display.fb = g_physical_fb;
    g_double_buffering = 0;
}

// Put a single pixel (BGR order for VirtualBox VBE)
void put_pixel(int x, int y, unsigned char r, unsigned char g, unsigned char b) {
    if (x < 0 || x >= g_display.width || y < 0 || y >= g_display.height)
        return;
    unsigned char* p = g_display.fb + y * g_display.pitch + x * (g_display.bpp / 8);
    if (g_display.bpp == 32) {
        p[0] = b; p[1] = g; p[2] = r; p[3] = 255;
    } else {
        p[0] = b; p[1] = g; p[2] = r;
    }
}

// Fill a rectangle with a solid color
void fill_rect(int x, int y, int w, int h,
               unsigned char r, unsigned char g, unsigned char b) {
    int x1 = x < 0 ? 0 : x;
    int y1 = y < 0 ? 0 : y;
    int x2 = (x + w) > g_display.width ? g_display.width : (x + w);
    int y2 = (y + h) > g_display.height ? g_display.height : (y + h);
    int row, col;
    int bpp = g_display.bpp / 8;
    int pitch = g_display.pitch;

    for (row = y1; row < y2; row++) {
        unsigned char* p = g_display.fb + row * pitch + x1 * bpp;
        for (col = x1; col < x2; col++) {
            p[0] = b; p[1] = g; p[2] = r;
            if (bpp == 4) p[3] = 255;
            p += bpp;
        }
    }
}

// Draw a horizontal line
void draw_hline(int x, int y, int len,
                unsigned char r, unsigned char g, unsigned char b) {
    fill_rect(x, y, len, 1, r, g, b);
}

// Draw a vertical line
void draw_vline(int x, int y, int len,
                unsigned char r, unsigned char g, unsigned char b) {
    fill_rect(x, y, 1, len, r, g, b);
}

// Draw a rectangle outline
void draw_rect(int x, int y, int w, int h,
               unsigned char r, unsigned char g, unsigned char b) {
    draw_hline(x, y, w, r, g, b);
    draw_hline(x, y + h - 1, w, r, g, b);
    draw_vline(x, y, h, r, g, b);
    draw_vline(x + w - 1, y, h, r, g, b);
}

// NOTE: draw_char, draw_string, draw_utf8_string, cjk_hzk_char, font_draw_text
// are now implemented in ttf_render.c (TrueType font rendering).
// The following functions remain here: term_col_to_x, term_row_to_y.

// Convert terminal column/row to pixel position
int term_col_to_x(int col) {
    return g_content_x + col * CHAR_STEP_X + (CHAR_STEP_X - CHAR_WIDTH) / 2;
}

int term_row_to_y(int row) {
    return g_content_y + row * CHAR_STEP_Y + (CHAR_STEP_Y - CHAR_HEIGHT) / 2;
}
