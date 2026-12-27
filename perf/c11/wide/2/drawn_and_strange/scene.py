"""Eight seconds with Tuffet, a meadow beast, who wanted to smell one flower.

A seed gets into his nose. He holds it back once; then the whole meadow leans in with his breath, and he sneezes every
dandelion clock of the field empty. When it is quiet again one last seed comes down, slowly, to his nose."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402
import palladion as P  # noqa: E402
from palladion import expr as X  # noqa: E402
import meadow as M  # noqa: E402
from bird import pip  # noqa: E402
import tuffet as beasts  # noqa: E402

D, T = P.DEGREES, X.time()
SNEEZE = 3.60
TURN, HIGH = -42 * D, 1.40                                   # which way he lies, and how high the middle of his head is
C, S = np.cos(TURN), np.sin(TURN)


def there(x, y, z=0.0):
    """From his own frame (he looks along -y) to the scene."""
    return np.array([C * x - S * y, S * x + C * y, z + HIGH], dtype=object if any(hasattr(q, "op") for q in (x, y, z)) else float)


def ring(amount, decay, turns, since=SNEEZE):
    age = X.maximum(T - since, 0)
    return amount * X.exp(-decay * age) * X.sin(turns * age)


def build(quick=1.0, without=()):
    rng = np.random.default_rng(5)
    s = P.Scene(fps=60, look="vivid", sky=P.ClearSky(elevation=38 * D, from_camera=232 * D, haze=1.3, clouds=.16, seed=8))
    view, sun = s.camera, s.sky.suns[0]

    # ---- THE ACTING, in seconds ------------------------------------------------------------------------------------------
    nod = P.stops({-.4: -.02, .30: -.13, .50: -.06, .72: -.14, 1.05: -.06, 1.75: -.03, 2.02: .05, 2.30: .25, 2.58: .05, 2.80: .10,
                   3.36: .50, 3.50: .54, 3.62: -.17, 3.86: -.10, 4.35: -.20, 5.10: .04, 5.9: .10, 6.6: .03, 7.35: -.04, 8.3: -.02}) + ring(.05, 3, 19)
    ahead = P.stops({-.4: 0, .30: .12, .50: .06, .72: .13, 1.1: .02, 2.0: 0, 2.30: -.14, 2.58: -.02, 3.36: -.34, 3.50: -.38, 3.62: .50, 3.95: .26, 5.1: 0})
    yaw = P.stops({1.2: 0, 2.3: .06, 2.6: 0, 4.6: 0, 5.4: .16, 6.2: .10, 6.9: 0})
    tilt = P.stops({1.3: 0, 2.3: -.08, 2.6: .05, 3.4: -.10, 3.62: .05, 5.0: -.07, 6.4: -.05, 7.2: .06, 8.2: .08})
    jaw = P.stops({1.95: 0, 2.30: .22, 2.55: .04, 2.80: .08, 3.36: .56, 3.52: .62, 3.59: .34, 3.66: .66, 3.92: .42, 4.4: .10, 4.7: .05, 5.5: .10, 6.6: .03, 7.05: .06, 7.5: .20, 8.2: .24})
    flare = P.stops({-.3: .1, .16: 1, .34: 0, .56: 1, .78: 0, 1.7: 0, 2.25: .9, 2.6: .2, 3.4: 1.4, 3.62: -.2, 4.2: .1, 7.3: .1, 7.6: .9, 7.8: .2, 8.0: 1})
    itch = X.sin(2 * P.PI * 7.5 * T) * P.stops({1.62: 0, 1.75: 1, 2.05: .5, 2.5: .3, 2.62: 1, 2.95: .6, 3.4: .2, 3.6: 0, 7.30: 0, 7.5: .9, 8.0: 1})
    cross = P.stops({1.05: .20, 1.65: .62, 2.0: .64, 2.35: .3, 2.62: .55, 3.2: .3, 5.1: .02, 6.55: .05, 7.15: .60})
    down = P.stops({.9: .16, 1.25: -.06, 1.65: .20, 2.3: -.2, 2.62: .16, 4.8: 0, 5.35: -.42, 6.2: -.38, 6.6: -.22, 7.15: .16})
    side = P.stops({1.0: 0, 4.9: 0, 5.35: .22, 5.75: .24, 6.0: -.18, 6.4: -.10, 7.0: 0})
    shut = P.stops({-.2: .46, .3: .56, .8: .50, 1.12: .05, 1.7: .0, 2.02: .1, 2.28: .62, 2.55: .05, 2.85: .25, 3.25: 1, 4.42: 1, 4.62: .15, 4.74: 1, 4.86: .10, 5.0: .9, 5.16: .0,
                    6.18: 0, 6.26: 1, 6.36: .06, 7.05: 0, 7.4: -.10})
    under = P.stops({-.2: .3, 1.1: .1, 2.3: .35, 2.55: .1, 3.25: 1, 4.42: 1, 4.7: .2, 5.5: .15, 5.95: .40, 6.6: .30, 7.1: 0})
    brow = P.stops({-.2: .35, 1.05: .3, 1.6: .85, 2.3: 1.0, 2.6: .3, 3.3: 1.1, 3.50: 1.2, 3.62: -.5, 4.4: -.3, 5.2: 1.0, 6.4: .7, 7.2: .9, 7.55: 1.35})
    ears = P.stops({0: .1, 1.6: .1, 2.3: .5, 2.6: .1, 3.4: .95, 3.52: 1.0, 3.66: -1.3, 4.0: -.7, 4.6: -.9, 5.2: .15, 6.8: .1, 7.3: .5}) + ring(.35, 2.6, 17)
    puff = P.stops({2.2: 0, 2.4: .05, 2.6: 0, 3.0: .02, 3.45: .17, 3.55: .18, 3.63: -.05, 3.9: 0})
    lean = P.stops({2.2: 0, 3.5: -.22, 3.62: .6, 3.8: .0}) + ring(-.42, 3.0, 15, SNEEZE + .1) + .03 * X.sin(2.1 * T)
    swell = 1 + P.stops({1.9: 0, 2.3: .02, 2.6: .005, 3.45: .055, 3.64: -.03, 3.95: .012, 4.4: 0}) + .006 * X.sin(1.9 * T)
    gaze = [(q * cross + side, down) for q in (-1, 1)]

    # ---- THE CAMERA: close; the sneeze throws it back over the meadow; then it comes to him again ------------------------
    far = P.stops({-1: 5.05, 2.4: 4.75, 3.55: 4.45, 4.75: 11.2, 5.5: 11.0, 8.6: 5.0}, ratio=True)
    shake = [ring(a, 5, w, SNEEZE + .02) for a, w in ((.05, 47), (.07, 39))]
    view.set(look_at=P.stops({-1: (-.95, -.6, 1.60), 3.55: (-.82, -.45, 1.70), 4.8: (-.5, 1.6, 1.75), 5.5: (-.5, 1.6, 1.8), 8.6: (-.62, -.35, 1.58)}) + np.array([shake[0], 0, shake[1]], dtype=object),
             distance=far, azimuth=P.stops({-1: -93, 3.55: -91, 5.0: -84, 8.6: -90}) * D, elevation=P.stops({-1: 1.5, 3.55: .5, 4.9: 8.5, 8.6: 2.5}) * D, fov=36 * D)
    view.set(exposure=.34, bloom=1.2, saturation=.93)
    eye = (-.9, -5.0)

    key = P.Lamp((-5.5, -7.5, 5.5), size=(4, 4), aim=(-.6, -.6, 1.4), illuminance=3.4, color="#ffeed6")
    lamps = (sun, key)

    # ---- him, and the one on his head ------------------------------------------------------------------------------------
    seen_from = np.array([(-1.1, -5.7, 1.7), (.7, -9.4, 3.4), (-.6, -5.6, 1.9)]) - [0, 0, HIGH]
    beasts.EYES[:] = [(C * x + S * y, -S * x + C * y, z) for x, y, z in seen_from]
    head, body = beasts.tuffet(lamps, nod=nod, yaw=yaw, tilt=tilt, ahead=ahead, jaw=jaw, wiggle=itch, flare=flare, gaze=gaze, lids=(shut, shut), low=(under, under),
                        brows=(brow, brow), ears=(ears, ears), puff=puff, lean=lean, quick=quick)
    hop = P.stops({3.56: 0, 3.95: 1.15, 4.5: 1.35, 5.3: 1.0, 6.0: 0})
    aside = P.stops({3.56: 0, 4.0: .55, 4.8: .75, 5.5: .35, 6.0: 0})
    bird = pip(rng, lamps, flap=P.stops({3.50: 0, 3.60: 1, 5.95: 1, 6.10: 0}), look=P.stops({.4: .5, .7: .5, .95: -.35, 1.6: -.35, 1.85: 0, 6.2: 0, 6.45: -.4, 7.2: -.1}),
               nod=P.stops({.9: 0, 1.8: .30, 2.3: -.1, 2.6: .25, 3.2: .1, 3.5: .4, 3.7: -.2, 6.1: .1, 6.9: .1, 7.2: .38}), duck=P.stops({2.0: 0, 2.3: .6, 2.6: .2, 3.4: 1.2, 3.55: 1.4, 3.65: 0, 5.98: 0, 6.08: 1, 6.3: 0, 7.5: 0, 7.8: 1}))
    bird.scale(1.5, about_point=P.ORIGIN).shift((aside + .02, .10 + .35 * aside, 1.20 + hop))
    neck = (0, .75, -.15)
    rider = P.Group(bird).rotate(nod * P.stops({3.5: 1, 3.6: 0, 5.6: 0, 6.0: 1}), axis=P.LEFT, about_point=neck).shift((0, -ahead * P.stops({3.5: 1, 3.6: 0, 5.6: 0, 6.0: 1}), 0))
    body.scale(swell, about_point=(0, 2.4, -HIGH))
    beast = P.Group(head, body, rider).rotate(TURN, about_point=P.ORIGIN).shift((0, 0, HIGH))

    # ---- the meadow ------------------------------------------------------------------------------------------------------
    def keep_off(x, y, more=0.0):
        u, v = C * x + S * y, -S * x + C * y
        return (((u / (1.95 + more)) ** 2 + ((v - 2.6) / (2.7 + more)) ** 2) < 1) | ((np.abs(np.abs(u) - 1.02) < .42 + more) & (v > -.72 - more) & (v < 1.5))

    def clear(x, y, more=0.0):
        """Nothing that flies starts between him and the lens, or it would cross his face."""
        return keep_off(x, y, more) | ((x > -1.75 + .10 * (y + 6)) & (y < 1.2))

    mouth = there(0, -1.2, 0).astype(float)
    air = M.Air(mouth, SNEEZE, draw=P.stops({2.0: 0, 2.3: .35, 2.6: .05, 2.95: .2, 3.45: 1, 3.58: 1, 3.64: 0}))
    clock0, foot = there(-.02, -2.08, -.02).astype(float), there(.10, -2.25, -HIGH).astype(float)
    way = there(0, -1, -HIGH).astype(float)

    def clock_at(t):
        pull = P.stops({0: 0, .3: .05, .5: 0, .72: .06, 1.0: 0, 2.05: 0, 2.3: .10, 2.6: .01, 3.45: .27, 3.62: .27, 3.74: -1.05, 4.05: -.35, 4.35: -.75, 4.8: -.5, 5.6: -.58}, time=t)
        sway = .018 * X.sin(1.7 * t)
        return tuple(clock0[k] - way[k] * pull + (sway if k == 0 else 0) - (.34 * pull * pull if k == 2 else 0) for k in range(3))

    # The seed that begins it, and the one that ends it: both told in his head's own frame, so that they stay on his nose.
    def with_head(thing):
        thing.rotate(tilt, axis=P.UP, about_point=neck).rotate(nod, axis=P.LEFT, about_point=neck).rotate(yaw, axis=P.OUT, about_point=neck)
        return thing.shift((0, -ahead, 0)).rotate(TURN, about_point=P.ORIGIN).shift((0, 0, HIGH))

    tip = (.05 + .02 * itch, -1.40, .215)
    mesh = M.seed_mesh(30, .0050)
    first, last = (M.down(mesh, lamps, q).scale(.31, about_point=P.ORIGIN) for q in (1.7, 2.6))
    go = P.stops({.86: 0, 1.62: 1})
    out = P.stops({3.58: 0, 3.75: 1.8, 4.2: 5})
    came = [(.02, -1.98, .10)[k] * (1 - go) + tip[k] * go + (0, -.12, .34)[k] * 4 * go * (1 - go) + (0, -1, -.1)[k] * out for k in range(3)]
    first = with_head(first.rotate(P.stops({.86: -1.0, 1.3: .35, 1.62: -.12}) + .10 * itch, axis=P.UP, about_point=P.ORIGIN).rotate(.42 * go, axis=P.RIGHT, about_point=P.ORIGIN).shift(tuple(came)))
    left = 1 - P.stops({4.9: 0, 7.30: 1})
    comes = [tip[0] + left * (-.30 + .42 * X.sin(2.3 * T)), tip[1] - .9 * left, tip[2] + 2.4 * left]
    last = with_head(last.rotate(.42 * left * X.cos(2.3 * T) + .10 * itch, axis=P.UP, about_point=P.ORIGIN).rotate(.42 * (1 - left), axis=P.RIGHT, about_point=P.ORIGIN).shift(tuple(comes)))

    hero = M.hero_clock(rng, lamps, foot, clock_at, mouth, SNEEZE, None, 1.62, .86)
    parts = dict(ground=lambda: M.ground(), grass=lambda: M.grass(rng, lamps, air, keep_off, eye), flowers=lambda: M.flowers(rng, lamps, air, keep_off, eye),
                 trees=lambda: M.trees(rng, lamps), clocks=lambda: M.clocks(rng, lamps, air, clear, eye, clock0), hero=lambda: hero, first=lambda: first, last=lambda: last,
                 beast=lambda: beast, key=lambda: key, haze=lambda: P.Haze(half_at=120, floor=0, height=9))
    s.add(*(make() for name, make in parts.items() if name not in without))
    s.wait(8)
    return s


if __name__ == "__main__":
    P.run(build())
