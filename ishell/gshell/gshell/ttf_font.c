// ttf_font.c - TrueType font rendering engine for HelloX gshell
//
// Uses stb_truetype.h to render TrueType fonts loaded from the filesystem.
// Font file path: "font.ttf" (Ubuntu Sans Mono, on HelloX file system root)
//
// FPU must be initialized by the kernel/GUI layer before calling ttf_init().
// Math functions use HelloX C library math.h (double-precision versions).
//
// stb_truetype.h integration:
//   1. Define STB_TRUETYPE_IMPLEMENTATION before including
//   2. Uses stbtt_InitFont() to initialize from loaded font data
//   3. Uses stbtt_GetCodepointBitmap() to get glyph bitmaps
//   4. Font data is loaded via fopen/fread/fclose, stored in _hx_malloc'd buffer
//   5. All glyph rendering is to 8bpp grayscale with anti-aliasing

// ================================================================
// size_t and NULL must be defined before stb_truetype.h internal usage
// ================================================================
typedef unsigned int size_t;
#ifndef NULL
#define NULL ((void*)0)
#endif

// ================================================================
// Override stbtt dependencies BEFORE including implementation
// ================================================================

// Math functions - use double-precision math.h functions
// stbtt expects float, implicit conversion works fine
#define STBTT_sqrt(x)      ((float)sqrt((double)(x)))
#define STBTT_fabs(x)      ((float)fabs((double)(x)))
#define STBTT_fmod(x,y)    ((float)fmod((double)(x),(double)(y)))
#define STBTT_cos(x)       ((float)cos((double)(x)))
#define STBTT_acos(x)      ((float)acos((double)(x)))
#define STBTT_pow(x,y)     ((float)pow((double)(x),(double)(y)))

#define STBTT_malloc(x,u)  _hx_malloc(x)
#define STBTT_free(x,u)    _hx_free(x)
#define STBTT_assert(x)    ((void)0)
#define STBTT_strlen(x)    strlen(x)
#define STBTT_memcpy       memcpy
#define STBTT_memset       memset
// Custom ifloor/iceil for proper subpixel rounding.
// stb_truetype uses these to compute glyph bitmap bounding boxes.
// The default STBTT_ifloor(x) = (int)(x) rounds toward zero — wrong for
// negative values (top edge). STBTT_iceil(x) = (int)(x) rounds toward zero
// for positives — wrong for right edge. Both produce 1px clipping on the
// top and right sides of glyphs, which has been a long-standing bug.
// We use integer arithmetic to avoid linking math.h ceil/floor.
#define STBTT_ifloor(x)    ((int)(x) - ((x) < 0 && (int)(x) != (x)))
#define STBTT_iceil(x)     ((int)(x) + ((x) > 0 && (int)(x) != (x)))
// Equivalent:
//   ifloor(x) = floor(x)  — subtract 1 if x is negative and not integer
//   iceil(x)  = ceil(x)   — add 1 if x is positive and not integer

// ================================================================
// stb_truetype implementation
// ================================================================
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC

// External symbol declarations for _hx_malloc/_hx_free, strlen, memcpy, memset
extern void* _hx_malloc(unsigned int size);
extern void  _hx_free(void* ptr);
extern unsigned int strlen(const char* s);
extern void* memcpy(void* dest, const void* src, unsigned int n);
extern void* memset(void* s, int c, unsigned int n);

// stb_truetype implementation block uses sqrt/fabs/etc. functions.
// Provide forward declarations here since we can't include math.h before
// (hellox math.h pulls in __hxcomm.h and deep include chains).
// These match the signatures from math.h.
extern double sqrt(double);
extern double fabs(double);
extern double fmod(double, double);
extern double cos(double);
extern double acos(double);
extern double pow(double, double);

#include "stb_truetype.h"

// ================================================================
// Now include HelloX headers for runtime functions
// ================================================================
#include "hellox.h"
#include "ttf_font.h"
#include <io.h>       // for fopen/fread/fclose/fseek/ftell
#include <stdio.h>    // for SEEK_SET, SEEK_END
#include <math.h>     // for sqrt/fabs/fmod/cos/acos/pow

// ================================================================
// State
// ================================================================

static stbtt_fontinfo g_font_info;
static unsigned char* g_font_data = NULL;
static int g_font_size = 0;
static int g_initialized = 0;

// Cached metrics
static int g_font_ascent = 0;
static int g_font_descent = 0;
static int g_font_linegap = 0;
static float g_scale = 1.0f;

// ================================================================
// Font file loading (using HelloX C library I/O)
// ================================================================

static int load_font_file(const char* path) {
    FILE* fp;
    long file_size;
    size_t bytes_read;

    // Open font file in binary mode
    fp = fopen(path, "rb");
    if (fp == NULL) {
        return -1;
    }

    // Get file size
    fseek(fp, 0, SEEK_END);
    file_size = ftell(fp);
    if (file_size <= 0 || file_size > 20 * 1024 * 1024) {  // sanity: max 10MB
        fclose(fp);
        return -1;
    }
    fseek(fp, 0, SEEK_SET);

    // Allocate buffer
    g_font_data = (unsigned char*)_hx_malloc((unsigned int)file_size);
    if (!g_font_data) {
        fclose(fp);
        return -1;
    }

    // Read file content
    bytes_read = fread(g_font_data, 1, (size_t)file_size, fp);
    if (bytes_read != (size_t)file_size) {
        _hx_free(g_font_data);
        g_font_data = NULL;
        fclose(fp);
        return -1;
    }
    g_font_size = (int)file_size;

    fclose(fp);
    return 0;
}

// ================================================================
// Public API
// ================================================================

int ttf_init(void) {
    int offset;
    int ascent, descent, linegap;

    if (g_initialized) {
        return 0;  // already initialized
    }

    // Step 1: Load font file
    if (load_font_file("font.ttf") != 0) {
        // Try with backslash root prefix
        if (load_font_file("c:\\gui\\ishell.ttf") != 0) {
            return -1;  // FILE_LOAD_FAILED
        }
    }

    // Step 2: Get font offset
    offset = stbtt_GetFontOffsetForIndex(g_font_data, 0);
    if (offset < 0) {
        _hx_free(g_font_data);
        g_font_data = NULL;
        return -2;  // BAD_FONT_OFFSET
    }

    // Step 3: Initialize stbtt
    if (!stbtt_InitFont(&g_font_info, g_font_data, offset)) {
        _hx_free(g_font_data);
        g_font_data = NULL;
        return -3;  // STBTT_INIT_FAILED
    }

    // Step 4: Cache metrics (this is where FPU is needed)
    stbtt_GetFontVMetrics(&g_font_info, &ascent, &descent, &linegap);
    g_font_ascent = ascent;
    g_font_descent = descent;
    g_font_linegap = linegap;
    g_scale = stbtt_ScaleForPixelHeight(&g_font_info, (float)TTF_FONT_PIXEL_HEIGHT);

    g_initialized = 1;
    return 0;  // SUCCESS
}

void ttf_shutdown(void) {
    if (g_font_data) {
        _hx_free(g_font_data);
        g_font_data = NULL;
    }
    g_initialized = 0;
}

int ttf_get_font_height(void) {
    if (!g_initialized) return TTF_FONT_PIXEL_HEIGHT;
    int h = (int)((g_font_ascent - g_font_descent) * g_scale + 0.5f);
    if (h < 1) h = TTF_FONT_PIXEL_HEIGHT;
    return h;
}

int ttf_get_baseline(void) {
    if (!g_initialized) return (int)(TTF_FONT_PIXEL_HEIGHT * 0.75f);
    return (int)(g_font_ascent * g_scale + 0.5f);
}

int ttf_get_char_advance(int unicode_codepoint) {
    if (!g_initialized) return 8;
    int advance, lsb;
    stbtt_GetCodepointHMetrics(&g_font_info, unicode_codepoint, &advance, &lsb);
    return (int)(advance * g_scale + 0.5f);
}

int ttf_render_glyph(int unicode_codepoint,
                     unsigned char** out_bitmap,
                     int* out_w, int* out_h,
                     int* out_xoff, int* out_yoff) {
    if (!g_initialized) return -1;

    *out_bitmap = stbtt_GetCodepointBitmap(
        &g_font_info, g_scale, g_scale,
        unicode_codepoint,
        out_w, out_h,
        out_xoff, out_yoff
    );

    if (!*out_bitmap) return -1;

    return 0;
}

void ttf_free_bitmap(unsigned char* bitmap) {
    if (bitmap) {
        stbtt_FreeBitmap(bitmap, NULL);
    }
}

int ttf_is_ready(void) {
    return g_initialized;
}

int ttf_has_glyph(int unicode_codepoint) {
    if (!g_initialized || !g_font_data) return 0;
    int glyph_index = stbtt_FindGlyphIndex(&g_font_info, unicode_codepoint);
    /* stbtt returns 0 for .notdef (glyph not found) */
    return (glyph_index != 0) ? 1 : 0;
}
