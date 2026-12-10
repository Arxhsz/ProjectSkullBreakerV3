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
F_RUSSO = os.path.join(FONTS_DIR, "RussoOne-Regular.ttf")         # logo / headings
F_CHAKRA_MED = os.path.join(FONTS_DIR, "ChakraPetch-Medium.ttf")   # small text
F_CHAKRA_SEMI = os.path.join(FONTS_DIR, "ChakraPetch-SemiBold.ttf")  # labels
F_SHARE_MONO = os.path.join(FONTS_DIR, "ShareTechMono-Regular.ttf")  # boot log / values

PREVIEW = sys.argv[1] if len(sys.argv) > 1 else None

# ---------------------------------------------------------------- sizes
SPLASH_LOGO_W = 180     # splash + boot screen skull width (px)
SMALL_LOGO_H = 22       # status-bar logo height (px)
ICON_SIZES = (20, 24, 40, 72)
ASCII = "".join(chr(c) for c in range(32, 127))

UPPER = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
FONTS = [
    # name,        file,           size, charset
    ("FONT_TITLE", F_RUSSO,        23, ASCII),
    ("FONT_LABEL", F_CHAKRA_SEMI,  18, ASCII),
    ("FONT_SMALL", F_CHAKRA_MED,   14, ASCII),
    ("FONT_MONO",  F_SHARE_MONO,   14, ASCII),
    ("FONT_BRAND", F_RUSSO,        19, UPPER),
    ("FONT_BIG",   F_RUSSO,        52, " -0123456789%"),
]
WORDMARK_H = 40  # "V3" traced from assets/v3_wordmark_reference.webp

# V2's native 5x7 display font (from Project-SKULLBREAKER-v2, src/ui/MainMenu.cpp),
# used by the Classic V2 layout. Rows use the low 5 bits. Lowercase = uppercase.
PIXEL_GLYPHS = {
    'A': (0x0E,0x11,0x11,0x1F,0x11,0x11,0x11), 'B': (0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E),
    'C': (0x0F,0x10,0x10,0x10,0x10,0x10,0x0F), 'D': (0x1E,0x11,0x11,0x11,0x11,0x11,0x1E),
    'E': (0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F), 'F': (0x1F,0x10,0x10,0x1E,0x10,0x10,0x10),
    'G': (0x0F,0x10,0x10,0x17,0x11,0x11,0x0E), 'H': (0x11,0x11,0x11,0x1F,0x11,0x11,0x11),
    'I': (0x1F,0x04,0x04,0x04,0x04,0x04,0x1F), 'J': (0x07,0x02,0x02,0x02,0x12,0x12,0x0C),
    'K': (0x11,0x12,0x14,0x18,0x14,0x12,0x11), 'L': (0x10,0x10,0x10,0x10,0x10,0x10,0x1F),
    'M': (0x11,0x1B,0x15,0x15,0x11,0x11,0x11), 'N': (0x11,0x19,0x15,0x13,0x11,0x11,0x11),
    'O': (0x0E,0x11,0x11,0x11,0x11,0x11,0x0E), 'P': (0x1E,0x11,0x11,0x1E,0x10,0x10,0x10),
    'Q': (0x0E,0x11,0x11,0x11,0x15,0x12,0x0D), 'R': (0x1E,0x11,0x11,0x1E,0x14,0x12,0x11),
    'S': (0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E), 'T': (0x1F,0x04,0x04,0x04,0x04,0x04,0x04),
    'U': (0x11,0x11,0x11,0x11,0x11,0x11,0x0E), 'V': (0x11,0x11,0x11,0x11,0x11,0x0A,0x04),
    'W': (0x11,0x11,0x11,0x15,0x15,0x1B,0x11), 'X': (0x11,0x11,0x0A,0x04,0x0A,0x11,0x11),
    'Y': (0x11,0x11,0x0A,0x04,0x04,0x04,0x04), 'Z': (0x1F,0x01,0x02,0x04,0x08,0x10,0x1F),
    '0': (0x0E,0x11,0x13,0x15,0x19,0x11,0x0E), '1': (0x04,0x0C,0x04,0x04,0x04,0x04,0x0E),
    '2': (0x0E,0x11,0x01,0x02,0x04,0x08,0x1F), '3': (0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E),
    '4': (0x02,0x06,0x0A,0x12,0x1F,0x02,0x02), '5': (0x1F,0x10,0x10,0x1E,0x01,0x01,0x1E),
    '6': (0x0E,0x10,0x10,0x1E,0x11,0x11,0x0E), '7': (0x1F,0x01,0x02,0x04,0x08,0x08,0x08),
    '8': (0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E), '9': (0x0E,0x11,0x11,0x0F,0x01,0x01,0x0E),
    '-': (0x00,0x00,0x00,0x1F,0x00,0x00,0x00), '.': (0x00,0x00,0x00,0x00,0x00,0x06,0x06),
    '/': (0x01,0x02,0x04,0x08,0x10,0x00,0x00), ':': (0x00,0x04,0x04,0x00,0x04,0x04,0x00),
    '%': (0x19,0x1A,0x04,0x08,0x16,0x06,0x00), '_': (0x00,0x00,0x00,0x00,0x00,0x00,0x1F),
    '?': (0x0E,0x11,0x01,0x02,0x04,0x00,0x04), '+': (0x00,0x04,0x04,0x1F,0x04,0x04,0x00),
    '>': (0x10,0x08,0x04,0x02,0x04,0x08,0x10), '<': (0x01,0x02,0x04,0x08,0x04,0x02,0x01),
    '=': (0x00,0x1F,0x00,0x1F,0x00,0x00,0x00),
    # Added for v3 (not in V2's table):
    '#': (0x0A,0x1F,0x0A,0x0A,0x1F,0x0A,0x00), '(': (0x02,0x04,0x08,0x08,0x08,0x04,0x02),
    ')': (0x08,0x04,0x02,0x02,0x02,0x04,0x08), ',': (0x00,0x00,0x00,0x00,0x06,0x02,0x04),
    '!': (0x04,0x04,0x04,0x04,0x04,0x00,0x04), "'": (0x04,0x04,0x08,0x00,0x00,0x00,0x00),
    '[': (0x0E,0x08,0x08,0x08,0x08,0x08,0x0E), ']': (0x0E,0x02,0x02,0x02,0x02,0x02,0x0E),
    '*': (0x00,0x15,0x0E,0x1F,0x0E,0x15,0x00), '"': (0x0A,0x0A,0x00,0x00,0x00,0x00,0x00),
    '|': (0x04,0x04,0x04,0x04,0x04,0x04,0x04), '&': (0x0C,0x12,0x14,0x08,0x15,0x12,0x0D),
}
PIXEL_FONTS = [("FONT_PX2", 2), ("FONT_PX3", 3)]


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


def icon_bluetooth(pen):
    pen.line([(32, 31), (68, 66), (50, 84), (50, 16), (68, 34), (32, 69)])


def icon_radio(pen):
    pen.line([(50, 46), (50, 86)])
    pen.line([(38, 86), (62, 86)])
    pen.dot(50, 38, 8)
    for r in (19, 33):
        pen.arc(50, 38, r, 140, 220)
        pen.arc(50, 38, r, -40, 40)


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


# microSD icon in Project-SKULLBREAKER-v2's style (MainMenu.cpp
# drawStatusBar): outlined card, clipped top-left corner, four contacts,
# "SD" lettering. Redrawn for V3 at 22 x 20 with 2 px strokes so it has
# the same weight as V3's other icons. "#" = ink.
SD_ART = [
    "......##############..",
    ".....################.",
    "....##..............##",
    "...##...##.##.##.##.##",
    "..##....##.##.##.##.##",
    ".##.....##.##.##.##.##",
    "##......##.##.##.##.##",
    "##..................##",
    "##..................##",
    "##..######..#####...##",
    "##..######..######..##",
    "##..##......##..##..##",
    "##..######..##..##..##",
    "##..######..##..##..##",
    "##......##..##..##..##",
    "##..######..######..##",
    "##..######..#####...##",
    "##..................##",
    "######################",
    "######################",
]
SD_W, SD_H = len(SD_ART[0]), len(SD_ART)
assert all(len(r) == SD_W for r in SD_ART)


def icon_sd(pen):
    # The pixel art scaled into the icon box (crisp blocks, V2 look).
    u = 84.0 / SD_W
    ox, oy = (100 - SD_W * u) / 2, (100 - SD_H * u) / 2
    for y, row in enumerate(SD_ART):
        for x, ch in enumerate(row):
            if ch == "#":
                a, b = pen.p(ox + x * u, oy + y * u), pen.p(ox + (x + 1) * u, oy + (y + 1) * u)
                pen.d.rectangle((a[0], a[1], b[0] - 1, b[1] - 1), fill=255)


def sd_status_mask(scale=1):
    """Status-bar SD icon: the pixel art at 1:1 (22 x 20)."""
    img = Image.new("L", (SD_W, SD_H), 0)
    for y, row in enumerate(SD_ART):
        for x, ch in enumerate(row):
            if ch == "#":
                img.putpixel((x, y), 255)
    return img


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


def icon_file(pen):
    pen.poly([(22, 10), (60, 10), (78, 28), (78, 90), (22, 90)])
    pen.poly([(29, 17), (56, 17), (56, 32), (71, 32), (71, 83), (29, 83)], fill=0)
    for y in (46, 58, 70):
        pen.line([(37, y), (63, y)], w=5.5)


def icon_restore(pen):
    pen.arc(50, 52, 30, 200, 470)
    # arrow head at the arc start (angle 200 deg)
    t = math.radians(200)
    x0, y0 = 50 + 30 * math.cos(t), 52 + 30 * math.sin(t)
    pen.poly([(x0 - 14, y0 - 4), (x0 + 10, y0 - 12), (x0 + 2, y0 + 12)])


def icon_clock(pen):
    pen.ring(50, 50, 36)
    pen.line([(50, 50), (50, 28)])
    pen.line([(50, 50), (66, 60)])


def icon_mode(pen):
    # crescent moon
    pen.dot(50, 50, 36)
    pen.dot(66, 38, 30, fill=0)


def icon_rotate(pen):
    pen.arc(50, 50, 32, -60, 200)
    t = math.radians(-60)
    x0, y0 = 50 + 32 * math.cos(t), 50 + 32 * math.sin(t)
    pen.poly([(x0 - 12, y0 - 10), (x0 + 14, y0 - 6), (x0 + 2, y0 + 14)])


def icon_play(pen):
    pen.poly([(30, 18), (80, 50), (30, 82)])


def icon_power(pen):
    pen.arc(50, 54, 32, -60, 240)
    pen.line([(50, 12), (50, 48)])


ICONS = [
    ("wifi", icon_wifi), ("bluetooth", icon_bluetooth), ("radio", icon_radio),
    ("tools", icon_tools), ("settings", icon_settings),
    ("appearance", icon_appearance), ("layout", icon_layout), ("theme", icon_theme),
    ("brightness", icon_brightness), ("about", icon_about),
    ("check", icon_check), ("chevron", icon_chevron), ("chevron_thin", icon_chevron_thin),
    ("sd", icon_sd),
    ("display", icon_display), ("led", icon_led), ("battery", icon_battery),
    ("system", icon_system), ("folder", icon_folder), ("file", icon_file),
    ("restore", icon_restore), ("clock", icon_clock), ("mode", icon_mode),
    ("rotate", icon_rotate), ("play", icon_play), ("power", icon_power),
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
    poly_partial(pen, [(32, 31), (68, 66), (50, 84), (50, 16), (68, 34), (32, 69)],
                 min(1.0, (f + 1) / 6))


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
def build_font(path, size, charset):
    f = ImageFont.truetype(path, size)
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


def build_pixel_font(scale):
    """V2 5x7 font as an AAFont (crisp: coverage is 0 or 255)."""
    glyphs = []
    for c in ASCII:
        rows = PIXEL_GLYPHS.get(c.upper())
        adv = 6 * scale  # 5 px glyph + 1 px gap, like V2
        if rows is None or not any(rows):
            glyphs.append((c, adv, 0, 0, 0, 0, b""))
            continue
        img = Image.new("L", (5 * scale, 7 * scale), 0)
        d = ImageDraw.Draw(img)
        for r, bits in enumerate(rows):
            for col in range(5):
                if bits & (1 << (4 - col)):
                    d.rectangle((col * scale, r * scale, col * scale + scale - 1,
                                 r * scale + scale - 1), fill=255)
        glyphs.append((c, adv, 5 * scale, 7 * scale, 0, -7 * scale, img.tobytes()))
    return 7 * scale, 2 * scale, glyphs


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

    # ---- status-bar SD icon (pixel-exact)
    sdm = sd_status_mask()
    c_lines.append(f"static const uint8_t SD_STATUS_DATA[] = {{\n{c_bytes(sdm.tobytes())}\n}};")
    c_lines.append(f"const AlphaMask SD_STATUS = {{SD_STATUS_DATA, {sdm.size[0]}, {sdm.size[1]}}};")
    h_lines.append("extern const AlphaMask SD_STATUS;")
    previews["sd"] = sdm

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
    all_fonts = [(n, build_font(path, size, cs)) for n, path, size, cs in FONTS]
    all_fonts += [(n, build_pixel_font(sc)) for n, sc in PIXEL_FONTS]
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

    sdm = pv["sd"]
    tint(sdm).resize((sdm.size[0] * 8, sdm.size[1] * 8), Image.NEAREST).save(os.path.join(PREVIEW, "sd_status.png"))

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
