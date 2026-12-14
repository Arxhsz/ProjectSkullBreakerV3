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
FONTS_DIR = os.path.join(ASSETS, "fonts")
F_MONO = os.path.join(FONTS_DIR, "JetBrainsMono-Variable.ttf")
F_OXANIUM = os.path.join(FONTS_DIR, "Oxanium-Variable.ttf")

PREVIEW = sys.argv[1] if len(sys.argv) > 1 else None

# ---------------------------------------------------------------- sizes
SPLASH_LOGO_W = 180     # splash + boot screen skull width (px)
SMALL_LOGO_H = 22       # status-bar logo height (px)
ICON_SIZES = (20, 24, 40, 72)
ASCII = "".join(chr(c) for c in range(32, 127))

UPPER = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
FONTS = [
    # name,        file,    size, charset, variation axes
    ("FONT_TITLE", F_OXANIUM, 25, ASCII, [620]),
    ("FONT_LABEL", F_OXANIUM, 17, ASCII, [620]),
    ("FONT_SMALL", F_OXANIUM, 13, ASCII, [620]),
    ("FONT_MONO",  F_MONO,  13, ASCII, [450]),
    ("FONT_BRAND", F_OXANIUM, 16, UPPER, [620]),
    ("FONT_BIG",   F_OXANIUM, 50, " -0123456789%", [620]),
]
WORDMARK_H = 28  # "V3" traced from assets/v3_wordmark_reference.webp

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

    def rotate(self, deg):
        self.img = self.img.rotate(deg, resample=Image.BICUBIC, center=(self.S / 2, self.S / 2))
        self.d = ImageDraw.Draw(self.img)

    def done(self, size):
        return self.img.resize((size, size), Image.BOX)


def icon_wifi(pen):
    cx, cy = 50, 78
    for r in (21, 37, 53):
        pen.arc(cx, cy, r, 225, 315)
    pen.dot(cx, cy, 7)


BLUETOOTH_RUNE = [(37, 34), (65, 63), (50, 77), (50, 23),
                  (65, 37), (37, 66)]


def bluetooth_signal(pen):
    pen.arc(50, 50, 40, 146, 214, w=6)
    pen.arc(50, 50, 40, -34, 34, w=6)


def icon_bluetooth(pen):
    bluetooth_signal(pen)
    pen.line(BLUETOOTH_RUNE, w=9)


def icon_radio(pen):
    pen.line([(50, 46), (50, 86)])
    pen.line([(38, 86), (62, 86)])
    pen.dot(50, 38, 8)
    for r in (19, 33):
        pen.arc(50, 38, r, 140, 220)
        pen.arc(50, 38, r, -40, 40)


def _inflate(pts, k):
    # Push each vertex out from the centroid by k units (to cut a clean margin).
    cx = sum(p[0] for p in pts) / len(pts)
    cy = sum(p[1] for p in pts) / len(pts)
    out = []
    for x, y in pts:
        dx, dy = x - cx, y - cy
        d = math.hypot(dx, dy) or 1
        out.append((x + dx / d * k, y + dy / d * k))
    return out


def icon_attack(pen):
    # Wireless signal struck by a lightning bolt: a clean upward fan, cut by a
    # gap so the bolt reads clearly over the arcs.
    cx, cy = 50, 74
    for r in (20, 36, 52):
        pen.arc(cx, cy, r, 234, 306, w=8)
    pen.dot(cx, cy, 7)
    bolt = [(57, 18), (37, 55), (50, 55), (44, 86), (66, 45), (52, 45)]
    pen.poly(_inflate(bolt, 3.4), fill=0)
    pen.poly(bolt, fill=255)


def wrench_shape(pen, fill=255):
    """Open-end wrench on a 45 degree diagonal: jaw top-right, handle to bottom-left."""
    d = 1 / math.sqrt(2)
    hx, hy = 64, 36           # head centre
    pen.line([(hx - 8, hy + 8), (24, 76)], w=13, fill=fill)
    pen.dot(hx, hy, 20, fill=fill)
    # Jaw slot, opening away from the handle (towards top-right).
    ux, uy = d, -d            # along the slot
    vx, vy = d, d             # across the slot
    hw, depth = 7.5, 26
    pts = [(hx - vx * hw, hy - vy * hw), (hx + vx * hw, hy + vy * hw),
           (hx + vx * hw + ux * depth, hy + vy * hw + uy * depth),
           (hx - vx * hw + ux * depth, hy - vy * hw + uy * depth)]
    pen.poly(pts, fill=0)
    pen.dot(hx, hy, hw, fill=0)      # round bottom of the slot
    pen.dot(24, 76, 3.4, fill=0)     # hanging hole


def icon_tools(pen):
    wrench_shape(pen)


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


def icon_chevron_thin(pen):
    pen.line([(38, 22), (62, 50), (38, 78)], w=6)


def icon_sd(pen, cross=False):
    # Mirror the card silhouette from the supplied reference, keeping SD legible.
    pen.line([(21, 9), (69, 9), (73, 13), (73, 29), (83, 35),
              (83, 43), (79, 46), (83, 49), (83, 85), (79, 90),
              (21, 90), (17, 86), (17, 13), (21, 9)], w=4.8)
    for x in (25, 41, 57):
        pen.d.rounded_rectangle((pen.p(x, 15), pen.p(x + 8, 29)),
                                radius=1.8 * pen.u, fill=255)
    if cross:
        pen.line([(42, 55), (62, 76)], w=7)
        pen.line([(62, 55), (42, 76)], w=7)
    else:
        pen.line([(43, 62), (40, 59), (34, 59), (31, 62), (32, 66),
                  (41, 69), (44, 72), (43, 76), (40, 79), (33, 79), (30, 76)], w=4.8)
        pen.line([(53, 79), (53, 59), (60, 59), (65, 61), (68, 65), (68, 73),
                  (65, 77), (60, 79), (53, 79)], w=4.8)


def icon_sd_x(pen):
    icon_sd(pen, cross=True)


def sd_status_mask(draw):
    pen = Pen(72)
    draw(pen)
    img = pen.img.crop(pen.img.getbbox())
    h = 20
    w = max(1, round(img.width * h / img.height))
    return img.resize((w, h), Image.LANCZOS)


def icon_display(pen):
    a, b = pen.p(12, 18), pen.p(88, 68)
    pen.d.rounded_rectangle((a[0], a[1], b[0], b[1]), radius=8 * pen.u, outline=255,
                            width=round(STROKE * pen.u))
    pen.line([(50, 70), (50, 82)])
    pen.line([(32, 84), (68, 84)])


def icon_led(pen):
    # LED: dome + two legs, with three light rays
    pen.arc(50, 46, 16, 180, 360)
    pen.line([(34, 46), (34, 64), (66, 64), (66, 46)])
    pen.line([(42, 66), (42, 88)])
    pen.line([(58, 66), (58, 80)])
    for ang in (-150, -90, -30):
        t = math.radians(ang)
        pen.line([(50 + 27 * math.cos(t), 46 + 27 * math.sin(t)),
                  (50 + 36 * math.cos(t), 46 + 36 * math.sin(t))])


def icon_battery(pen):
    a, b = pen.p(10, 30), pen.p(82, 70)
    pen.d.rounded_rectangle((a[0], a[1], b[0], b[1]), radius=8 * pen.u, outline=255,
                            width=round(STROKE * pen.u))
    a, b = pen.p(86, 42), pen.p(93, 58)
    pen.d.rounded_rectangle((a[0], a[1], b[0], b[1]), radius=2 * pen.u, fill=255)
    a, b = pen.p(21, 41), pen.p(48, 59)
    pen.d.rounded_rectangle((a[0], a[1], b[0], b[1]), radius=3 * pen.u, fill=255)


def icon_system(pen):
    a, b = pen.p(26, 26), pen.p(74, 74)
    pen.d.rounded_rectangle((a[0], a[1], b[0], b[1]), radius=8 * pen.u, outline=255,
                            width=round(STROKE * pen.u))
    a, b = pen.p(40, 40), pen.p(60, 60)
    pen.d.rounded_rectangle((a[0], a[1], b[0], b[1]), radius=3 * pen.u, fill=255)
    for k in (38, 50, 62):
        pen.line([(k, 10), (k, 20)], w=6.5)
        pen.line([(k, 80), (k, 90)], w=6.5)
        pen.line([(10, k), (20, k)], w=6.5)
        pen.line([(80, k), (90, k)], w=6.5)


def icon_folder(pen):
    pen.poly([(10, 24), (40, 24), (48, 33), (90, 33), (90, 80), (10, 80)])
    pen.poly([(17, 42), (83, 42), (83, 73), (17, 73)], fill=0)

def icon_folder_add(pen):
    icon_folder(pen)
    pen.line([(51, 48), (51, 68)], w=5)
    pen.line([(41, 58), (61, 58)], w=5)


def icon_file(pen):
    pen.poly([(22, 10), (60, 10), (78, 28), (78, 90), (22, 90)])
    pen.poly([(29, 17), (56, 17), (56, 32), (71, 32), (71, 83), (29, 83)], fill=0)
    for y in (46, 58, 70):
        pen.line([(37, y), (63, y)], w=5.5)


def curved_arrow(pen, end, clockwise):
    cx, cy, radius = 50, 51, 32
    sweep = 255
    pen.arc(cx, cy, radius, end - sweep if clockwise else end,
            end if clockwise else end + sweep, w=8)
    angle = math.radians(end)
    x, y = cx + radius * math.cos(angle), cy + radius * math.sin(angle)
    direction = 1 if clockwise else -1
    tx, ty = -math.sin(angle) * direction, math.cos(angle) * direction
    nx, ny = math.cos(angle), math.sin(angle)
    pen.poly([(x + 9 * tx, y + 9 * ty),
              (x - 13 * tx + 11 * nx, y - 13 * ty + 11 * ny),
              (x - 13 * tx - 11 * nx, y - 13 * ty - 11 * ny)])


def icon_restore(pen):
    curved_arrow(pen, 196, clockwise=False)


def icon_clock(pen):
    pen.ring(50, 50, 36)
    pen.line([(50, 50), (50, 28)])
    pen.line([(50, 50), (66, 60)])


def icon_mode(pen):
    # crescent moon
    pen.dot(50, 50, 36)
    pen.dot(66, 38, 30, fill=0)


def icon_rotate(pen):
    curved_arrow(pen, -61, clockwise=True)


def icon_play(pen):
    pen.poly([(30, 18), (80, 50), (30, 82)])

def icon_saver(pen):
    icon_display(pen)
    pen.line([(38, 43), (62, 43)], w=5)
    pen.line([(50, 31), (50, 55)], w=5)


def icon_boot(pen):
    pen.line([(17, 80), (50, 21), (83, 80), (17, 80)], w=7)
    pen.line([(50, 43), (50, 57)], w=7)
    pen.dot(50, 68, 4)


def icon_pulse(pen):
    pen.line([(9, 55), (28, 55), (39, 30), (54, 76), (67, 48), (91, 48)], w=8)


def icon_power(pen):
    pen.arc(50, 54, 32, -60, 240)
    pen.line([(50, 12), (50, 48)])


ICONS = [
    ("wifi", icon_wifi), ("bluetooth", icon_bluetooth), ("radio", icon_radio),
    ("attack", icon_attack),
    ("tools", icon_tools), ("settings", icon_settings),
    ("appearance", icon_appearance), ("layout", icon_layout), ("theme", icon_theme),
    ("brightness", icon_brightness), ("about", icon_about),
    ("check", icon_check), ("chevron", icon_chevron), ("chevron_thin", icon_chevron_thin),
    ("sd", icon_sd), ("sd_x", icon_sd_x),
    ("display", icon_display), ("led", icon_led), ("battery", icon_battery),
    ("system", icon_system), ("folder", icon_folder), ("folder_add", icon_folder_add), ("file", icon_file),
    ("restore", icon_restore), ("clock", icon_clock), ("mode", icon_mode),
    ("rotate", icon_rotate), ("play", icon_play), ("power", icon_power),
    ("saver", icon_saver), ("boot", icon_boot), ("pulse", icon_pulse),
]


# ------------------------------------------------ hover animations (main menu)
def poly_partial(pen, pts, frac):
    """Draw only the first `frac` of a polyline's length."""
    segs = list(zip(pts, pts[1:]))
    lens = [math.dist(a, b) for a, b in segs]
    left = sum(lens) * frac
    out = [pts[0]]
    for (a, b), L in zip(segs, lens):
        if left <= 0:
            break
        t = min(1, left / L)
        out.append((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t))
        left -= L
    if len(out) >= 2:
        pen.line(out)


def anim_wifi(pen, f):
    # dot -> +inner -> +middle -> +outer -> hold
    pen.dot(50, 78, 7)
    for k, r in enumerate((21, 37, 53)):
        if f > k:
            pen.arc(50, 78, r, 225, 315)


def anim_bluetooth(pen, f):
    if f >= 4:
        bluetooth_signal(pen)
    if f >= 5:
        pen.line(BLUETOOTH_RUNE, w=9)
    else:
        poly_partial(pen, BLUETOOTH_RUNE, (f + 1) / 6)


def anim_radio(pen, f):
    pen.line([(50, 46), (50, 86)])
    pen.line([(38, 86), (62, 86)])
    pen.dot(50, 38, 8)
    for k, r in enumerate((19, 33)):
        if f > k:
            pen.arc(50, 38, r, 140, 220)
            pen.arc(50, 38, r, -40, 40)


WRENCH_ANGLES = (0, 9, 16, 9, 0, -9, -16, -9)


def anim_tools(pen, f):
    wrench_shape(pen)
    pen.rotate(WRENCH_ANGLES[f])


def anim_settings(pen, f):
    icon_settings(pen)
    pen.rotate(-45 * f / 8)  # 8 teeth: 45 deg is one full period -> seamless


ANIMS = [
    # icon name, frames, ms per frame, frame painter
    ("wifi", 5, 200, anim_wifi),
    ("bluetooth", 7, 110, anim_bluetooth),
    ("radio", 4, 240, anim_radio),
    ("tools", 8, 85, anim_tools),
    ("settings", 8, 70, anim_settings),
]
ANIM_SIZES = (24, 40)


# ================================================================ fonts
def build_font(path, size, charset, axes):
    f = ImageFont.truetype(path, size)
    f.set_variation_by_axes(axes)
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


def load_wordmark():
    """The 'V3' under the skull in the user's reference image, as ink coverage."""
    im = Image.open(os.path.join(ASSETS, "v3_wordmark_reference.webp")).convert("L")
    region = im.crop((0, 880, im.size[0], im.size[1]))
    # Yellow background reads ~226, ink ~0: map 40..200 darkness to 0..255.
    ink = region.point(lambda v: max(0, min(255, round((215 - v) * 255 / 175))))
    bbox = ink.point(lambda v: 255 if v > 128 else 0).getbbox()
    pad = 3
    return ink.crop((bbox[0] - pad, bbox[1] - pad, bbox[2] + pad, bbox[3] + pad))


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
    mid = fit(ink, bbox, height=96) # Bounce screen saver
    c_lines.append(f"static const uint8_t LOGO_MID_DATA[] = {{\n{c_bytes(mid.tobytes())}\n}};")
    c_lines.append(f"const AlphaMask LOGO_MID = {{LOGO_MID_DATA, {mid.size[0]}, {mid.size[1]}}};")
    h_lines.append("extern const AlphaMask LOGO_MID;")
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

    # ---- hover animations
    h_lines += ["", "// Hover animations for main-menu icons (frames at 24 and 40 px).",
                "struct IconAnim { const AlphaMask *icon; const AlphaMask *f24; const AlphaMask *f40;",
                "                  uint8_t frames; uint16_t frameMs; };"]
    anim_prev = []
    refs_all = []
    for name, frames, ms, fn in ANIMS:
        per = {}
        for sz in ANIM_SIZES:
            refs = []
            for f in range(frames):
                pen = Pen(sz)
                fn(pen, f)
                img = pen.done(sz)
                var = f"ANIM_{name.upper()}_{sz}_{f}"
                c_lines.append(f"static const uint8_t {var}[] = {{\n{c_bytes(img.tobytes())}\n}};")
                refs.append(f"{{{var}, {sz}, {sz}}}")
                if sz == 40:
                    anim_prev.append((name, f, img))
            c_lines.append(f"static const AlphaMask ANIM_{name.upper()}_{sz}[] = {{{', '.join(refs)}}};")
        refs_all.append(f"{{ICON_{name.upper()}, ANIM_{name.upper()}_24, ANIM_{name.upper()}_40, {frames}, {ms}}}")
    c_lines.append("const IconAnim ICON_ANIMS[] = {\n  " + ",\n  ".join(refs_all) + "\n};")
    h_lines.append(f"constexpr int ICON_ANIM_COUNT = {len(ANIMS)};")
    h_lines.append("extern const IconAnim ICON_ANIMS[ICON_ANIM_COUNT];")
    previews["anims"] = anim_prev

    # ---- MicroSD status masks share the menu silhouettes.
    for symbol, draw in (("SD_STATUS", icon_sd), ("SD_STATUS_REMOVED", icon_sd_x)):
        mask = sd_status_mask(draw)
        c_lines.append(f"static const uint8_t {symbol}_DATA[] = {{\n{c_bytes(mask.tobytes())}\n}};")
        c_lines.append(f"const AlphaMask {symbol} = {{{symbol}_DATA, {mask.width}, {mask.height}}};")
        h_lines.append(f"extern const AlphaMask {symbol};")
        previews[symbol] = mask

    # ---- V3 wordmark
    wm_src = load_wordmark()
    wm = wm_src.resize((round(wm_src.size[0] * WORDMARK_H / wm_src.size[1]), WORDMARK_H), Image.BOX)
    c_lines.append(f"static const uint8_t WORDMARK_V3_DATA[] = {{\n{c_bytes(wm.tobytes())}\n}};")
    c_lines.append(f"const AlphaMask WORDMARK_V3 = {{WORDMARK_V3_DATA, {wm.size[0]}, {wm.size[1]}}};")
    h_lines.append("extern const AlphaMask WORDMARK_V3;")
    previews["logo"].append(wm)

    # ---- fonts
    h_lines.append("")
    font_prev = []
    all_fonts = [(n, build_font(path, size, cs, axes)) for n, path, size, cs, axes in FONTS]
    for name, (ascent, descent, glyphs) in all_fonts:
        charset = "".join(g[0] for g in glyphs)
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

    # Output dirs are overridable so the PlatformIO build can emit the big
    # assets.cpp into .pio/ (out of the source tree) instead of src/gen/.
    inc_out = os.environ.get("SB_GEN_INC_DIR", os.path.join(ROOT, "include", "gen"))
    src_out = os.environ.get("SB_GEN_SRC_DIR", os.path.join(ROOT, "src", "gen"))
    os.makedirs(inc_out, exist_ok=True)
    os.makedirs(src_out, exist_ok=True)
    with open(os.path.join(inc_out, "assets.h"), "w", newline="\n") as fh:
        fh.write("\n".join(h_lines) + "\n")
    with open(os.path.join(src_out, "assets.cpp"), "w", newline="\n") as fh:
        fh.write("\n".join(c_lines) + "\n")
    print(f"wrote {inc_out}\\assets.h, {src_out}\\assets.cpp")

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

    lines = ["Skull Breaker  Settings  Display",
             "WiFi  Bluetooth  2.4 GHz  Tools  Storage  LED",
             "Wireless networks  Accent color  SDHC 7.5 GB",
             "[ OK ] SD card   SDHC 7.5 GB   gjpqy",
             "PROJECT SKULL BREAKER V3", "75%",
             "SKULLBREAKER V3 // SELECT MODULE", "SETTINGS  WIFI 2.4GHZ"]
    sheet = Image.new("RGB", (330 * 2, 75 * len(pv["fonts"])), bg)
    y = 10
    for (name, ascent, descent, glyphs), text in zip(pv["fonts"], lines):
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

    for symbol in ("SD_STATUS", "SD_STATUS_REMOVED"):
        mask = pv[symbol]
        tint(mask).resize((mask.width * 8, mask.height * 8), Image.NEAREST).save(
            os.path.join(PREVIEW, symbol.lower() + ".png"))

    an = pv["anims"]
    sheet = Image.new("RGB", (10 + 8 * 50, 10 + 5 * 50), bg)
    row = {}
    for name, f, img in an:
        r = row.setdefault(name, len(row))
        sheet.paste(tint(img), (10 + f * 50, 10 + r * 50))
    sheet.save(os.path.join(PREVIEW, "anims.png"))
    print("previews in", PREVIEW)


if __name__ == "__main__":
    main()
