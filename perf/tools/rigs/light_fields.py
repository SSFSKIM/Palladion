"""The boy's portrait under one lamp at four painted places, its light mixed for every place between them (palladion.rig.light).

    light_fields.py FOLDER          reads lampA, lampM, lampB, lampC and model .rgb there (1536 x 864, 8 bits), writes
                                    lights.npz: a part's box, numbers, their ends, and its two tones at each place
    light_fields.py FOLDER --film   also film.rgb: the lamp going over the four places and back, 560 x 600, 24 a second

The figure, its lines and its eyes come from the paintings; the light comes from the fields alone."""
import pathlib
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from scipy import ndimage as nd

from palladion.rig import light as L

F = pathlib.Path(sys.argv[1])
H, W, PLACES = 864, 1536, "AMBC"
BOX = (0, 0, W / 100, H / 100)
SKIN, TUNIC, HAIR, INK, GREEN, WHITE = range(6)
TONES = {SKIN: ["e08c4c", "a85a2c", "fcc890"], TUNIC: ["e86038", "a83c1c"], HAIR: ["6a341a", "fcc896"], INK: ["341202"], GREEN: ["00c04e"], WHITE: ["f4e8d8"]}
#: Between dark and light, by a part's brightness in all four paintings.
CUTS = {SKIN: .44, TUNIC: .30, HAIR: .18}
#: How wide the light's border is, in the drawing's units, by place: soft on the cheek and the neck, sharp at nose and lids.
WIDTHS = {(6.7, 3.44): .24, (7.0, 2.44): .2, (7.4, 1.44): .14, (8.85, 3.69): .015, (9.2, 4.04): .015, (8, 5.04): .03, (6, 6.64): .02, (10, .64): .02}


def rgb(name):
    return np.fromfile(F / f"{name}.rgb", np.uint8).reshape(H, W, 3) / 255


def tone(s):
    return np.array([int(s[i:i + 2], 16) / 255 for i in (0, 2, 4)])


def parts():
    """Which part each pixel of the drawing belongs to."""
    model = rgb("model")
    kinds, colours = zip(*[(k, tone(c)) for k, cs in TONES.items() for c in cs])
    part = np.array(kinds)[np.array([np.linalg.norm(model - c, axis=2) for c in colours]).argmin(0)]
    y, x = np.mgrid[:H, :W]
    locks = nd.uniform_filter((part == HAIR).astype(float), 9) > .6  # the light on the locks has the skin's tone
    part[(part == SKIN) & (locks | (x <= 540) | (y <= 300))] = HAIR
    return part


def near(label, known):
    return label[tuple(nd.distance_transform_edt(~known, return_distances=False, return_indices=True))]


def lights(part, paintings):
    """For each part its `Lights`, and its light and shade tone at each place of the lamp."""
    soft, made = L.widths(WIDTHS, BOX, (H, W)), {}
    for k, cut in CUTS.items():
        own, shares, tones = nd.binary_erosion(part == k), [], []
        inner = nd.binary_erosion(own)
        for p in paintings:
            bright = p @ [.3, .59, .11]
            tones.append([np.median(p[inner & at], 0) for at in (bright > cut, bright <= cut)])
            share, shown = L.lit(p, *tones[-1], loose=.25)
            shares.append(near(share, shown & own))  # a highlight or a stray line in one painting only
        made[k] = L.lights(shares, BOX, own=own, softness=soft), np.array(tones)
    return made


def weights(u):
    """Of the four places at u, 0 to 3: a Catmull-Rom spline through them, so the light doesn't stop at a painting."""
    i = min(int(u), 2)
    v = u - i
    near = np.array([-v + 2 * v * v - v ** 3, 2 - 5 * v * v + 3 * v ** 3, v + 4 * v * v - 3 * v ** 3, -v * v + v ** 3]) / 2
    out = np.zeros(6)
    out[i:i + 4] = near
    out[1] += 2 * out[0]; out[2] -= out[0]; out[4] += 2 * out[5]; out[3] -= out[5]  # past an end the way goes straight on
    return out[1:5]


def setup():
    global PART, PAINTINGS, MADE, DRAWN, INSIDE
    PART, PAINTINGS = parts(), [rgb("lamp" + n) for n in PLACES]
    INSIDE = nd.binary_fill_holes(nd.binary_opening(PART != GREEN))
    DRAWN = near(PART, np.isin(PART, list(CUTS)))
    MADE = lights(PART, PAINTINGS)


def picture(w, rows=slice(230, 830), columns=slice(520, 1080)):
    ys, xs = np.mgrid[rows, columns]
    out = np.zeros(ys.shape + (3,)) + tone("0f0c12")
    for k, (light, tones) in MADE.items():
        m = (INSIDE & (DRAWN == k))[rows, columns]
        share = L.step(light.depth((xs[m] + .5) / 100, (H - ys[m] - .5) / 100, w))
        lit, shade = np.tensordot(w, tones, 1)
        out[m] = shade + share[:, None] * (lit - shade)
    eye = ((PART == WHITE) & INSIDE)[rows, columns]
    out[eye] = sum(a * p[rows, columns][eye] for a, p in zip(w, PAINTINGS))
    out[((PART == INK) & INSIDE)[rows, columns]] = tone("1a0a06")
    return (np.clip(out, 0, 1) * 255).round().astype(np.uint8)


if __name__ == "__main__":
    setup()
    kept = {}
    for k, (light, tones) in MADE.items():
        numbers, ends, most = light.numbers()
        kept |= {f"box{k}": light.box, f"numbers{k}": numbers, f"ends{k}": ends, f"softest{k}": most, f"tones{k}": tones}
    np.savez_compressed(F / "lights.npz", **kept)
    if "--film" in sys.argv:
        u = np.concatenate([np.zeros(12), np.linspace(0, 1, 97), np.ones(12)])
        u = 3 * u * u * (3 - 2 * u)
        with ProcessPoolExecutor(24, initializer=setup) as pool, open(F / "film.rgb", "wb") as f:
            for im in pool.map(picture, map(weights, u)):
                f.write(im.tobytes())
