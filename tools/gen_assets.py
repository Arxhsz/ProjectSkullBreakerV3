"""Generate firmware UI assets for Project Skull Breaker v3.

Run from the repo root:   python tools/gen_assets.py [preview_dir]

Inputs  (assets/):  logo.png (the real logo), fonts/*.ttf (OFL fonts)
Outputs:            include/gen/assets.h, src/gen/assets.cpp
                    (+ preview PNGs in preview_dir if given)

Everything is an 8-bit alpha mask; the firmware tints it with the active
theme color, so one set of assets works for every theme.

Logo: the real PNG pixels are downsampled (area average), never redrawn.
For the splash, the crack is split out into its own mask:
    logo == skull_nocrack - crack_coverage      (checked below)
so "skull appears, then crack grows" uses the exact logo shapes.

Requires only Pillow.
"""

import math
import os
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "assets")
FONT_INTER = os.path.join(ASSETS, "fonts", "InterVariable.ttf")
FONT_MONO = os.path.join(ASSETS, "fonts", "JetBrainsMono-Variable.ttf")

PREVIEW = sys.argv[1] if len(sys.argv) > 1 else None

# ---------------------------------------------------------------- sizes
SPLASH_LOGO_W = 180     # splash + boot screen skull width (px)
SMALL_LOGO_H = 22       # status-bar logo height (px)
ICON_SIZES = (20, 24, 40, 72)
ASCII = "".join(chr(c) for c in range(32, 127))

FONTS = [
    # name,        file,       size, weight, charset
    ("FONT_TITLE", FONT_INTER, 22, 700, ASCII),
    ("FONT_LABEL", FONT_INTER, 17, 600, ASCII),
    ("FONT_SMALL", FONT_INTER, 13, 500, ASCII),
    ("FONT_MONO",  FONT_MONO,  12, 600, ASCII),
    ("FONT_BRAND", FONT_INTER, 19, 800, " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"),
    ("FONT_BIG",   FONT_INTER, 48, 700, " 0123456789%"),
]


# ================================================================= logo
def load_logo_ink():
    """Alpha channel of the logo = ink coverage (skull is black on transparent)."""
    im = Image.open(os.path.join(ASSETS, "logo.png")).convert("RGBA")
    r, g, b, a = im.split()
    # Treat any light pixel as background, in case a version with a white
    # background is dropped in later: ink = alpha * darkness.
    lum = Image.merge("RGB", (r, g, b)).convert("L")
    dark = lum.point(lambda v: 255 - v)
    return ImageChops.multiply(a, dark)


def convex_hull_mask(ink):
    """Filled convex hull of the solid skull (rows' leftmost/rightmost ink)."""
    w, h = ink.size
    px = ink.load()
    pts = []
    for y in range(h):
        xs = [x for x in range(w) if px[x, y] >= 128]
        if xs:
            pts.append((xs[0], y))
            pts.append((xs[-1], y))
    pts = sorted(set(pts))

    def cross(o, a, b):
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])

    lower, upper = [], []
    for p in pts:
        while len(lower) >= 2 and cross(lower[-2], lower[-1], p) <= 0:
            lower.pop()
        lower.append(p)
    for p in reversed(pts):
        while len(upper) >= 2 and cross(upper[-2], upper[-1], p) <= 0:
            upper.pop()
        upper.append(p)
    hull = lower[:-1] + upper[:-1]
    m = Image.new("L", ink.size, 0)
    ImageDraw.Draw(m).polygon(hull, fill=255)
    return m


def split_crack(ink):
    """Return (skull_without_crack, crack_coverage) at full resolution."""
    hull = convex_hull_mask(ink)
    holes = ImageChops.multiply(hull, ink.point(lambda v: 255 if v < 128 else 0))
    # The crack is the hole containing a point between its zigzag edges.
    seed = (730, 300)
    assert holes.getpixel(seed) == 255, "crack seed point is not inside the crack"
    tagged = holes.copy()
    ImageDraw.floodfill(tagged, seed, 128)
    crack = tagged.point(lambda v: 255 if v == 128 else 0)
    # Grow it a few px so the anti-aliased crack edges are covered too,
    # but never outside the skull outline.
    crack = ImageChops.multiply(crack.filter(ImageFilter.MaxFilter(9)), hull)
    nocrack = ImageChops.lighter(ink, crack)
    coverage = ImageChops.subtract(nocrack, ink)
    return nocrack, coverage


def fit(img, bbox, width=None, height=None):
    img = img.crop(bbox)
    w, h = img.size
    if width:
        size = (width, round(h * width / w))
    else:
        size = (round(w * height / h), height)
    return img.resize(size, Image.BOX)  # area average: linear, clean AA


# ================================================================ icons
STROKE = 8.5  # in the 100-unit icon grid, same for every icon


class Pen:
    def __init__(self, size):
        self.S = size * 4
        self.u = self.S / 100.0
        self.img = Image.new("L", (self.S, self.S), 0)
        self.d = ImageDraw.Draw(self.img)

    def p(self, x, y):
        return (x * self.u, y * self.u)

    def dot(self, x, y, r, fill=255):
        cx, cy = self.p(x, y)
        rr = r * self.u
        self.d.ellipse((cx - rr, cy - rr, cx + rr, cy + rr), fill=fill)

    def line(self, pts, w=STROKE, fill=255):
        P = [self.p(*q) for q in pts]
        self.d.line(P, fill=fill, width=max(1, round(w * self.u)), joint="curve")
        for x, y in (pts[0], pts[-1]):
            self.dot(x, y, w / 2, fill)
        for x, y in pts[1:-1]:
            self.dot(x, y, w / 2, fill)

    def arc(self, cx, cy, r, a0, a1, w=STROKE, fill=255):
        # PIL angles: degrees clockwise from 3 o'clock. Stroke centred on r.
        ro = (r + w / 2) * self.u
        c = self.p(cx, cy)
        self.d.arc((c[0] - ro, c[1] - ro, c[0] + ro, c[1] + ro), a0, a1,
                   fill=fill, width=max(1, round(w * self.u)))
        for a in (a0, a1):
            t = math.radians(a)
            self.dot(cx + r * math.cos(t), cy + r * math.sin(t), w / 2, fill)

    def ring(self, cx, cy, r, w=STROKE, fill=255):
        ro = (r + w / 2) * self.u
        c = self.p(cx, cy)
        self.d.ellipse((c[0] - ro, c[1] - ro, c[0] + ro, c[1] + ro),
                       outline=fill, width=max(1, round(w * self.u)))

    def poly(self, pts, fill=255):
        self.d.polygon([self.p(*q) for q in pts], fill=fill)

    def done(self, size):
        return self.img.resize((size, size), Image.BOX)


def icon_wifi(pen):
    cx, cy = 50, 78
    for r in (21, 37, 53):
        pen.arc(cx, cy, r, 225, 315)
    pen.dot(cx, cy, 7)


def icon_bluetooth(pen):
    pen.line([(32, 31), (68, 66), (50, 84), (50, 16), (68, 34), (32, 69)])


def icon_radio(pen):
    pen.line([(50, 46), (50, 86)])
    pen.line([(38, 86), (62, 86)])
    pen.dot(50, 38, 8)
    for r in (19, 33):
        pen.arc(50, 38, r, 140, 220)
        pen.arc(50, 38, r, -40, 40)


def icon_tools(pen):
    pen.line([(24, 76), (56, 44)], w=14)
    pen.dot(63, 37, 21)
    pen.dot(76, 24, 11, fill=0)   # open jaw
    pen.dot(24, 76, 3.2, fill=0)  # hanging hole


def icon_settings(pen):
    teeth = 8
    for k in range(teeth):
        t = 2 * math.pi * k / teeth
        ca, sa = math.cos(t), math.sin(t)
        hw = 7.5
        pts = []
        for rr, side in ((22, -1), (41, -1), (41, 1), (22, 1)):
            px_ = 50 + rr * ca - side * hw * sa
            py_ = 50 + rr * sa + side * hw * ca
            pts.append((px_, py_))
        pen.poly(pts)
    pen.dot(50, 50, 31)
    pen.dot(50, 50, 12, fill=0)


def icon_appearance(pen):
    pen.ring(50, 50, 34)
    c = pen.p(50, 50)
    r = 34 * pen.u
    pen.d.pieslice((c[0] - r, c[1] - r, c[0] + r, c[1] + r), -90, 90, fill=255)


def icon_layout(pen):
    w = max(1, round(STROKE * pen.u))
    for x0, y0 in ((16, 16), (56, 16), (16, 56), (56, 56)):
        a = pen.p(x0, y0)
        b = pen.p(x0 + 28, y0 + 28)
        pen.d.rounded_rectangle((a[0], a[1], b[0], b[1]), radius=7 * pen.u, outline=255, width=w)


def icon_theme(pen):
    # Teardrop: apex on top, tangent lines down to a circle.
    cx, cy, r, ay = 50, 60, 26, 10
    theta = math.acos(r / (cy - ay))  # angle between "up" and each tangent point
    a0 = -math.pi / 2 + theta          # right tangent point (y-down angles)
    a1 = 3 * math.pi / 2 - theta       # left tangent point, going via the bottom
    pts = [(cx, ay)]
    for k in range(41):
        t = a0 + (a1 - a0) * k / 40
        pts.append((cx + r * math.cos(t), cy + r * math.sin(t)))
    pen.poly(pts)
    pen.dot(cx, cy, r)


def icon_brightness(pen):
    pen.dot(50, 50, 15)
    for k in range(8):
        t = 2 * math.pi * k / 8
        pen.line([(50 + 27 * math.cos(t), 50 + 27 * math.sin(t)),
                  (50 + 38 * math.cos(t), 50 + 38 * math.sin(t))])


def icon_about(pen):
    pen.ring(50, 50, 37)
    pen.dot(50, 31, 6)
    pen.line([(50, 46), (50, 70)], w=9)


def icon_check(pen):
    pen.line([(22, 52), (42, 72), (78, 32)], w=11)


def icon_chevron(pen):
    pen.line([(38, 20), (66, 50), (38, 80)], w=10)


def icon_sd(pen):
    pen.poly([(26, 10), (64, 10), (78, 24), (78, 90), (26, 90)])
    for x in (36, 49, 62):
        pen.poly([(x - 4, 16), (x + 4, 16), (x + 4, 32), (x - 4, 32)], fill=0)


ICONS = [
    ("wifi", icon_wifi), ("bluetooth", icon_bluetooth), ("radio", icon_radio),
    ("tools", icon_tools), ("settings", icon_settings),
    ("appearance", icon_appearance), ("layout", icon_layout), ("theme", icon_theme),
    ("brightness", icon_brightness), ("about", icon_about),
    ("check", icon_check), ("chevron", icon_chevron), ("sd", icon_sd),
]


# ================================================================ fonts
def build_font(path, size, weight, charset):
    f = ImageFont.truetype(path, size)
    axes = f.get_variation_axes()
    values = []
    for ax in axes:
        name = ax["name"]
        name = name.decode() if isinstance(name, bytes) else name
        if name.lower().startswith("weight"):
            values.append(weight)
        elif name.lower().startswith("optical"):
            values.append(max(ax["minimum"], min(ax["maximum"], size)))
        else:
            values.append(ax["default"])
    if values:
        f.set_variation_by_axes(values)
    ascent, descent = f.getmetrics()
    glyphs = []
    for ch in charset:
        adv = round(f.getlength(ch))
        x0, y0, x1, y1 = f.getbbox(ch, anchor="ls")
        w, h = max(0, x1 - x0), max(0, y1 - y0)
        if w == 0 or h == 0:
            glyphs.append((ch, adv, 0, 0, 0, 0, b""))
            continue
        img = Image.new("L", (w, h), 0)
        ImageDraw.Draw(img).text((-x0, -y0), ch, font=f, fill=255, anchor="ls")
        glyphs.append((ch, adv, w, h, x0, y0, img.tobytes()))
    return ascent, descent, glyphs


# ============================================================== emitters
def c_bytes(data, indent="  "):
    out = []
    for i in range(0, len(data), 24):
        out.append(indent + ",".join(str(b) for b in data[i:i + 24]) + ",")
    return "\n".join(out)


def main():
    h_lines = [
        "// GENERATED by tools/gen_assets.py — do not edit by hand.",
        "#pragma once",
        "#include <stdint.h>",
        "",
        "struct AlphaMask { const uint8_t *data; uint16_t w, h; };",
        "struct GlyphInfo { uint32_t offset; uint8_t w, h; int8_t xOff, yOff; uint8_t advance; };",
        "struct AAFont {",
        "  const uint8_t *bitmap; const GlyphInfo *glyphs; const char *charset;",
        "  uint8_t count, ascent, descent;",
        "};",
        "",
    ]
    c_lines = ["// GENERATED by tools/gen_assets.py — do not edit by hand.",
               '#include "gen/assets.h"', ""]
    previews = {}

    # ---- logo
    ink = load_logo_ink()
    nocrack, crack = split_crack(ink)
    bbox = ink.point(lambda v: 255 if v > 8 else 0).getbbox()
    pad = 4
    bbox = (bbox[0] - pad, bbox[1] - pad, bbox[2] + pad, bbox[3] + pad)

    logo_full = fit(ink, bbox, width=SPLASH_LOGO_W)
    logo_nc = fit(nocrack, bbox, width=SPLASH_LOGO_W)
    logo_cr = fit(crack, bbox, width=SPLASH_LOGO_W)
    recon = ImageChops.subtract(logo_nc, logo_cr)
    maxdiff = ImageChops.difference(recon, logo_full).getextrema()[1]
    print(f"logo {logo_full.size}: nocrack - crack vs real logo, max diff = {maxdiff}/255")
    assert maxdiff <= 2, "crack split does not reproduce the logo"

    # Head circle (for the splash radio waves), measured on the real art:
    # the head outline is the top part of the hull; fit from its widest row
    # and its top row (all in source px, then scaled).
    px = ink.load()
    W, H = ink.size
    top = next(y for y in range(H) if any(px[x, y] >= 128 for x in range(W)))
    best_w, best_y, best_l = 0, 0, 0
    for y in range(top, top + (bbox[3] - bbox[1]) // 2):
        xs = [x for x in range(0, W, 1) if px[x, y] >= 128]
        if xs and xs[-1] - xs[0] > best_w:
            best_w, best_y, best_l = xs[-1] - xs[0], y, xs[0]
    s = SPLASH_LOGO_W / (bbox[2] - bbox[0])
    head_r = best_w / 2 * s
    head_cx = (best_l + best_w / 2 - bbox[0]) * s
    head_cy = (best_y - bbox[1]) * s
    # Crack vertical extent (for top-to-bottom growth).
    cb = logo_cr.point(lambda v: 255 if v > 16 else 0).getbbox()
    print(f"head circle: c=({head_cx:.1f},{head_cy:.1f}) r={head_r:.1f}; crack rows {cb[1]}..{cb[3]}")

    for name, img in (("LOGO_FULL", logo_full), ("LOGO_NOCRACK", logo_nc), ("LOGO_CRACK", logo_cr)):
        c_lines.append(f"static const uint8_t {name}_DATA[] = {{\n{c_bytes(img.tobytes())}\n}};")
        c_lines.append(f"const AlphaMask {name} = {{{name}_DATA, {img.size[0]}, {img.size[1]}}};")
        h_lines.append(f"extern const AlphaMask {name};")
    h_lines += [
        f"constexpr float LOGO_HEAD_CX = {head_cx:.2f}f;",
        f"constexpr float LOGO_HEAD_CY = {head_cy:.2f}f;",
        f"constexpr float LOGO_HEAD_R = {head_r:.2f}f;",
        f"constexpr int LOGO_CRACK_TOP = {cb[1]};",
        f"constexpr int LOGO_CRACK_BOTTOM = {cb[3]};",
    ]
    small = fit(ink, bbox, height=SMALL_LOGO_H)
    c_lines.append(f"static const uint8_t LOGO_SMALL_DATA[] = {{\n{c_bytes(small.tobytes())}\n}};")
    c_lines.append(f"const AlphaMask LOGO_SMALL = {{LOGO_SMALL_DATA, {small.size[0]}, {small.size[1]}}};")
    h_lines.append("extern const AlphaMask LOGO_SMALL;")
    previews["logo"] = [logo_nc, logo_cr, logo_full, recon, small]

    # ---- icons
    h_lines += ["", "// Icons: ICON_<NAME>[size index], sizes in ICON_SIZES."]
    h_lines.append(f"constexpr int ICON_SIZE_COUNT = {len(ICON_SIZES)};")
    h_lines.append("constexpr uint8_t ICON_SIZES[ICON_SIZE_COUNT] = {"
                   + ", ".join(map(str, ICON_SIZES)) + "};")
    icon_prev = []
    for name, fn in ICONS:
        refs = []
        for sz in ICON_SIZES:
            pen = Pen(sz)
            fn(pen)
            img = pen.done(sz)
            var = f"ICON_{name.upper()}_{sz}"
            c_lines.append(f"static const uint8_t {var}_DATA[] = {{\n{c_bytes(img.tobytes())}\n}};")
            refs.append(f"{{{var}_DATA, {sz}, {sz}}}")
            if sz in (24, 72):
                icon_prev.append(img)
        c_lines.append(f"const AlphaMask ICON_{name.upper()}[ICON_SIZE_COUNT] = {{{', '.join(refs)}}};")
        h_lines.append(f"extern const AlphaMask ICON_{name.upper()}[ICON_SIZE_COUNT];")
    previews["icons"] = icon_prev

    # ---- fonts
    h_lines.append("")
    font_prev = []
    for name, path, size, weight, charset in FONTS:
        ascent, descent, glyphs = build_font(path, size, weight, charset)
        blob = bytearray()
        infos = []
        for ch, adv, w, h, x0, y0, data in glyphs:
            infos.append(f"{{{len(blob)}, {w}, {h}, {x0}, {y0}, {adv}}}")
            blob += data
        cs = charset.replace("\\", "\\\\").replace('"', '\\"')
        c_lines.append(f"static const uint8_t {name}_BITMAP[] = {{\n{c_bytes(blob)}\n}};")
        c_lines.append(f"static const GlyphInfo {name}_GLYPHS[] = {{\n  " + ",\n  ".join(infos) + "\n};")
        c_lines.append(f'const AAFont {name} = {{{name}_BITMAP, {name}_GLYPHS, "{cs}", '
                       f"{len(glyphs)}, {ascent}, {descent}}};")
        h_lines.append(f"extern const AAFont {name};")
        font_prev.append((name, ascent, descent, glyphs))
        print(f"{name}: {len(glyphs)} glyphs, {len(blob)} bytes, ascent {ascent}")
    previews["fonts"] = font_prev

    with open(os.path.join(ROOT, "include", "gen", "assets.h"), "w", newline="\n") as fh:
        fh.write("\n".join(h_lines) + "\n")
    with open(os.path.join(ROOT, "src", "gen", "assets.cpp"), "w", newline="\n") as fh:
        fh.write("\n".join(c_lines) + "\n")
    print("wrote include/gen/assets.h, src/gen/assets.cpp")

    if PREVIEW:
        write_previews(previews)


def write_previews(pv):
    """Simulate the firmware's tinting on the near-black background."""
    os.makedirs(PREVIEW, exist_ok=True)
    bg, fg = (10, 11, 13), (245, 255, 0)

    def tint(mask):
        base = Image.new("RGB", mask.size, bg)
        return Image.composite(Image.new("RGB", mask.size, fg), base, mask)

    imgs = pv["logo"]
    sheet = Image.new("RGB", (sum(i.size[0] for i in imgs) + 60, max(i.size[1] for i in imgs) + 20), bg)
    x = 10
    for im in imgs:
        sheet.paste(tint(im), (x, 10))
        x += im.size[0] + 10
    sheet.save(os.path.join(PREVIEW, "logo_parts.png"))

    icons = pv["icons"]
    sheet = Image.new("RGB", (len(ICONS) * 84 + 10, 120), bg)
    for k in range(len(ICONS)):
        sheet.paste(tint(icons[2 * k]), (10 + k * 84, 10))
        sheet.paste(tint(icons[2 * k + 1]), (10 + k * 84, 40))
    sheet.save(os.path.join(PREVIEW, "icons.png"))

    lines = ["Skull Breaker  WiFi Bluetooth 2.4 GHz Tools Settings",
             "Appearance  Theme  Layout  Brightness  About 0123",
             "[ OK ] SD card   SDHC 7.5 GB   gjpqy",
             "PROJECT SKULL BREAKER V3", "75%"]
    sheet = Image.new("RGB", (330 * 2, 60 * len(pv["fonts"])), bg)
    y = 10
    for (name, ascent, descent, glyphs), text in zip(pv["fonts"], lines + [lines[-1]]):
        gmap = {g[0]: g for g in glyphs}
        x = 10
        base = y + ascent
        for ch in text:
            g = gmap.get(ch)
            if not g:
                continue
            _, adv, w, h, x0, y0, data = g
            if w and h:
                m = Image.frombytes("L", (w, h), data)
                sheet.paste(Image.new("RGB", (w, h), (232, 234, 237)), (x + x0, base + y0), m)
            x += adv
        y += ascent + descent + 10
    sheet.save(os.path.join(PREVIEW, "fonts.png"))
    print("previews in", PREVIEW)


if __name__ == "__main__":
    main()
