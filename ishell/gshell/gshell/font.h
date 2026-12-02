// font.h - Font metrics and display constants
//
// NOTE: TrueType font rendering is now done via ttf_font.h/ttf_font.c
//       using the stb_truetype engine. This file only provides font
//       metric constants for terminal layout calculations.

#ifndef __FONT_H__
#define __FONT_H__

// ================================================================
// Font metrics (for terminal layout calculations)
// These are approximate values used for screen layout.
// The actual rendered glyph sizes come from TTF.
// ================================================================

// Character cell dimensions (pixels)
// These are set to match Ubuntu Mono at 15px (advance ~7.5px).
#define CHAR_WIDTH      10      // Average ASCII character width
#define CHAR_HEIGHT     21      // Font pixel height
#define CHAR_STEP_X     8       // Horizontal advance (width + spacing)
#define CHAR_STEP_Y     26      // Vertical advance (height + spacing)

// Backward compatibility aliases (used by some terminal code)
#define FONT_ASC_WIDTH  CHAR_WIDTH
#define FONT_ASC_HEIGHT CHAR_HEIGHT
#define FONT_ASC_STEP_X CHAR_STEP_X
#define FONT_ASC_STEP_Y CHAR_STEP_Y
#define FONT_CN_WIDTH   CHAR_WIDTH     // CJK chars wider in TTF
#define FONT_CN_HEIGHT  CHAR_HEIGHT
#define FONT_CN_STEP_X  (CHAR_STEP_X * 2)  // CJK roughly 2x width
#define FONT_CN_STEP_Y  CHAR_STEP_Y

#endif // __FONT_H__
