"""sRGB sheets for a first look without an HDR screen: python sheet.py DIR

    DIR/clips/sheet.png           each scene: today's film, film on PQ, and where that is brighter than graphics white
    DIR/clips/sheet-looks.png     each scene in film, vivid and soft on PQ
    DIR/clips/sheet-choices.png   the two questions of taste, a pair each
    DIR/clips/sheet-colours.png   a flame and coloured lamps as their light grows, today and on PQ, in each look

Pictures are dimmed by one curve, the same for every column, under which 1,000 nits is the sheet's white and graphics white
(203 nits) is code 188: what differs between two columns differs on the display, only less.
"""
import sys
from multiprocessing import Pool
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from clips import WAYS, Frame
from looks import LUMA, PEAK, WHITE_NITS, show, srgb

DIR = Path(sys.argv[1])
AT = {'street': 60, 'classroom': 10, 's4_gearbox': 60, 'diorama': 60}
CELL = (960, 540)


def down(y):
    m = np.maximum(y.max(-1, keepdims=True), 1e-9)
    return y * (1 + m / PEAK**2) / (1 + m)


def picture(y):
    return Image.fromarray((srgb(np.clip(y, 0, 1)) * 255 + .5).astype(np.uint8))


def over(y):
    """Grey where the picture is no brighter than graphics white; above it, by luminance: yellow to 400 nits, orange to 700, white beyond."""
    m = y @ LUMA * WHITE_NITS
    out = np.repeat((srgb(down(y) @ LUMA) * .45)[..., None], 3, -1)
    for low, c in ((203, (.95, .8, .1)), (400, (.95, .4, .05)), (700, (1, 1, 1))):
        out[m > low] = c
    return Image.fromarray((np.clip(out, 0, 1) * 255 + .5).astype(np.uint8))


def grid(rows, name, cell=CELL):
    font, bar = ImageFont.load_default(24), 40
    w, h = cell
    im = Image.new('RGB', (w * max(map(len, rows)), (h + bar) * len(rows)), (18, 18, 18))
    d = ImageDraw.Draw(im)
    for j, row in enumerate(rows):
        for i, (text, p) in enumerate(row):
            im.paste(p.resize(cell, Image.LANCZOS), (i * w, j * (h + bar) + bar))
            d.text((i * w + 12, j * (h + bar) + 7), text, (230, 230, 230), font=font)
    im.save(DIR / 'clips' / name)


def scene(s):
    f = Frame(s, AT[s])
    ways = ['today', 'film', 'vivid', 'soft'] + (['steady'] if s in ('diorama', 'classroom') else ['pale'] if s == 'street' else [])
    return s, {w: f.picture(w) for w in ways}


def black_body(kelvin):
    """Linear sRGB of a black body, with its light as it grows by temperature (CIE 1931 by the fits of Wyman et al. 2013)."""
    l = np.arange(380, 781, 5.)

    def bell(m, a, b):
        return np.exp(-.5 * ((l - m) * np.where(l < m, a, b)) ** 2)

    x = .362 * bell(442, .0624, .0374) + 1.056 * bell(599.8, .0264, .0323) - .065 * bell(501.1, .0490, .0382)
    y = .821 * bell(568.8, .0213, .0247) + .286 * bell(530.9, .0613, .0322)
    z = 1.217 * bell(437, .0845, .0278) + .681 * bell(459, .0385, .0725)
    light = l**-5. / np.expm1(1.4388e7 / (l * np.asarray(kelvin)[:, None]))
    m = np.array([[3.2406, -1.5372, -.4986], [-.9689, 1.8758, .0415], [.0557, -.2040, 1.0570]])
    return np.maximum(light @ np.stack([x, y, z], 1) @ m.T, 0)


def strips(n):
    """Growing light: -3 to +8 stops about a white surface; the flame from 1,150 to 3,000 kelvin by its own law."""
    stops = np.linspace(-3, 8, n)[:, None]
    flame = black_body(np.linspace(1150, 3000, n))
    out = [('flame, 1,150 to 3,000 K', flame * 1.2 / (flame @ LUMA)[n // 3])]
    for name, c in (('orange lamp', (1, .35, .03)), ('red sign', (1, .05, .06)), ('green signal', (.05, 1, .45)), ('blue sign', (.03, .12, 1)), ('white', (1, 1, 1))):
        c = np.array(c)
        out.append((name, 2.0**stops * c / (c @ LUMA)))
    return out


def colours():
    n, h, left = 780, 44, 250
    font, rows = ImageFont.load_default(20), strips(n)
    im = Image.new('RGB', (left + 3 * (n + 20), len(rows) * (2 * h + 14) + 50), (18, 18, 18))
    d = ImageDraw.Draw(im)
    for i, look in enumerate(('film', 'vivid', 'soft')):
        x = left + i * (n + 20)
        d.text((x, 10), f'{look}: today above, PQ below; light grows from left to right', (230, 230, 230), font=font)
        for j, (name, light) in enumerate(rows):
            y = 45 + j * (2 * h + 14)
            if i == 0:
                d.text((10, y + 30), name, (230, 230, 230), font=font)
            for q, peak in enumerate((1.0, PEAK)):
                im.paste(picture(down(np.repeat(show(look, light, peak)[None], h, 0))), (x, y + q * h))
    im.save(DIR / 'clips/sheet-colours.png')


if __name__ == '__main__':
    with Pool(4) as pool:
        made = dict(pool.map(scene, AT))

    def named(s, w):
        return WAYS[w][0], picture(down(made[s][w]))

    grid([[named(s, 'today'), named(s, 'film'), ('film on PQ: yellow over 203 nits, orange over 400, white over 700', over(made[s]['film']))] for s in AT], 'sheet.png')
    grid([[named(s, w) for w in ('film', 'vivid', 'soft')] for s in AT], 'sheet-looks.png')
    grid([[named('diorama', 'film'), named('diorama', 'steady')], [named('classroom', 'film'), named('classroom', 'steady')], [named('street', 'film'), named('street', 'pale')]], 'sheet-choices.png')
    colours()
    for s, p in made.items():
        for w, y in p.items():
            m = y @ LUMA * WHITE_NITS
            print(f'{s:11} {w:7} mean {(y @ LUMA).mean() * WHITE_NITS:5.0f} nits; over 203 in {(m > 203.5).mean() * 100:5.1f}% of the picture, over 400 {(m > 400).mean() * 100:5.2f}%, over 700 {(m > 700).mean() * 100:5.2f}%')
