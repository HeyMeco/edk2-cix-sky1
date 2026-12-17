#!/usr/bin/env python3
from pathlib import Path
import yaml
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]
CFG_PATH = Path(__file__).resolve().parent / "theme.yaml"
OUT_DIR = ROOT / "edk2-project/MdeModulePkg/Universal/DisplayEngineDxe"

FONT_FALLBACKS = [
    "/usr/share/fonts/Adwaita/AdwaitaSans-Regular.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/TTF/DejaVuSans.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
    "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
    "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
    "/usr/share/fonts/noto/NotoSans-Regular.ttf",
    "/usr/share/fonts/truetype/ubuntu/Ubuntu-R.ttf",
]


def hex_to_rgb(h: str):
    h = h.lstrip("#")
    return int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16)


def generate_theme_h(cfg):
    c = cfg["colors"]
    l = cfg["layout"]
    lines = [
        "/** @file",
        "  AUTO-GENERATED from tools/ui/theme.yaml — edit theme.yaml and run build_theme.py.",
        "**/",
        "",
        "#ifndef GUI_THEME_H_",
        "#define GUI_THEME_H_",
        "",
        "#include <Uefi.h>",
        "#include <Protocol/GraphicsOutput.h>",
        "",
        "#define GUI_RGB(r, g, b)  ((EFI_GRAPHICS_OUTPUT_BLT_PIXEL){ (b), (g), (r), 0 })",
        "",
    ]
    for k, v in c.items():
        r, g, b = hex_to_rgb(v)
        lines.append(f"#define COLOR_{k.upper():<16} GUI_RGB (0x{r:02X}, 0x{g:02X}, 0x{b:02X})")

    lines += [
        "",
        f"#define LAYOUT_HEADER_H      {int(l['header_height'])}",
        f"#define LAYOUT_FOOTER_H      {int(l['footer_height'])}",
        f"#define LAYOUT_PADDING       {int(l['padding'])}",
        f"#define LAYOUT_ROW_H         {int(l['row_height'])}",
        f"#define LAYOUT_MAIN_SPLIT    {int(l['main_split_pct'])}",
        f"#define LAYOUT_BORDER_W      {int(l['border_thickness'])}",
        f"#define LAYOUT_ACCENT_BAR_W  {int(l['accent_bar_width'])}",
        f"#define LAYOUT_CARD_PAD      {int(l['card_inner_pad'])}",
        f"#define LAYOUT_MODAL_W       {int(l['modal_width'])}",
        "#define LAYOUT_FONT_SCALE    1",
        "",
        "#endif",
        "",
    ]
    (OUT_DIR / "Theme.h").write_text("\n".join(lines))


def generate_font_atlas(cfg):
    configured_path = cfg["font"]["path"]
    font_size = int(cfg["font"]["size"])
    candidates = [configured_path] + [p for p in FONT_FALLBACKS if p != configured_path]
    resolved_path = next((p for p in candidates if Path(p).is_file()), None)
    if resolved_path is None:
        raise FileNotFoundError(
            f"No usable TTF font found. Checked: {', '.join(candidates)}"
        )
    if resolved_path != configured_path:
        print(f"Note: {configured_path} not found; using fallback font {resolved_path}")

    font = ImageFont.truetype(resolved_path, font_size)
    ascent, descent = font.getmetrics()
    line_height = ascent + descent

    glyphs = []
    bitmap = bytearray()

    for code in range(32, 127):
        ch = chr(code)
        adv = max(1, int(round(font.getlength(ch))))
        bbox = font.getbbox(ch)
        if bbox is None:
            glyphs.append((0, 0, 0, 0, adv, len(bitmap)))
            continue
        x0, y0, x1, y1 = bbox
        gw, gh = max(0, x1 - x0), max(0, y1 - y0)
        if gw == 0 or gh == 0:
            glyphs.append((0, 0, 0, 0, adv, len(bitmap)))
            continue
        img = Image.new("L", (gw, gh), 0)
        draw = ImageDraw.Draw(img)
        draw.text((-x0, -y0), ch, font=font, fill=255)
        offset = len(bitmap)
        bitmap.extend(img.tobytes())
        glyphs.append((gw, gh, x0, y0, adv, offset))

    lines = [
        "/** @file",
        "  AUTO-GENERATED anti-aliased TTF font atlas from tools/ui/theme.yaml.",
        "**/",
        "",
        "#ifndef GUI_FONT_ATLAS_H_",
        "#define GUI_FONT_ATLAS_H_",
        "",
        "#include <Uefi.h>",
        "",
        f"#define GUI_FONT_LINE_HEIGHT  {line_height}",
        f"#define GUI_FONT_ASCENT       {ascent}",
        "#define GUI_FONT_FIRST_CHAR   32",
        "#define GUI_FONT_LAST_CHAR    126",
        "",
        "typedef struct {",
        "  UINT8   Width;",
        "  UINT8   Height;",
        "  INT8    XOffset;",
        "  INT8    YOffset;",
        "  UINT8   Advance;",
        "  UINT32  DataOffset;",
        "} GUI_FONT_GLYPH;",
        "",
        "STATIC CONST GUI_FONT_GLYPH  mFontGlyphs[95] = {",
    ]
    for idx, (w, h, xo, yo, adv, off) in enumerate(glyphs):
        ch_lbl = repr(chr(32 + idx)).replace("*/", "* /")
        lines.append(f"  {{ {w:3d}, {h:3d}, {xo:4d}, {yo:4d}, {adv:3d}, {off:6d} }}, // {ch_lbl}")
    lines += [
        "};",
        "",
        f"STATIC CONST UINT8  mFontBitmap[{max(1, len(bitmap))}] = {{",
    ]
    for i in range(0, len(bitmap), 16):
        chunk = ", ".join(f"0x{b:02X}" for b in bitmap[i : i + 16])
        lines.append(f"  {chunk},")
    if not bitmap:
        lines.append("  0x00")
    lines += [
        "};",
        "",
        "#endif",
        "",
    ]
    (OUT_DIR / "FontAtlas.h").write_text("\n".join(lines))


def main():
    cfg = yaml.safe_load(CFG_PATH.read_text())
    generate_theme_h(cfg)
    generate_font_atlas(cfg)
    print(f"Generated {OUT_DIR / 'Theme.h'} and {OUT_DIR / 'FontAtlas.h'}")


if __name__ == "__main__":
    main()
