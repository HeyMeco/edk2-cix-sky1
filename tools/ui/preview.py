#!/usr/bin/env python3
import subprocess
from pathlib import Path
import yaml
from PIL import Image, ImageDraw, ImageFont

CFG_PATH = Path(__file__).resolve().parent / "theme.yaml"
OUT_PNG = Path("/tmp/uefi-preview.png")

MOCK_ITEMS = [
    ("text",   "Orange Pi 6 Plus BIOS",     "2026Q3 (12/15/2026)", "Firmware build version."),
    ("text",   "Processor",                 "CIX Sky1 12-Core",    "4x A720 + 4x A720 + 4x A520"),
    ("text",   "Memory",                    "32768 MB LPDDR5",     "Total installed system memory."),
    ("oneof",  "Select Language",           "English",             "Choose the UEFI Setup display language."),
    ("ref",    "CIX System Manager",        ">",                   "Configure SoC, fan, thermal & power options."),
    ("ref",    "Advanced",                  ">",                   "PCIe, USB, ACPI, and platform configuration."),
    ("check",  "Quiet Boot Splash",         "ON",                  "Display graphical boot logo during POST."),
    ("ref",    "Boot Manager",              ">",                   "Pick a one-shot boot entry or device."),
    ("ref",    "Boot Maintenance Manager",  ">",                   "Manage boot order and UEFI shell options."),
]


def main():
    cfg = yaml.safe_load(CFG_PATH.read_text())
    w, h = cfg["screen"]["width"], cfg["screen"]["height"]
    c = cfg["colors"]
    l = cfg["layout"]

    font = ImageFont.truetype(cfg["font"]["path"], int(cfg["font"]["size"]))
    img = Image.new("RGB", (w, h), c["bg_main"])
    d = ImageDraw.Draw(img)

    hh = l["header_height"]
    fh = l["footer_height"]
    pad = l["padding"]
    rh = l["row_height"]
    bw = l["border_thickness"]
    abw = l["accent_bar_width"]
    cpad = l["card_inner_pad"]

    # Header
    d.rectangle([0, 0, w, hh], fill=c["bg_header"])
    d.rectangle([0, hh - 3, w, hh], fill=c["accent"])
    d.text((pad, (hh - font.size) // 2 - 2), "Front Page", font=font, fill=c["text_primary"])
    tele = "Orange Pi 6 Plus | CIX Sky1 | 2026-12-15 15:25"
    tw = d.textlength(tele, font=font)
    d.text((w - pad - tw, (hh - font.size) // 2 - 2), tele, font=font, fill=c["text_secondary"])

    # Cards
    main_x = pad
    main_y = hh + pad
    main_w = (w * l["main_split_pct"]) // 100 - pad
    main_h = h - hh - fh - pad * 2
    help_x = main_x + main_w + pad
    help_w = w - help_x - pad

    d.rectangle([main_x, main_y, main_x + main_w, main_y + main_h], fill=c["bg_card"], outline=c["border"], width=bw)
    d.rectangle([help_x, main_y, help_x + help_w, main_y + main_h], fill=c["bg_card"], outline=c["border"], width=bw)

    selected = 3
    for i, (kind, label, val, _) in enumerate(MOCK_ITEMS):
        ry = main_y + cpad + i * rh
        if i == selected:
            d.rectangle([main_x + 8, ry, main_x + main_w - 8, ry + rh - 4], fill=c["bg_row_hover"])
            d.rectangle([main_x + 8, ry, main_x + 8 + abw, ry + rh - 4], fill=c["accent"])

        lbl_col = c["text_secondary"] if kind == "text" else c["text_primary"]
        ty = ry + (rh - 4 - font.size) // 2 - 2
        d.text((main_x + 28, ty), label, font=font, fill=lbl_col)

        val_text = f"[{val}]" if kind in ("oneof", "check") else val
        val_col = c["accent"] if (kind == "check" and val == "ON") else c["text_secondary"]
        vw = d.textlength(val_text, font=font)
        d.text((main_x + main_w - 28 - vw, ty), val_text, font=font, fill=val_col)

    # Help panel
    d.text((help_x + 20, main_y + 18), "HELP / INFO", font=font, fill=c["accent"])
    d.rectangle([help_x + 20, main_y + 56, help_x + help_w - 20, main_y + 58], fill=c["border"])
    d.text((help_x + 20, main_y + 76), MOCK_ITEMS[selected][3], font=font, fill=c["text_secondary"])

    # Footer
    d.rectangle([0, h - fh, w, h], fill=c["bg_footer"])
    d.rectangle([0, h - fh, w, h - fh + 2], fill=c["border"])
    d.text((pad, h - fh + (fh - font.size) // 2 - 2),
           "Up/Down: Navigate   Enter/Click: Edit   Esc: Back   F10: Save",
           font=font, fill=c["text_secondary"])

    img.save(OUT_PNG)
    print(f"Saved preview -> {OUT_PNG}")
    subprocess.Popen(["xdg-open", str(OUT_PNG)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


if __name__ == "__main__":
    main()
