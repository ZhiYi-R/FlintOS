"""Generate FlintOS Hexagonal Flint Crest SVG assets and LCD bitmaps.

Single source of truth for the canonical vector geometry:
  - Docs/Images/flintos-logo.svg          (256x256 square icon crest)
  - Docs/Images/flintos-banner-light.svg  (640x160 GitHub README light-theme banner)
  - Docs/Images/flintos-banner-dark.svg   (640x160 GitHub README dark-theme banner)
  - fonts/logo.h                          (144x40 8bpp-quantized Bootloader splash)
  - Frontends/classic/flint_emblem.h        (28x30 packed 4bpp System Info emblem)

Run from the repository root::

    uv run --project Scripts python Scripts/gen_logo.py
"""

from __future__ import annotations

from pathlib import Path
from typing import Iterable, Sequence

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent

Point = tuple[float, float]
Cmd = tuple[str, tuple[float, ...]]

# ---------------------------------------------------------------------------
# Canonical Hexagonal Flint Crest (256x256 coordinate space)
# ---------------------------------------------------------------------------
HEX_VERTICES: list[Point] = [
    (128.0, 16.0),   # V0 top
    (225.0, 72.0),   # V1 upper-right
    (225.0, 184.0),  # V2 lower-right
    (128.0, 240.0),  # V3 bottom
    (31.0, 184.0),   # V4 lower-left
    (31.0, 72.0),    # V5 upper-left
]

# Facet polygons clipped to HEX_VERTICES (light, dark, mono-4bpp LCD hex shades)
FACETS: list[tuple[str, list[Point], str, str, int]] = [
    ("top-left",        [(128, 16), (31, 72), (31, 134), (128, 118)],         "#27517B", "#316598", 0x44),
    ("top-left-wedge",  [(128, 16), (68, 51), (108, 76)],                     "#2E5E8C", "#3D76AD", 0x55),
    ("mid-left",        [(31, 134), (31, 184), (128, 152), (128, 118)],       "#1F456B", "#275582", 0x22),
    ("lower-left",      [(31, 184), (86, 216), (128, 178), (128, 152)],       "#153454", "#1D4670", 0x11),
    ("bottom-left-tri", [(86, 216), (128, 240), (128, 178)],                  "#285684", "#346CA2", 0x33),
    ("top-right-dark",  [(128, 16), (225, 72), (128, 108)],                   "#122D4A", "#1A426A", 0x11),
    ("right-flank",     [(225, 72), (225, 184), (176, 156), (128, 108)],      "#234E7A", "#2D6094", 0x33),
    ("lower-right",     [(225, 184), (176, 212), (176, 156)],                 "#16385B", "#204B76", 0x11),
    ("inner-br",        [(128, 108), (176, 156), (176, 212), (128, 240)],     "#133151", "#1C4772", 0x11),
]

# Bold geometric 'F' cutout (30 deg stem bevels, 45 deg bar tip cuts)
F_CUTOUT: list[Point] = [
    (66.0, 82.7),
    (95.0, 66.0),
    (198.0, 66.0),
    (170.0, 94.0),
    (95.0, 94.0),
    (95.0, 118.0),
    (166.0, 118.0),
    (138.0, 146.0),
    (95.0, 146.0),
    (95.0, 178.0),
    (66.0, 194.7),
]

# 4-point concave astroid spark centered in lower-right cavity
SPARK_CMDS: list[Cmd] = [
    ("M", (162.0, 143.0)),
    ("Q", (165.2, 166.7, 188.0, 170.0)),
    ("Q", (165.2, 173.3, 162.0, 197.0)),
    ("Q", (158.8, 173.3, 136.0, 170.0)),
    ("Q", (158.8, 166.7, 162.0, 143.0)),
    ("Z", ()),
]

# ---------------------------------------------------------------------------
# Path helpers (shared between SVG output and Pillow 8x supersampled raster)
# ---------------------------------------------------------------------------
def fmt(n: float) -> str:
    s = f"{n:.2f}".rstrip("0").rstrip(".")
    return "0" if s == "-0" else s


def pts_str(pts: Sequence[Point]) -> str:
    return " ".join(f"{fmt(x)},{fmt(y)}" for x, y in pts)


def cmds_to_svg(cmds: Sequence[Cmd]) -> str:
    parts: list[str] = []
    for op, vals in cmds:
        if op == "Z":
            parts.append("Z")
        else:
            parts.append(op + " ".join(fmt(v) for v in vals))
    return " ".join(parts)


def flatten_cmds(cmds: Sequence[Cmd], steps: int = 16) -> list[list[Point]]:
    """Flatten M/L/Q/Z command stream into one or more closed sub-polygons."""
    polys: list[list[Point]] = []
    cur: list[Point] = []
    last: Point = (0.0, 0.0)
    start: Point = (0.0, 0.0)
    for op, vals in cmds:
        if op == "M":
            if cur:
                polys.append(cur)
            p = (vals[0], vals[1])
            cur = [p]
            last = p
            start = p
        elif op == "L":
            p = (vals[0], vals[1])
            cur.append(p)
            last = p
        elif op == "Q":
            x1, y1, x2, y2 = vals
            x0, y0 = last
            for i in range(1, steps + 1):
                t = i / steps
                mt = 1.0 - t
                px = mt * mt * x0 + 2.0 * mt * t * x1 + t * t * x2
                py = mt * mt * y0 + 2.0 * mt * t * y1 + t * t * y2
                cur.append((px, py))
            last = (x2, y2)
        elif op == "Z":
            if cur:
                polys.append(cur)
            cur = []
            last = start
    if cur:
        polys.append(cur)
    return polys


def transform_cmds(cmds: Sequence[Cmd], tx: float, ty: float, scale: float) -> list[Cmd]:
    out: list[Cmd] = []
    for op, vals in cmds:
        if op == "Z":
            out.append((op, ()))
        else:
            tvals = tuple(
                (v * scale + tx) if (i % 2 == 0) else (v * scale + ty)
                for i, v in enumerate(vals)
            )
            out.append((op, tvals))
    return out


def rounded_rect_cmds(x: float, y: float, w: float, h: float, r: float, ccw: bool = False) -> list[Cmd]:
    r = min(r, w / 2.0, h / 2.0)
    if not ccw:
        return [
            ("M", (x + r, y)),
            ("L", (x + w - r, y)),
            ("Q", (x + w, y, x + w, y + r)),
            ("L", (x + w, y + h - r)),
            ("Q", (x + w, y + h, x + w - r, y + h)),
            ("L", (x + r, y + h)),
            ("Q", (x, y + h, x, y + h - r)),
            ("L", (x, y + r)),
            ("Q", (x, y, x + r, y)),
            ("Z", ()),
        ]
    return [
        ("M", (x + r, y)),
        ("Q", (x, y, x, y + r)),
        ("L", (x, y + h - r)),
        ("Q", (x, y + h, x + r, y + h)),
        ("L", (x + w - r, y + h)),
        ("Q", (x + w, y + h, x + w, y + h - r)),
        ("L", (x + w, y + r)),
        ("Q", (x + w, y, x + w - r, y)),
        ("Z", ()),
    ]


# ---------------------------------------------------------------------------
# Custom Eurostile/Microgramma-style geometric vector wordmark: "FlintOS"
# Cap height = 0..100, x-height = 28..100, uniform bold weight (~17-18)
# ---------------------------------------------------------------------------
def build_wordmark_glyphs() -> list[tuple[str, float, list[Cmd], bool]]:
    """Return list of (char, x_offset, commands_in_local_space, is_evenodd_hole)."""
    g_F: list[Cmd] = [
        ("M", (0, 0)), ("L", (64, 0)), ("L", (64, 16)), ("L", (18, 16)),
        ("L", (18, 42)), ("L", (55, 42)), ("L", (55, 58)), ("L", (18, 58)),
        ("L", (18, 100)), ("L", (0, 100)), ("Z", ()),
    ]
    g_l: list[Cmd] = [
        ("M", (0, 0)), ("L", (18, 0)), ("L", (18, 100)), ("L", (0, 100)), ("Z", ()),
    ]
    g_i: list[Cmd] = [
        ("M", (0, 0)), ("L", (18, 0)), ("L", (18, 15)), ("L", (0, 15)), ("Z", ()),
        ("M", (0, 28)), ("L", (18, 28)), ("L", (18, 100)), ("L", (0, 100)), ("Z", ()),
    ]
    # Geometric wide 'n' with crisp left stem and rounded top-right Eurostile shoulder
    g_n: list[Cmd] = [
        ("M", (0, 28)),
        ("L", (42, 28)),
        ("Q", (64, 28, 64, 50)),
        ("L", (64, 100)),
        ("L", (46, 100)),
        ("L", (46, 53)),
        ("Q", (46, 44, 37, 44)),
        ("L", (18, 44)),
        ("L", (18, 100)),
        ("L", (0, 100)),
        ("Z", ()),
    ]
    # Geometric 't' with rounded outer bottom-left corner
    g_t: list[Cmd] = [
        ("M", (12, 6)),
        ("L", (30, 6)),
        ("L", (30, 28)),
        ("L", (45, 28)),
        ("L", (45, 43)),
        ("L", (30, 43)),
        ("L", (30, 77)),
        ("Q", (30, 84, 37, 84)),
        ("L", (45, 84)),
        ("L", (45, 100)),
        ("L", (34, 100)),
        ("Q", (12, 100, 12, 78)),
        ("L", (12, 43)),
        ("L", (0, 43)),
        ("L", (0, 28)),
        ("L", (12, 28)),
        ("Z", ()),
    ]
    # Bold squircle 'O' (outer clockwise, inner counter-clockwise for fill/evenodd safety)
    g_O: list[Cmd] = (
        rounded_rect_cmds(0, 0, 82, 100, 28, ccw=False)
        + rounded_rect_cmds(19, 17, 44, 66, 12, ccw=True)
    )
    # Wide squared Eurostile 'S'
    g_S: list[Cmd] = [
        ("M", (20, 0)),
        ("L", (54, 0)),
        ("Q", (70, 0, 70, 16)),
        ("L", (70, 29)),
        ("L", (52, 29)),
        ("L", (52, 22)),
        ("Q", (52, 16, 46, 16)),
        ("L", (25, 16)),
        ("Q", (18, 16, 18, 23)),
        ("L", (18, 35)),
        ("Q", (18, 42, 25, 42)),
        ("L", (50, 42)),
        ("Q", (70, 42, 70, 62)),
        ("L", (70, 80)),
        ("Q", (70, 100, 50, 100)),
        ("L", (16, 100)),
        ("Q", (0, 100, 0, 84)),
        ("L", (0, 70)),
        ("L", (18, 70)),
        ("L", (18, 78)),
        ("Q", (18, 84, 24, 84)),
        ("L", (45, 84)),
        ("Q", (52, 84, 52, 77)),
        ("L", (52, 65)),
        ("Q", (52, 58, 45, 58)),
        ("L", (20, 58)),
        ("Q", (0, 58, 0, 38)),
        ("L", (0, 20)),
        ("Q", (0, 0, 20, 0)),
        ("Z", ()),
    ]

    return [
        ("F", 0.0,   g_F, False),
        ("l", 74.0,  g_l, False),
        ("i", 105.0, g_i, False),
        ("n", 136.0, g_n, False),
        ("t", 208.0, g_t, False),
        ("O", 265.0, g_O, True),
        ("S", 361.0, g_S, False),
    ]


WORDMARK_WIDTH = 431.0
WORDMARK_HEIGHT = 100.0


def wordmark_svg_group(tx: float, ty: float, scale: float, fill: str) -> str:
    glyphs = build_wordmark_glyphs()
    lines = [f'  <g id="wordmark" fill="{fill}">']
    for ch, gx, cmds, evenodd in glyphs:
        tcmds = transform_cmds(cmds, tx + gx * scale, ty, scale)
        extra = ' fill-rule="evenodd"' if evenodd else ""
        lines.append(f'    <path d="{cmds_to_svg(tcmds)}"{extra}/>')
    lines.append("  </g>")
    return "\n".join(lines)


def crest_svg_defs(clip_id: str) -> str:
    return (
        f'    <clipPath id="{clip_id}">\n'
        f'      <polygon points="{pts_str(HEX_VERTICES)}"/>\n'
        f'    </clipPath>'
    )


def crest_svg_group(
    clip_id: str,
    dark_mode: bool,
    transform: str | None = None,
) -> str:
    base_fill = "#1A4066" if dark_mode else "#153454"
    attr = f' transform="{transform}"' if transform else ""
    lines = [f'  <g id="flint-crest"{attr}>']
    lines.append(f'    <g clip-path="url(#{clip_id})">')
    lines.append(f'      <polygon points="{pts_str(HEX_VERTICES)}" fill="{base_fill}"/>')
    for _name, poly, light_col, dark_col, _gray in FACETS:
        col = dark_col if dark_mode else light_col
        lines.append(f'      <polygon points="{pts_str(poly)}" fill="{col}"/>')
    lines.append("    </g>")
    if dark_mode:
        lines.append(
            f'    <polygon points="{pts_str(HEX_VERTICES)}" fill="none" '
            f'stroke="#5B92C6" stroke-width="3" stroke-opacity="0.72" stroke-linejoin="miter"/>'
        )
    lines.append(f'    <polygon points="{pts_str(F_CUTOUT)}" fill="#FFFFFF"/>')
    lines.append(f'    <path d="{cmds_to_svg(SPARK_CMDS)}" fill="#F5A623"/>')
    lines.append("  </g>")
    return "\n".join(lines)


def render_logo_svg() -> str:
    return "\n".join([
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256" width="256" height="256" role="img" aria-label="FlintOS Logo">',
        "  <defs>",
        crest_svg_defs("flint-hex-clip"),
        "  </defs>",
        crest_svg_group("flint-hex-clip", dark_mode=False),
        "</svg>",
        "",
    ])


def render_banner_svg(dark_mode: bool) -> str:
    wm_color = "#F1F5F9" if dark_mode else "#133151"
    sub_color = "#94A3B8" if dark_mode else "#475569"
    rule_color = "#F5A623"
    label = "FlintOS Banner (Dark)" if dark_mode else "FlintOS Banner (Light)"

    # Crest scaled so height 224 -> 124 (scale = 0.55357), vertically centered in 160
    cs = 124.0 / 224.0
    cx_off = 32.0 - 31.0 * cs
    cy_off = 18.0 - 16.0 * cs

    # Wordmark "FlintOS" placed to the right of the crest
    wm_scale = 0.78
    wm_x = 170.0
    wm_y = 26.0

    # Subtitle aligned to the wordmark left edge
    sub_y = 128.0
    sub_font = '"Inter", "Segoe UI", "Noto Sans", system-ui, -apple-system, sans-serif'

    return "\n".join([
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 640 160" width="640" height="160" role="img" aria-label="{label}">',
        "  <defs>",
        crest_svg_defs("flint-banner-hex-clip"),
        "  </defs>",
        crest_svg_group(
            "flint-banner-hex-clip",
            dark_mode=dark_mode,
            transform=f"translate({fmt(cx_off)} {fmt(cy_off)}) scale({fmt(cs)})",
        ),
        wordmark_svg_group(wm_x, wm_y, wm_scale, wm_color),
        f'  <rect x="{fmt(wm_x)}" y="111" width="32" height="3" rx="1.5" fill="{rule_color}"/>',
        f'  <text x="{fmt(wm_x)}" y="{fmt(sub_y)}" fill="{sub_color}" '
        f'font-family=\'{sub_font}\' font-size="14" font-weight="500" letter-spacing="0.2">'
        "Open-Source C++20 OS &amp; Symbolic CAS for Calculators</text>",
        "</svg>",
        "",
    ])


# ---------------------------------------------------------------------------
# Supersampled monochrome 4bpp LCD rasterizers
# ---------------------------------------------------------------------------
def draw_mono_crest(
    canvas: Image.Image,
    dest_x: float,
    dest_y: float,
    dest_h: float,
    ss: int,
) -> None:
    """Draw monochrome faceted hex crest onto grayscale canvas at ss scale."""
    scale = (dest_h * ss) / 224.0
    ox = dest_x * ss - 31.0 * scale
    oy = dest_y * ss - 16.0 * scale

    def tp(p: Point) -> Point:
        return (p[0] * scale + ox, p[1] * scale + oy)

    # Render facets onto an intermediate layer, then mask strictly by HEX_VERTICES
    layer = Image.new("L", canvas.size, 0xFF)
    ldraw = ImageDraw.Draw(layer)
    hex_pts = [tp(p) for p in HEX_VERTICES]
    ldraw.polygon(hex_pts, fill=0x11)
    for _name, poly, _l, _d, gray in FACETS:
        ldraw.polygon([tp(p) for p in poly], fill=gray)

    # Clip facets strictly to the crisp outer hexagon
    mask = Image.new("L", canvas.size, 0)
    mdraw = ImageDraw.Draw(mask)
    mdraw.polygon(hex_pts, fill=255)
    canvas.paste(layer, (0, 0), mask)

    # Cutout white 'F' and white 4-point concave astroid spark
    cdraw = ImageDraw.Draw(canvas)
    cdraw.polygon([tp(p) for p in F_CUTOUT], fill=0xFF)
    for poly in flatten_cmds(SPARK_CMDS, steps=24):
        cdraw.polygon([tp(p) for p in poly], fill=0xFF)


def draw_mono_wordmark(
    canvas: Image.Image,
    dest_x: float,
    dest_y: float,
    scale: float,
    ss: int,
    fill: int = 0x11,
) -> None:
    """Draw custom vector wordmark using exact even-odd hole handling for 'O'."""
    s = scale * ss
    draw = ImageDraw.Draw(canvas)
    for _ch, gx, cmds, has_hole in build_wordmark_glyphs():
        tcmds = transform_cmds(cmds, (dest_x + gx * scale) * ss, dest_y * ss, s)
        polys = flatten_cmds(tcmds, steps=24)
        if not polys:
            continue
        draw.polygon(polys[0], fill=fill)
        if has_hole:
            for hole in polys[1:]:
                draw.polygon(hole, fill=0xFF)


def quantize_4bpp_level(img: Image.Image) -> Image.Image:
    """Quantize 8-bit grayscale to exact 4bpp multiples of 17 (0x00..0xFF)."""
    return img.point(lambda v: min(15, max(0, (v + 8) // 17)) * 17)


def format_c_bytes(data: Iterable[int], per_line: int = 16) -> str:
    vals = list(data)
    lines: list[str] = []
    for i in range(0, len(vals), per_line):
        chunk = vals[i:i + per_line]
        lines.append("    " + ", ".join(f"0x{b:02X}" for b in chunk) + ",")
    return "\n".join(lines)


def generate_bootloader_logo_header() -> str:
    # ST7586S column-aligned splash: X0=57 (57%3==0), W=144 (144%3==0), H=40
    w, h = 144, 40
    x0, y0 = 57, 24
    ss = 8

    hi = Image.new("L", (w * ss, h * ss), 0xFF)
    # Crest: 38px tall (width ~32.9px), vertically centered at y=1
    draw_mono_crest(hi, dest_x=0.5, dest_y=1.0, dest_h=38.0, ss=ss)

    # Wordmark: placed at x=42, fills width ~100px, height ~23px centered at y=8.5
    wm_scale = 100.5 / WORDMARK_WIDTH
    wm_h = WORDMARK_HEIGHT * wm_scale
    wm_y = (h - wm_h) / 2.0
    draw_mono_wordmark(hi, dest_x=42.5, dest_y=wm_y, scale=wm_scale, ss=ss, fill=0x11)

    lo = hi.resize((w, h), Image.Resampling.LANCZOS)
    q = quantize_4bpp_level(lo)
    raw = list(q.tobytes())
    assert len(raw) == w * h

    return "\n".join([
        "/**",
        " * @file fonts/logo.h",
        " * @brief Generated FlintOS Bootloader splash (144x40 8bpp, 4bpp-quantized). DO NOT EDIT.",
        " *",
        " * Generated by Scripts/gen_logo.py.",
        " * Pure POD array in .rodata (keeps Bootloader .init_array empty).",
        " * X0=57 and W=144 are multiples of 3 for ST7586S column-group alignment.",
        " */",
        "#pragma once",
        "",
        f"constexpr int FLINTOS_LOGO_W = {w};",
        f"constexpr int FLINTOS_LOGO_H = {h};",
        f"constexpr int FLINTOS_LOGO_X0 = {x0};",
        f"constexpr int FLINTOS_LOGO_Y0 = {y0};",
        f"constexpr int FLINTOS_LOGO_X1 = {x0 + w - 1};",
        f"constexpr int FLINTOS_LOGO_Y1 = {y0 + h - 1};",
        "",
        f"const unsigned char logo[{len(raw)}] = {{",
        format_c_bytes(raw, per_line=16),
        "};",
        "",
    ])


def generate_system_emblem_header() -> str:
    w, h = 28, 30
    ss = 8

    hi = Image.new("L", (w * ss, h * ss), 0xFF)
    # Crest width/height ratio = 194/224 = 0.866 -> height 30 => width 25.98px
    crest_h = 30.0
    crest_w = crest_h * (194.0 / 224.0)
    dx = (w - crest_w) / 2.0
    dy = (h - crest_h) / 2.0
    draw_mono_crest(hi, dest_x=dx, dest_y=dy, dest_h=crest_h, ss=ss)

    lo = hi.resize((w, h), Image.Resampling.LANCZOS)
    px = lo.load()

    packed: list[int] = []
    for y in range(h):
        for x in range(0, w, 2):
            n0 = min(15, max(0, (px[x, y] + 8) // 17))
            n1 = min(15, max(0, (px[x + 1, y] + 8) // 17))
            packed.append((n0 << 4) | n1)

    hi16 = Image.new("L", (14 * ss, 16 * ss), 0xFF)
    crest16_h = 16.0
    crest16_w = crest16_h * (194.0 / 224.0)
    draw_mono_crest(hi16, dest_x=(14 - crest16_w) / 2.0, dest_y=0.0, dest_h=crest16_h, ss=ss)
    lo16 = hi16.resize((14, 16), Image.Resampling.LANCZOS)
    px16 = lo16.load()
    packed16: list[int] = []
    for y in range(16):
        for x in range(0, 14, 2):
            n0 = min(15, max(0, (px16[x, y] + 8) // 17))
            n1 = min(15, max(0, (px16[x + 1, y] + 8) // 17))
            packed16.append((n0 << 4) | n1)
    assert len(packed16) == 7 * 16

    assert len(packed) == (w // 2) * h
    return "\n".join([
        "/**",
        " * @file Frontends/common/flint_emblem.h",
        " * @brief Generated FlintOS System Info emblems (28x30 and 14x16 packed 4bpp). DO NOT EDIT.",
        " *",
        " * Generated by Scripts/gen_logo.py.",
        " * High nibble = even x, low nibble = odd x; 0x0 = black .. 0xF = white (transparent).",
        " */",
        "#pragma once",
        "",
        "#include <stdint.h>",
        "",
        f"static constexpr int FLINTOS_EMBLEM_W = {w};",
        f"static constexpr int FLINTOS_EMBLEM_H = {h};",
        "",
        f"static const uint8_t kFlintEmblem4bpp[{len(packed)}] = {{",
        format_c_bytes(packed, per_line=14),
        "};",
        "",
        "static constexpr int FLINTOS_EMBLEM16_W = 14;",
        "static constexpr int FLINTOS_EMBLEM16_H = 16;",
        "",
        f"static const uint8_t kFlintEmblem16_4bpp[{len(packed16)}] = {{",
        format_c_bytes(packed16, per_line=14),
        "};",
        "",
    ])


def draw_color_crest(
    canvas: Image.Image,
    dest_x: float,
    dest_y: float,
    dest_h: float,
    ss: int,
    bg: tuple[int, int, int] = (247, 247, 239),
) -> None:
    """Draw canonical color faceted hex crest onto RGB canvas at ss scale."""
    scale = (dest_h * ss) / 224.0
    ox = dest_x * ss - 31.0 * scale
    oy = dest_y * ss - 16.0 * scale

    def tp(p: Point) -> Point:
        return (p[0] * scale + ox, p[1] * scale + oy)

    layer = Image.new("RGB", canvas.size, bg)
    ldraw = ImageDraw.Draw(layer)
    hex_pts = [tp(p) for p in HEX_VERTICES]
    ldraw.polygon(hex_pts, fill="#153454")
    for _name, poly, light_col, _dark_col, _gray in FACETS:
        ldraw.polygon([tp(p) for p in poly], fill=light_col)

    mask = Image.new("L", canvas.size, 0)
    mdraw = ImageDraw.Draw(mask)
    mdraw.polygon(hex_pts, fill=255)
    canvas.paste(layer, (0, 0), mask)

    cdraw = ImageDraw.Draw(canvas)
    cdraw.polygon([tp(p) for p in F_CUTOUT], fill="#FFFFFF")
    for poly in flatten_cmds(SPARK_CMDS, steps=24):
        cdraw.polygon([tp(p) for p in poly], fill="#F5A623")


def draw_color_wordmark(
    canvas: Image.Image,
    dest_x: float,
    dest_y: float,
    scale: float,
    ss: int,
    fill: str,
    bg: tuple[int, int, int],
) -> None:
    """Draw custom vector wordmark onto RGB canvas, filling 'O' hole with bg."""
    s = scale * ss
    draw = ImageDraw.Draw(canvas)
    for _ch, gx, cmds, has_hole in build_wordmark_glyphs():
        tcmds = transform_cmds(cmds, (dest_x + gx * scale) * ss, dest_y * ss, s)
        polys = flatten_cmds(tcmds, steps=24)
        if not polys:
            continue
        if has_hole:
            draw.polygon(polys[0], fill=fill)
            for hole in polys[1:]:
                draw.polygon(hole, fill=bg)
        else:
            for poly in polys:
                draw.polygon(poly, fill=fill)


def rgb565_from_rgb(r: int, g: int, b: int) -> int:
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def format_c_u16(data: Iterable[int], per_line: int = 8) -> str:
    vals = list(data)
    lines: list[str] = []
    for i in range(0, len(vals), per_line):
        chunk = vals[i:i + per_line]
        lines.append("    " + ", ".join(f"0x{v:04X}U" for v in chunk) + ",")
    return "\n".join(lines)


def generate_prime_splash_header() -> str:
    w, h = 204, 54
    ss = 8
    bg_rgb = (247, 247, 239)  # exact RGB888 expansion of kColPaper rgb565_raw(30, 61, 29)
    bg_565 = rgb565_from_rgb(*bg_rgb)
    assert bg_565 == 0xF7BD

    hi = Image.new("RGB", (w * ss, h * ss), bg_rgb)
    draw_color_crest(hi, dest_x=1.0, dest_y=1.0, dest_h=52.0, ss=ss, bg=bg_rgb)

    wm_scale = 142.0 / WORDMARK_WIDTH
    wm_h = WORDMARK_HEIGHT * wm_scale
    wm_y = (h - wm_h) / 2.0
    draw_color_wordmark(hi, dest_x=60.0, dest_y=wm_y, scale=wm_scale, ss=ss, fill="#133151", bg=bg_rgb)

    lo = hi.resize((w, h), Image.Resampling.BOX)
    q = lo.quantize(colors=127, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    raw_pal = q.getpalette() or []

    palette: list[int] = [bg_565]
    pal_index_by_565: dict[int, int] = {bg_565: 0}
    remap: dict[int, int] = {}
    used_q_indices = sorted(set(q.getdata()))
    for qi in used_q_indices:
        base = qi * 3
        c565 = rgb565_from_rgb(raw_pal[base], raw_pal[base + 1], raw_pal[base + 2])
        if c565 not in pal_index_by_565:
            pal_index_by_565[c565] = len(palette)
            palette.append(c565)
        remap[qi] = pal_index_by_565[c565]

    orig_pixels = list(lo.getdata())
    q_pixels = list(q.getdata())
    indices: list[int] = [
        0 if rgb565_from_rgb(r, g, b) == bg_565 else remap[qi]
        for (r, g, b), qi in zip(orig_pixels, q_pixels)
    ]

    assert len(palette) <= 128
    assert len(indices) == w * h

    return "\n".join([
        "/**",
        " * @file Frontends/common/flint_splash.h",
        " * @brief Generated FlintOS HP Prime color splash lockup (204x54 indexed RGB565). DO NOT EDIT.",
        " *",
        " * Generated by Scripts/gen_logo.py.",
        " * Pure POD arrays in .rodata; palette index 0 is pinned to kColPaper (0xF7BD).",
        " */",
        "#pragma once",
        "",
        "#include <stdint.h>",
        "",
        f"static constexpr int FLINTOS_SPLASH_W = {w};",
        f"static constexpr int FLINTOS_SPLASH_H = {h};",
        f"static constexpr uint16_t FLINTOS_SPLASH_BG = 0x{bg_565:04X}U;",
        f"static constexpr uint16_t FLINTOS_SPLASH_PAL_LEN = {len(palette)}U;",
        "",
        "static const uint16_t kFlintSplashPalette[FLINTOS_SPLASH_PAL_LEN] = {",
        format_c_u16(palette, per_line=8),
        "};",
        "",
        f"static const uint8_t kFlintSplashPixels[{len(indices)}] = {{",
        format_c_bytes(indices, per_line=16),
        "};",
        "",
    ])


def main() -> None:
    targets: list[tuple[Path, str]] = [
        (ROOT / "Docs" / "Images" / "flintos-logo.svg", render_logo_svg()),
        (ROOT / "Docs" / "Images" / "flintos-banner-light.svg", render_banner_svg(dark_mode=False)),
        (ROOT / "Docs" / "Images" / "flintos-banner-dark.svg", render_banner_svg(dark_mode=True)),
        (ROOT / "fonts" / "logo.h", generate_bootloader_logo_header()),
        (ROOT / "Frontends" / "common" / "flint_emblem.h", generate_system_emblem_header()),
        (ROOT / "Frontends" / "common" / "flint_splash.h", generate_prime_splash_header()),
    ]
    for path, content in targets:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content, encoding="utf-8")
        print(f"wrote {path.relative_to(ROOT)} ({len(content.encode('utf-8'))} bytes)")


if __name__ == "__main__":
    main()
