#!/usr/bin/env python3
"""Generate one 56×56 app picker icon with Pillow and the bundled Font Awesome 5 font."""

import argparse
import re
import struct
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

APP_DIR = Path(__file__).resolve().parent.parent
FONT = APP_DIR / "lvgl_editor/fonts/FontAwesome5-Solid+Brands+Regular.woff"
OUT_DIR = APP_DIR / "src/images/binaries/S"
SIZE = 56
SCALE = 4


def mix(color, other, amount):
    return tuple(round(c + (o - c) * amount) for c, o in zip(color, other))


def glyph_mask(glyph, box):
    font = ImageFont.truetype(str(FONT), box)
    mask = font.getmask(glyph)
    if not mask.getbbox():
        raise ValueError(f"U+{ord(glyph):04X} is missing from {FONT.name}")
    size = int(box * (box / max(mask.size)))
    mask = font.font_variant(size=max(1, size)).getmask(glyph, "L")
    return Image.frombytes("L", mask.size, bytes(mask))


def render(glyph, color, scale, folder):
    size = SIZE * SCALE
    mask = glyph_mask(glyph, int(size * scale))
    x, y = (size - mask.width) // 2, (size - mask.height) // 2
    icon = Image.new("RGBA", (size, size), "#1A1D24")
    draw = ImageDraw.Draw(icon)
    if folder:
        edge = size - 1 - SCALE
        draw.ellipse((SCALE, SCALE, edge, edge), outline=mix(color, (0, 0, 0), 0.25), width=2 * SCALE)
        ink = color
    else:
        top = mix(color, (255, 255, 255), 0.22)
        bottom = mix(color, (0, 0, 0), 0.22)
        for row in range(size):
            draw.line((0, row, size, row), fill=mix(top, bottom, row / (size - 1)))
        shadow = Image.new("RGBA", icon.size)
        shade = mix(color, (0, 0, 0), 0.6) + (110,)
        shadow.paste(Image.new("RGBA", mask.size, shade), (x, y + SCALE), mask)
        icon.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(SCALE)))
        ink = (255, 255, 255)

    symbol = Image.new("RGBA", icon.size)
    symbol.paste(Image.new("RGBA", mask.size, ink), (x, y), mask)
    icon.alpha_composite(symbol)
    disc = Image.new("L", icon.size)
    ImageDraw.Draw(disc).ellipse((0, 0, size - 1, size - 1), fill=255)
    icon.putalpha(disc)
    return icon.resize((SIZE, SIZE), Image.Resampling.LANCZOS)


def write_rgb565a8(icon, path):
    """LVGL v9 header followed by RGB565 pixels and a separate alpha plane."""
    data = bytearray(struct.pack("<BBHHHHH", 0x19, 0x14, 0, SIZE, SIZE, SIZE * 2, 0))
    rgba = icon.tobytes()
    for r, g, b, _ in struct.iter_unpack("4B", rgba):
        data += struct.pack("<H", ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3))
    data += rgba[3::4]
    path.write_bytes(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__, epilog="Example: %(prog)s app my_app f0eb 3b82f6")
    parser.add_argument("kind", choices=("app", "folder"))
    parser.add_argument("name", help="Resource name without the app_icon_ or folder_icon_ prefix")
    parser.add_argument("glyph", help="Font Awesome 5 Unicode value in hex, e.g. f0eb")
    parser.add_argument("color", help="Disc or folder accent color in hex (RRGGBB)")
    parser.add_argument("--scale", type=float, default=0.54, help="Glyph size relative to the disc (default 0.54)")
    parser.add_argument("--preview", type=Path, help="Write a PNG here without updating the .bin")
    args = parser.parse_args()

    if not re.fullmatch(r"[a-z0-9_]+", args.name):
        parser.error("Use lowercase letters, digits and underscores for the resource name")
    if not re.fullmatch(r"(?:0x)?[0-9a-fA-F]{4}", args.glyph):
        parser.error("Expected a four-digit hex glyph code")
    if not re.fullmatch(r"#?[0-9a-fA-F]{6}", args.color):
        parser.error("Expected a six-digit RGB color")
    if not 0.1 <= args.scale <= 1:
        parser.error("--scale must be between 0.1 and 1")

    color = tuple(bytes.fromhex(args.color.lstrip("#")))
    try:
        icon = render(chr(int(args.glyph, 16)), color, args.scale, args.kind == "folder")
    except ValueError as exc:
        parser.error(str(exc))

    if args.preview:
        icon.save(args.preview, "PNG")
    else:
        path = OUT_DIR / f"{args.kind}_icon_{args.name}.bin"
        write_rgb565a8(icon, path)
        print(f"Wrote {path} (ZSW_LV_IMG_USE({path.stem}))")


if __name__ == "__main__":
    main()
