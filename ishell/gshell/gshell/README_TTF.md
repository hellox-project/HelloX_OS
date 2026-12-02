# TTF Font Upgrade - Deployment Guide

## What Changed

| Before | After |
|--------|-------|
| HZK16 16×16 dot-matrix font embedded in `.text` (267KB) | TrueType font `font.ttf` loaded from filesystem (259KB) |
| ASCII 8×16 bitmap font embedded in font_data.c | stb_truetype.h renders text using Maple Mono |
| UTF-8→GB2312 conversion via u2g_table.h | Unicode codepoints passed directly to stbtt |
| Rendering: 8×16 ASCII + 16×16 CJK fixed size | Rendering: configurable 24px height, anti-aliased |
| `hzk16_embed.s`, `font_data.c`, `u2g_table.h` source files | Removed (no longer needed) |

## Files

- `gshell.exe` → (117KB) gshell binary, placed in VHD (replaces old one)
- `font.ttf` → (259KB) Maple Mono (monospace TTF), placed in VHD root

## Deployment

1. Copy `gshell.exe` to VHD (same as before)
2. Copy `font.ttf` to VHD root (`\font.ttf`)
3. Boot HelloX, gshell will render in Maple Mono

### Manual VHD Deployment

```bash
# Mount VHD
sudo losetup -fP /path/to/hellox.vhd
sudo mount /dev/loopXp1 /mnt/vhd
# Copy files
sudo cp gshell.exe /mnt/vhd/
sudo cp font.ttf /mnt/vhd/
# Unmount
sudo umount /mnt/vhd
sudo losetup -d /dev/loopX
```

## Verification

On boot, gshell should display:
- Title bar with "[system-view]" in TTF
- Clean monospace Maple Mono at 24px
- ASCII characters in crisp monospace rendering
- Font metrics display (Height, advance)
- Cursor aligns with glyph baselines

## Troubleshooting

- **No text at all** → Font file not found. Check `\font.ttf` exists on VHD
- **Garbage characters** → UTF-8 parsing issue in `draw_utf8_string`
- **System crash on boot** → GPU or framebuffer init issue
- **Slow rendering** → Each glyph is rasterized fresh. Cache optimization can be added later

## Future Optimizations

1. **Glyph cache**: LRU cache of recently used glyph bitmaps
2. **CJK support**: Merge Maple Mono with CJK font for Chinese text rendering
3. **Font fallback**: Try multiple font files if glyph missing
4. **Pre-rasterized ASCII**: Cache all 95 ASCII glyphs at init time
