/** @file
  AUTO-GENERATED from tools/ui/theme.yaml — edit theme.yaml and run build_theme.py.
**/

#ifndef GUI_THEME_H_
#define GUI_THEME_H_

#include <Uefi.h>
#include <Protocol/GraphicsOutput.h>

#define GUI_RGB(r, g, b)  ((EFI_GRAPHICS_OUTPUT_BLT_PIXEL){ (b), (g), (r), 0 })

#define COLOR_BG_MAIN          GUI_RGB (0x12, 0x15, 0x1A)
#define COLOR_BG_HEADER        GUI_RGB (0x1A, 0x1F, 0x27)
#define COLOR_BG_CARD          GUI_RGB (0x1E, 0x24, 0x2E)
#define COLOR_BG_ROW_HOVER     GUI_RGB (0x29, 0x32, 0x41)
#define COLOR_BG_FOOTER        GUI_RGB (0x16, 0x1A, 0x21)
#define COLOR_BG_MODAL         GUI_RGB (0x22, 0x29, 0x36)
#define COLOR_BORDER           GUI_RGB (0x33, 0x3D, 0x4D)
#define COLOR_ACCENT           GUI_RGB (0xFF, 0x6B, 0x1A)
#define COLOR_TEXT_PRIMARY     GUI_RGB (0xEC, 0xF0, 0xF5)
#define COLOR_TEXT_SECONDARY   GUI_RGB (0x9A, 0xA6, 0xB8)
#define COLOR_TEXT_DIM         GUI_RGB (0x63, 0x6E, 0x7E)
#define COLOR_CURSOR_FILL      GUI_RGB (0xFF, 0xFF, 0xFF)
#define COLOR_CURSOR_OUTLINE   GUI_RGB (0x10, 0x10, 0x10)

#define LAYOUT_HEADER_H      84
#define LAYOUT_FOOTER_H      52
#define LAYOUT_PADDING       24
#define LAYOUT_ROW_H         54
#define LAYOUT_MAIN_SPLIT    62
#define LAYOUT_BORDER_W      2
#define LAYOUT_ACCENT_BAR_W  5
#define LAYOUT_CARD_PAD      16
#define LAYOUT_MODAL_W       680
#define LAYOUT_FONT_SCALE    1

#endif
