#!/usr/bin/env python3
"""Make src/ui/island_gfx.c: the ISLAND screen style's fonts and icons, as 4-bit coverage (two pixels a byte).

    python tools/mkisland.py --fonts /Library/Fonts        # needs Pillow and the Barlow TTFs

The letters are drawn from Barlow (SIL Open Font License 1.1, docs/THIRD-PARTY.md). The icons are drawn here from
plain shapes. The C file is kept in the repository, so a build needs neither Pillow nor the fonts."""
import argparse
import math
import os

from PIL import Image, ImageChops, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASCII = ''.join(map(chr, range(32, 127)))
CAPS = ''.join(map(chr, range(32, 96)))
# name, file, size in pixels, characters, digits all as wide as the widest
FONTS = [
    ('S', 'Barlow-SemiBold.ttf', 11.4, ASCII, False),      # capitals 8 high: labels, pills, hints
    ('M', 'Barlow-SemiBold.ttf', 12.9, ASCII, False),      # 9 high: rows
    ('L', 'Barlow-Bold.ttf', 15.7, ASCII, False),          # 11 high: titles
    ('XL', 'Barlow-SemiBold.ttf', 24.3, ' -.0123456789:_', True),   # 17 high: the frequency
    ('C1', 'Barlow-Bold.ttf', 9.8, CAPS, True),        # 7 high (10 fills 8 rows): UI_PrintString's 6 x 8 cell
    ('C2', 'Barlow-SemiBold.ttf', 20, CAPS, True),         # 14 high: the cell twice as large, and larger ones from it
    ('XS', 'Barlow-SemiBold.ttf', 8.6, ' +-.0123456789', False),    # 6 high: row numbers
]
TIMES = {'S': 6, 'M': 7}    # the same letters again with digits all this wide, for what counts: it must not move
ICON = 16
ICONS = ('BT', 'ABOUT', 'LOCK', 'LAMP', 'WARN', 'NEWS')     # 16 x 16: the bar
SMALL = 12                                                 # the settings' rows
SMALLS = ('TX', 'DISPLAY', 'APPS', 'POWER', 'BATTERY', 'SYSTEM', 'ABOUT',
          'CHANNEL', 'HEARD', 'RADIO', 'FM', 'WEATHER', 'SCAN', 'ZONES', 'SCOPE', 'BT', 'THEME', 'TIMER', 'TEXT', 'GAME', 'MORSE',
          'CALC', 'VOICE', 'COPY', 'GAUGE', 'LOCK', 'ANCHOR')
S = 16                                                     # supersampling


def pack(px):
    px = list(px) + [0] * (len(px) % 2)
    return [px[i] << 4 | px[i + 1] for i in range(0, len(px), 2)]


def font(name, path, size, chars, tab):
    f = ImageFont.truetype(path, size)
    asc = round(-f.getbbox('H', anchor='ls')[1])
    adv = {c: f.getlength(c) for c in chars}
    wide = max(adv[c] for c in chars if c.isdigit())
    data, rows = [], []
    first, last = ord(chars[0]), max(map(ord, chars))
    for o in range(first, last + 1):
        c = chr(o)
        if c not in chars:
            rows.append((0, 0, 0, 0, 0, 0))
            continue
        a = wide if tab and c.isdigit() else adv[c]
        im = Image.new('L', (64, 64))
        ImageDraw.Draw(im).text((16 + (a - adv[c]) / 2, 40), 'O' if c == 'Q' and asc < 8 else c, 255, font=f, anchor='ls')
        if c == 'Q' and asc < 8:                           # its tail is too faint this small: an O with one of our own
            d, e = ImageDraw.Draw(im), im.getbbox()[2]
            d.point([(e - 3, 37), (e - 2, 38), (e - 1, 39), (e, 40)], 255)
        if c == '*' and asc < 8:                           # a speck this small: one of our own
            im = Image.new('L', (64, 64))
            for y, row in enumerate(('..#..', '#.#.#', '.###.', '#.#.#', '..#..')):
                for x, p in enumerate(row):
                    if p == '#':
                        im.putpixel((16 + x, 34 + y), 255)
            a = 6
        box = im.getbbox()
        if not box:
            rows.append((len(data), 0, 0, 0, 0, round(a)))
            continue
        x0, y0, x1, y1 = box
        px = [min(15, (v + 8) // 17) for v in im.crop(box).getdata()]
        rows.append((len(data), x1 - x0, y1 - y0, x0 - 16, y0 - 40 + asc, max(1, round(a))))
        data += pack(px)
    return name, first, last, asc, data, rows


class Pen:
    """Shapes in the icon's own 16 x 16 units, drawn large and scaled down."""
    def __init__(self):
        self.im = Image.new('L', (ICON * S, ICON * S))
        self.d = ImageDraw.Draw(self.im)

    def _p(self, pts):
        return [(x * S, y * S) for x, y in pts]

    def line(self, pts, w=1.6, c=255):
        p = self._p(pts)
        self.d.line(p, c, round(w * S), joint='curve')
        r = w * S / 2
        for x, y in (p[0], p[-1]):
            self.d.ellipse((x - r, y - r, x + r, y + r), c)

    def box(self, x0, y0, x1, y1, r=1, c=255):
        self.d.rounded_rectangle((x0 * S, y0 * S, x1 * S - 1, y1 * S - 1), r * S, c)

    def dot(self, x, y, r, c=255):
        self.d.ellipse(((x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S), c)

    def ring(self, x, y, r, w=1.6):
        self.d.ellipse(((x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S), outline=255, width=round(w * S))

    def arc(self, x, y, r, a0, a1, w=1.6):
        self.line([(x + r * math.cos(math.radians(a)), y + r * math.sin(math.radians(a))) for a in range(a0, a1 + 1, 6)], w)

    def poly(self, pts, c=255):
        self.d.polygon(self._p(pts), c)

    def done(self, size=ICON):
        im = self.im.resize((size, size), Image.BOX)
        return pack([min(15, (v + 8) // 17) for v in im.getdata()])


class Glyph:
    """A sign for the menu's rows, in its own 20 x 20 units. Solid shapes, holes with c=0."""
    def __init__(self):
        self.im = Image.new('L', (20 * S, 20 * S))
        self.d = ImageDraw.Draw(self.im)

    def box(self, x0, y0, x1, y1, r=0, c=255):
        self.d.rounded_rectangle((x0 * S, y0 * S, x1 * S - 1, y1 * S - 1), r * S, c)

    def dot(self, x, y, r, c=255):
        self.d.ellipse(((x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S), c)

    def poly(self, pts, c=255):
        self.d.polygon([(x * S, y * S) for x, y in pts], c)

    def line(self, pts, w=2, c=255):
        p, r = [(x * S, y * S) for x, y in pts], w * S / 2
        self.d.line(p, c, round(w * S), joint='curve')
        for x, y in (p[0], p[-1]):
            self.d.ellipse((x - r, y - r, x + r, y + r), c)

    def arc(self, x, y, r, a0, a1, w=2, c=255):
        self.line([(x + r * math.cos(math.radians(a)), y + r * math.sin(math.radians(a))) for a in range(a0, a1 + 1, 5)], w, c)

    def done(self, size):
        return pack([min(15, (v + 8) // 17) for v in self.im.resize((size, size), Image.BOX).getdata()])


def glyphs():
    out = {}

    def add(name):
        g = out[name] = Glyph()
        return g
    g = add('FM')                                          # waves to both sides of a dot
    g.dot(10, 10, 2.5)
    for r in (5.5, 9):
        g.arc(10, 10, r, -45, 45); g.arc(10, 10, r, 135, 225)
    g = add('WEATHER')                                     # a cloud
    g.dot(6, 12, 4); g.dot(10.5, 9, 5); g.dot(15, 12.5, 3.5); g.box(5, 11, 16, 16, 2)
    g = add('SCAN')                                        # a magnifying glass
    g.dot(8.5, 8.5, 6.5); g.dot(8.5, 8.5, 4.3, 0); g.line([(13.6, 13.6), (17.4, 17.4)], 2.8)
    g = add('ZONES')                                       # a map pin
    g.dot(10, 7.5, 6); g.poly([(4.7, 10.4), (15.3, 10.4), (10, 19)]); g.dot(10, 7.5, 2.4, 0)
    g = add('SCOPE')                                       # bars
    for x, y in ((1, 12), (5, 8), (9, 2), (13, 6), (17, 11)):
        g.box(x, y, x + 2, 18, .6)
    g = add('BT')
    g.line([(5.5, 6), (14, 14.2), (10, 18), (10, 2), (14, 5.8), (5.5, 14)], 1.9)
    g = add('THEME')                                       # a disc half filled
    g.dot(10, 10, 8.5); g.d.pieslice((3.5 * S, 3.5 * S, 16.5 * S, 16.5 * S), -90, 90, 0)
    g = add('CHANNEL')                                     # a list
    for y in (2.5, 8.75, 15):
        g.box(1.25, y, 3.75, y + 2.5); g.box(6.25, y, 18.75, y + 2.5)
    g = add('HEARD')                                       # a clock
    g.dot(10, 10, 8.5); g.dot(10, 10, 6.5, 0); g.line([(10, 5.8), (10, 10.4), (13, 12.2)], 1.8)
    g = add('RADIO')                                       # a handheld
    g.box(5, 0, 7.5, 7); g.box(5, 5, 15, 20, 1.6); g.box(7.5, 7.5, 12.5, 11.25, 0, 0)
    for x in (7.5, 11.25):
        g.box(x, 13.75, x + 1.25, 15, 0, 0); g.box(x, 16.25, x + 1.25, 17.5, 0, 0)
    g = add('TIMER')                                       # a stopwatch
    g.box(8, 0, 12, 2, .5); g.box(9, 1, 11, 5); g.dot(10, 11.5, 7.5); g.dot(10, 11.5, 5.5, 0); g.line([(10, 8), (10, 11.8)], 1.9)
    g = add('TEXT')                                        # a bubble
    g.box(1, 3, 19, 15, 5); g.poly([(4, 12), (4, 19), (11, 14)])
    for x in (6, 10, 14):
        g.dot(x, 9, 1.3, 0)
    g = add('GAME')                                        # a controller
    g.box(1, 5, 19, 15, 5); g.box(4, 9, 9, 11, 0, 0); g.box(5.5, 7.5, 7.5, 12.5, 0, 0); g.dot(12.5, 11.5, 1.2, 0); g.dot(15.5, 8.5, 1.2, 0)
    g = add('MORSE')                                       # dots and dashes
    g.dot(4, 6, 2); g.box(8, 4.5, 18, 7.5, 1.5); g.box(2, 12.5, 12, 15.5, 1.5); g.dot(16, 14, 2)
    g = add('CALC')                                        # a calculator
    g.box(3, 1, 17, 19, 2.5); g.box(5, 3, 15, 7, .5, 0)
    for x in (5, 9, 13):
        for y in (9, 13):
            g.box(x, y, x + 2, y + 2, 0, 0)
    g = add('VOICE')                                       # a voice
    for x, h in ((1, 2), (5, 5), (9, 8), (13, 5), (17, 2)):
        g.box(x, 10 - h, x + 2, 10 + h, 1)
    g = add('COPY')                                        # two sheets
    g.box(2, 2, 13, 14, 2); g.box(6, 5, 19, 20, 2.6, 0); g.box(7, 6, 18, 19, 2)
    g = add('GAUGE')                                       # a meter
    g.arc(10, 13, 8, 180, 360, 2.2); g.line([(10, 13), (14, 7.6)], 2); g.dot(10, 13, 2.2)
    g = add('LOCK')
    g.arc(10, 7, 4, 180, 360, 2.2); g.line([(6, 7), (6, 10)], 2.2); g.line([(14, 7), (14, 10)], 2.2); g.box(3, 9, 17, 18, 2)
    g = add('ANCHOR')
    g.dot(10, 4, 2.8); g.dot(10, 4, 1.1, 0); g.line([(10, 7), (10, 17)], 2); g.line([(6.5, 9), (13.5, 9)], 1.8); g.arc(10, 10.6, 7, 10, 170, 2)
    return out


def icons():
    out = []

    def add(name):
        p = Pen()
        out.append((name, p))
        return p
    p = add('CHANNEL')                                     # a stack of cards
    p.box(2, 2.5, 14, 6, 1); p.box(2, 7, 14, 10.5, 1); p.box(2, 11.5, 14, 15, 1)
    for y in (4.2, 8.7, 13.2):
        p.dot(4.3, y, .9, 0)
    p = add('RADIO')                                       # a handheld
    p.line([(5, 1.5), (5, 6)], 1.7); p.box(3.5, 5, 12.5, 15, 1.6); p.box(5.2, 6.8, 10.8, 9.8, .5, 0)
    for x in (6, 8, 10):
        p.dot(x, 11.4, .6, 0); p.dot(x, 13.2, .6, 0)
    p = add('SCAN')                                        # two arrows round a dot
    p.arc(8, 8, 5.6, 200, 330); p.arc(8, 8, 5.6, 20, 150); p.dot(8, 8, 1.7)
    p.poly([(14.9, 3.2), (14.4, 7.6), (10.7, 5.4)]); p.poly([(1.1, 12.8), (1.6, 8.4), (5.3, 10.6)])
    p = add('TX')                                          # a mast and its waves
    p.line([(8, 7), (5, 14.3)], 1.5); p.line([(8, 7), (11, 14.3)], 1.5); p.line([(6.2, 11.4), (9.8, 11.4)], 1.2); p.dot(8, 5.6, 1.6)
    p.arc(8, 5.6, 4, -48, 48, 1.4); p.arc(8, 5.6, 4, 132, 228, 1.4); p.arc(8, 5.6, 6.6, -42, 42, 1.4); p.arc(8, 5.6, 6.6, 138, 222, 1.4)
    p = add('BT')
    p.line([(4.4, 5), (11.2, 11), (8, 14), (8, 2), (11.2, 5), (4.4, 11)], 1.5)
    p = add('DISPLAY')                                     # a sun
    p.dot(8, 8, 3)
    for a in range(0, 360, 45):
        c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
        p.line([(8 + 4.9 * c, 8 + 4.9 * s), (8 + 6.3 * c, 8 + 6.3 * s)], 1.5)
    p = add('POWER')                                       # a battery with a bolt
    p.box(1.2, 4, 13.4, 12.4, 1.8); p.box(13.9, 6.6, 15.2, 9.8, .5)
    p.poly([(8.3, 4.9), (4.9, 8.8), (7, 8.8), (6.2, 11.6), (9.8, 7.6), (7.6, 7.6)], 0)
    p = add('SYSTEM')                                      # a gear
    for a in range(0, 360, 45):
        c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
        p.line([(8 + 3 * c, 8 + 3 * s), (8 + 5.7 * c, 8 + 5.7 * s)], 2.4)
    p.dot(8, 8, 4.7); p.dot(8, 8, 1.9, 0)
    p = add('ABOUT')
    p.dot(8, 8, 6.6); p.dot(8, 4.7, 1.1, 0); p.line([(8, 7.6), (8, 11.6)], 1.9, 0)
    p = add('COPY')                                        # a signal caught: a target
    p.ring(8, 8, 6.4, 1.5); p.ring(8, 8, 3.5, 1.4); p.dot(8, 8, 1.3)
    p = add('TASKS')                                       # windows
    p.box(1.8, 4.6, 10.8, 13.6, 1.5); p.box(4.2, 1.4, 15, 12.2, 2, 0); p.box(5.2, 2.4, 14.2, 11.4, 1.5)
    p.line([(7, 5), (12.4, 5)], 1.1, 0)
    p = add('MUSIC')
    p.dot(4.8, 12.2, 2.2); p.dot(11.4, 10.8, 2.2); p.line([(6.3, 12), (6.3, 3.8), (12.9, 2.4), (12.9, 10.6)], 1.5)
    p.poly([(6.3, 3.4), (12.9, 2), (12.9, 5), (6.3, 6.4)])
    p = add('WEATHER')                                     # a cloud and rain
    p.dot(5, 7.4, 3); p.dot(9.2, 5.6, 3.8); p.dot(12.3, 8, 2.5); p.box(4, 7, 12.6, 10.5, 1.4)
    for x in (5.4, 8.6, 11.8):
        p.line([(x, 12.2), (x - .9, 14.2)], 1.3)
    p = add('HEARD')                                       # a clock
    p.ring(8, 8, 6.4, 1.7); p.line([(8, 4.6), (8, 8.3), (10.8, 9.8)], 1.6)
    p = add('SCOPE')                                       # a spectrum
    for x, h in ((2.6, 3), (5.3, 6), (8, 11.5), (10.7, 7.5), (13.4, 4)):
        p.box(x - 1, 14 - h, x + 1, 14, .7)
    p = add('ZONES')                                       # a map pin
    p.dot(8, 6.2, 4.8); p.poly([(3.9, 8.6), (12.1, 8.6), (8, 15)]); p.dot(8, 6.2, 1.9, 0)
    p = add('THEME')                                       # a palette
    p.dot(8, 8, 6.6); p.dot(11.6, 12, 2.3, 0)
    for x, y in ((4.8, 6.4), (7.6, 4.3), (11, 5.8), (4.9, 10)):
        p.dot(x, y, 1.1, 0)
    p = add('LOCK')                                        # for the bar, in the middle 9 columns
    p.arc(8, 6.4, 2.6, 180, 360, 1.5); p.box(4.2, 6.6, 11.8, 12.8, 1.2)
    p = add('LAMP')
    p.dot(8, 6.4, 3.6); p.box(6.2, 9, 9.8, 11, .4); p.box(6.5, 11.7, 9.5, 13, .5)
    p = add('WARN')
    p.poly([(8, 2.6), (13.6, 13), (2.4, 13)]); p.line([(8, 6.4), (8, 9.2)], 1.4, 0); p.dot(8, 11.3, .8, 0)
    p = add('NEWS')
    p.box(2.6, 4, 13.4, 12, 1.2); p.line([(3.6, 5.2), (8, 8.8), (12.4, 5.2)], 1.2, 0)
    return out


def small_icons():
    """Those of the menu's rows: the bar's or a sign (glyphs) where there is one, larger in their box, and three of their own."""
    d = {**dict(icons()), **{n: g for n, g in glyphs().items() if n != 'SYSTEM'}}
    p = d['APPS'] = Pen()                                  # four squares
    for x in (2, 8.7):
        for y in (2, 8.7):
            p.box(x, y, x + 5.4, y + 5.4, 1.3)
    p = d['POWER'] = Pen()                                 # the power sign
    p.arc(8, 8.6, 5.2, -52, 232, 2); p.line([(8, 1.8), (8, 7.6)], 2)
    p = d['BATTERY'] = Pen()
    p.box(.6, 4, 13.6, 12.4, 2); p.box(2.4, 5.8, 11.8, 10.6, .8, 0); p.box(3.3, 6.7, 8.8, 9.7, .4); p.box(14.2, 6.6, 15.6, 9.8, .5)
    return [(n, d[n]) for n in SMALLS]


# The logo, as docs/bandit/logo.svg: outlines of Archivo Black (SIL Open Font License 1.1), 688 high with y going up.
LOGO_H, LOGO_GAP = 18, 118                                 # its letters' height in pixels; from BAND to IT, in units
LOGO_BAND = (74, 3122, """M722 519 Q722 392 607 359 L607 355 Q738 325 738 183 738 129 711 87 685 46 639 23 593 0 538 0 L74 0 74 688 532 688 Q584 688 627 666 671 645 696 606 722 567 722 519 Z M295 420 L447 420 Q469 420 483 435 498 451 498 474 L498 484 Q498 506 483 521 468 537 447 537 L295 537 Z M295 160 L463 160 Q485 160 499 175 514 191 514 214 L514 224 Q514 247 499 262 485 278 463 278 L295 278 Z M1313 0 L1284 97 1043 97 1014 0 788 0 1039 688 1296 688 1547 0 Z M1089 251 L1238 251 1166 496 1162 496 Z M2122 0 L1833 334 1833 0 1630 0 1630 688 1823 688 2112 349 2112 688 2315 688 2315 0 Z M3122 344 Q3122 0 2761 0 L2463 0 2463 688 2761 688 Q3122 688 3122 344 Z M2684 165 L2757 165 Q2896 165 2896 314 L2896 374 Q2896 523 2757 523 L2684 523 Z""")
LOGO_IT = (84, 1084, """M84 0 L84 688 305 688 305 0 Z M859 512 L859 0 638 0 638 512 412 512 412 688 1084 688 1084 512 Z""")


def logo():
    """BAND and IT, each (x from the logo's left edge, width, 4-bit pixels), and the logo's width."""
    k, at, out = LOGO_H / 688, 0, []
    whole = math.ceil((LOGO_BAND[1] - LOGO_BAND[0] + LOGO_GAP + LOGO_IT[1] - LOGO_IT[0]) * k)
    for low, high, d in (LOGO_BAND, LOGO_IT):
        im = Image.new('1', (whole * S, LOGO_H * S))
        ink, pen, line, v = ImageChops.logical_xor, None, [], d.split()
        i, cmd = 0, None
        while i < len(v):
            if v[i][0].isalpha():
                cmd, v[i] = v[i][0], v[i][1:]
                if not v[i]:
                    i += 1
                if cmd == 'Z':
                    part = Image.new('1', im.size)
                    ImageDraw.Draw(part).polygon([((at + x - low) * k * S, (688 - y) * k * S) for x, y in line], 1)
                    im, line = ink(im, part), []       # the holes are taken out
                continue
            n = {'M': 2, 'L': 2, 'Q': 4}[cmd]
            p = [float(q) for q in v[i:i + n]]
            i += n
            if cmd == 'Q':
                x0, y0 = pen
                for t in (j / 16 for j in range(1, 17)):
                    line.append(((1 - t) ** 2 * x0 + 2 * t * (1 - t) * p[0] + t * t * p[2],
                                 (1 - t) ** 2 * y0 + 2 * t * (1 - t) * p[1] + t * t * p[3]))
            else:
                line.append((p[0], p[1]))
            pen = tuple(p[-2:])
        px = im.convert('L').resize((whole, LOGO_H), Image.BOX)
        x0, _, x1, _ = px.getbbox()
        out.append((x0, x1 - x0, pack([round(q / 17) for q in px.crop((x0, 0, x1, LOGO_H)).tobytes()])))
        at += high - low + LOGO_GAP
    return out, whole


def logo_base(fonts, wide, words='OPEN UV-5R MINI', size=11.4):
    """What Bandit is built on, as wide as the logo: the letters of font S, with the room that is left between them."""
    f = ImageFont.truetype(os.path.join(fonts, 'Barlow-SemiBold.ttf'), size * S)
    high = round(-f.getbbox('H', anchor='ls')[1] / S)
    first, last = f.getbbox(words[0], anchor='ls')[0], f.getbbox(words[-1], anchor='ls')[2]
    room = wide * S + first - (sum(f.getlength(c) for c in words[:-1]) + last)
    im, x = Image.new('L', (wide * S, high * S)), -first
    for c in words:
        ImageDraw.Draw(im).text((x, high * S), c, 255, font=f, anchor='ls')
        x += f.getlength(c) + room / (len(words) - 1)
    return high, pack([round(q / 17) for q in im.resize((wide, high), Image.BOX).tobytes()])


def rows_of(v, n=24):
    return ',\n'.join('\t' + ', '.join('0x%02X' % b for b in v[i:i + n]) for i in range(0, len(v), n))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--fonts', default='/Library/Fonts')
    a = ap.parse_args()
    c = ['/* Generated by tools/mkisland.py. Do not edit: change the script and run it again.',
         ' * Letters: Barlow, Copyright 2017 The Barlow Project Authors (https://github.com/jpt/barlow), SIL Open Font',
         ' * License 1.1 (src/ui/island_font_OFL.txt). The logo: outlines of Archivo Black, the same license. Icons: our own.',
         ' * 4-bit coverage, two pixels a byte. */',
         '#include "ui/island_gfx.h"', '']
    total = 0
    for name, file, size, chars, tab in FONTS:
        n, first, last, asc, data, rows = font(name, os.path.join(a.fonts, file), size, chars, tab)
        total += len(data) + 7 * len(rows)
        c += ['static const uint8_t BITS_%s[] = {' % n, rows_of(data), '};',
              'static const IslGlyph_t GLYPHS_%s[] = {' % n]
        c += ['\t' + ', '.join('{ %d, %d, %d, %d, %d, %d }' % r for r in rows[i:i + 5]) + ',' for i in range(0, len(rows), 5)]
        c += ['};', 'const IslFont_t ISL_FONT_%s = { BITS_%s, GLYPHS_%s, %d, %d, %d, 0 };' % (n, n, n, first, last, asc)]
        if n in TIMES:
            c += ['const IslFont_t ISL_FONT_%sT = { BITS_%s, GLYPHS_%s, %d, %d, %d, %d };' % (n, n, n, first, last, asc, TIMES[n])]
        c += ['']
    drawn = dict(icons())
    ic = [(n, drawn[n]) for n in ICONS]
    c += ['const uint8_t ISL_ICONS[ISL_ICON_COUNT][ISL_ICON_BYTES] = {']
    for n, p in ic:
        c += ['\t[ISL_I_%s] = {' % n, rows_of(p.done()), '\t},']
        total += ICON * ICON // 2
    c += ['};', '', 'const uint8_t ISL_SMALLS[ISL_SMALL_COUNT][ISL_SMALL_BYTES] = {']
    for n, p in small_icons():
        c += ['\t[ISL_S_%s] = {' % n, rows_of(p.done(SMALL)), '\t},']
        total += SMALL * SMALL // 2
    c += ['};', '']
    parts, wide = logo()
    for n, (_, _, bits) in zip(('BAND', 'IT'), parts):
        c += ['const uint8_t ISL_LOGO_%s[] = {' % n, rows_of(bits), '};', '']
        total += len(bits)
    base_h, base = logo_base(a.fonts, wide)
    c += ['const uint8_t ISL_LOGO_BASE[] = {', rows_of(base), '};', '']
    total += len(base)
    h = ['/* Generated by tools/mkisland.py: the fonts and icons of the ISLAND screen style (ui/island.c). */',
         '#ifndef UI_ISLAND_GFX_H', '#define UI_ISLAND_GFX_H', '', '#include <stdint.h>', '',
         '/* a letter: where its pixels are, their box, the box from the pen and from the top of the capitals, the step */',
         'typedef struct { uint16_t at; uint8_t w, h; int8_t x, y; uint8_t adv; } IslGlyph_t;',
         'typedef struct { const uint8_t *bits; const IslGlyph_t *g; uint8_t first, last, cap, tab; } IslFont_t;   /* tab: every digit\'s step, 0: its own */', '']
    h += ['extern const IslFont_t ISL_FONT_%s;' % f for f in [f[0] for f in FONTS] + [n + 'T' for n in TIMES]]
    h += ['', '#define ISL_ICON %d' % ICON, '#define ISL_ICON_BYTES (ISL_ICON * ISL_ICON / 2)', 'enum {']
    h += ['\tISL_I_%s,' % n for n, _ in ic] + ['\tISL_ICON_COUNT', '};',
          'extern const uint8_t ISL_ICONS[ISL_ICON_COUNT][ISL_ICON_BYTES];', '',
          '#define ISL_SMALL %d' % SMALL, '#define ISL_SMALL_BYTES (ISL_SMALL * ISL_SMALL / 2)', 'enum {']
    h += ['\tISL_S_%s,' % n for n in SMALLS] + ['\tISL_SMALL_COUNT', '};',
          'extern const uint8_t ISL_SMALLS[ISL_SMALL_COUNT][ISL_SMALL_BYTES];', '',
          '/* the logo, BAND and IT: from its left edge, how wide each is */',
          '#define ISL_LOGO_W %d' % wide, '#define ISL_LOGO_H %d' % LOGO_H]
    for n, (x, w, _) in zip(('BAND', 'IT'), parts):
        h += ['#define ISL_LOGO_%s_X %d' % (n, x), '#define ISL_LOGO_%s_W %d' % (n, w), 'extern const uint8_t ISL_LOGO_%s[];' % n]
    h += ['/* and under it, as wide, what Bandit is built on */', '#define ISL_LOGO_BASE_H %d' % base_h, 'extern const uint8_t ISL_LOGO_BASE[];']
    h += ['', '#endif', '']
    open(os.path.join(ROOT, 'src/ui/island_gfx.c'), 'w').write('\n'.join(c))
    open(os.path.join(ROOT, 'src/ui/island_gfx.h'), 'w').write('\n'.join(h))
    print('island_gfx: about %d bytes' % total)


main()
