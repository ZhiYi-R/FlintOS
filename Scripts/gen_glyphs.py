"""Generate bitmap glyphs for math symbols.

Renders 14 math symbols from ``fonts/Assets/unifont-17.0.04.otf`` at 16 px,
crops to the target cell height from the bottom edge, thresholds to 1-bit
C/C++ arrays and writes preview PNGs
to ``Scripts/glyphs3/``.

Run with uv from the repository root::

    uv run --project Scripts python Scripts/gen_glyphs.py
"""

from __future__ import annotations

import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

GLYPH_NAMES = [
    "pi",
    "sqrt",
    "integ",
    "infin",
    "leq",
    "geq",
    "neq",
    "arrow",
    "alpha",
    "beta",
    "theta",
    "Sigma",
    "times",
    "divide",
]

GLYPH_CODES = [
    0x03C0,
    0x221A,
    0x222B,
    0x221E,
    0x2264,
    0x2265,
    0x2260,
    0x2192,
    0x03B1,
    0x03B2,
    0x03B8,
    0x03A3,
    0x00D7,
    0x00F7,
]

SIZES = [
    (8, 5, "5x8"),
    (12, 6, "6x12"),
    (14, 7, "7x14"),
    (16, 8, "8x16"),
]

FONT_PATH = Path(__file__).resolve().parent.parent / "fonts" / "Assets" / "unifont-17.0.04.otf"


def find_font_path() -> Path:
    """Return the bundled Unifont path."""
    if not FONT_PATH.exists():
        raise FileNotFoundError(f"Bundled font not found at {FONT_PATH}")
    return FONT_PATH


def render_glyph(
    code: int,
    name: str,
    target_h: int,
    target_w: int,
    label: str,
    font: ImageFont.FreeTypeFont,
    out_dir: Path,
) -> str:
    """Render one glyph at native 16 px, keep bottommost ``target_h`` rows."""
    char = chr(code)

    native = Image.new("L", (16, 16), 255)
    draw = ImageDraw.Draw(native)
    draw.text((0, -1), char, font=font, fill=0)

    TH = 128

    if target_h >= 16:
        # 8x16 — full render
        cp = native.load()
        bytes_: list[int] = []
        for y in range(16):
            b = 0
            for x in range(min(target_w, 16)):
                if cp[x, y] < TH:
                    b |= 0x80 >> x
            bytes_.append(b)
    else:
        # Smaller sizes: bottommost target_h rows
        crop_top = 16 - target_h
        crop = native.crop((0, crop_top, target_w, 16))
        cp = crop.load()
        bytes_: list[int] = []
        for y in range(crop.height):
            b = 0
            for x in range(min(target_w, crop.width)):
                if cp[x, y] < TH:
                    b |= 0x80 >> x
            bytes_.append(b)

    # Write debug preview image rebuilt from packed bytes.
    out_dir.mkdir(parents=True, exist_ok=True)
    debug = Image.new("L", (target_w, target_h), 255)
    for y in range(target_h):
        for x in range(target_w):
            if bytes_[y] & (0x80 >> x):
                debug.putpixel((x, y), 0)
    debug.save(out_dir / f"{name}_{label}.png")

    hex_parts = ",".join(f"0x{b:02X}" for b in bytes_)
    return f"    /* {name:<6} */ {hex_parts},"


def main() -> int:
    """Entry point."""
    script_dir = Path(__file__).resolve().parent
    out_dir = script_dir / "glyphs3"

    font_path = find_font_path()
    font = ImageFont.truetype(str(font_path), 16)

    for target_h, target_w, label in SIZES:
        print(f"// --- {label} ---")
        for code, name in zip(GLYPH_CODES, GLYPH_NAMES):
            line = render_glyph(code, name, target_h, target_w, label, font, out_dir)
            print(line)

    print(f"Done: {out_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
