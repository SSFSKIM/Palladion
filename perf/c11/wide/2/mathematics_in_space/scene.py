"""Eight seconds of "Unfolding The Dragon": a dragon curve of light, one strip with 4,095 creases, lifts off the floor and unfolds
as it rises, until it is a straight line. What it passed through stays behind it as a sheet, and then the light runs back down.
"""

import math
import numpy as np
import palladion as P
from palladion import expr as X
from dragon import Dragon

FPS, LONG = 60, 8
AIR, STONE, VERMILION, OCHRE, GOLD, FIRE = "#0c1424", "#333c4f", "#c02a18", "#b8802a", "#f2b250", "#ffb45a"
LEAVES, STRAIGHT = .1, 6.1                      # the strip leaves the floor, and has no fold left


def rise(d, t):
    """How high the strip is at `t` seconds: about as many folds open in each second, however large they are."""
    x = np.clip((np.asarray(t, float) - LEAVES)/(STRAIGHT - LEAVES), 0, 1)
    s, e = .1, .5                              # a soft start, a long soft end: the last folds are the largest
    v = 1/(1 - s/2 - e/2)
    opened = np.where(x < s, v*x*x/(2*s), np.where(x < 1 - e, v*(x - s/2), 1 - v*(1 - x)**2/(2*e)))
    k = np.linspace(0, d.folds, 4000)
    thick = np.exp(np.interp(k, np.arange(d.folds) + .5, np.log(d.thick)))
    depth = np.r_[0, np.cumsum((thick[1:] + thick[:-1])/2)]
    return np.interp(d.folds*(1 - opened), k, d.high*(1 - depth/depth[-1]))


def build():
    d = Dragon()
    s = P.Scene(fps=FPS, background=AIR)
    t = X.time()
    times = np.arange(LONG*FPS + 1)/FPS
    heights = rise(d, times)
    now = X.sampled(X.SampledTable(0, LONG, heights), X.clip(t, 0, LONG))

    day = P.stops({.8: .03, 2.8: .35, 5.8: 1})      # the lamps come up as the strip rises

    # What the strip leaves behind it, cut off where the strip is.
    unit = 5.4/63
    ring = unit*(2**P.stops({6.1: 6, 7.4: 0}) - 1)
    ringHeat = P.stops({6.05: 0, 6.3: 3, 6.7: 6, 7.3: 7, 8.4: 4.5})
    p, f, n, u = d.sheet()
    skin = P.ShaderMaterial("look.slang", "Skin", outer=OCHRE, inner=VERMILION, gold=GOLD, fire=FIRE, front=now, unit=unit, lines=5, ink=.85,
                            heat=P.stops({0: 0, 1: 4, 3.6: 3.2, 5: 1, 6.2: 0}), ring=ring, gild=.24*day, ringHeat=ringHeat)
    sheet = P.Mesh(p, f, normals=n, uvs=u[:, :2], material=skin, color=VERMILION, double_sided=True)
    sheet.cut_by(P.HalfSpace(P.OUT, at=(0, 0, now)))

    # The strip itself: as many short bars as it has panels, which come to lie in one line. A light runs along it once.
    at = np.stack([d.line(z) for z in heights])
    mid, way = (at[:, 1:] + at[:, :-1])/2, at[:, 1:] - at[:, :-1]
    long = np.linalg.norm(way, axis=2)[:, 0]
    turn = np.unwrap(np.arctan2(way[..., 1], way[..., 0]), axis=0)
    place = np.concatenate([mid, np.broadcast_to(heights[:, None, None], (*mid.shape[:2], 1))], 2)
    thick = np.interp(np.log(heights + .1), np.log([.1, d.high + .1]), [.024, .038])
    size = np.broadcast_to(np.stack([long + .8*thick, .8*thick, 1.4*thick], 1)[:, None], (*mid.shape[:2], 3))
    share = (np.arange(mid.shape[1]) + .5)/mid.shape[1]
    burn = P.stops({0: 9, 2: 6, 3.4: 4, 5.5: 4, 6.1: 14, 7: 5})
    rows = P.Rows.from_samples(FPS, dict(place=place, turn=turn, size=size), share=share,
                               shine=lambda r: 1 + 5*X.exp(-((r.share - .85*t + .12)/.045)**2))
    strip = P.Copies(lambda r: P.Box(1, 1, 1, color=P.BLACK, emission="#ff8c2e", emission_strength=burn*r.shine), rows)

    # The light: a warm lamp from the left does the work, a cool one behind on the right; a fire under the belly comes up at the end.
    floor = P.Box(400, 400, .2, color=STONE, roughness=.2).move_to((0, 0, -.1))
    heart = (-.8, 1.4, 1.8)
    key = P.Lamp((19, -3, 11), size=(7, 7), aim=heart, color="#ffd9b0", specular=0)
    shine = P.Lamp((19, -3, 11), size=(7, 7), aim=heart, color="#ffe2c0", diffuse=0, exclude=floor)
    rim = P.Lamp((-19, -8, 8), size=(8, 10), aim=heart, color="#7f9dff", specular=.3, exclude=floor)
    fill = P.Lamp((-4, 24, 9), size=(14, 10), aim=heart, color="#c9b4ff", specular=.3, exclude=floor)
    fire = P.Lamp((-.6, 1.6, .1), size=(9, 4.5), aim=(-.6, 1.6, 9), color="#ff6a1e", casts_shadows=False, exclude=floor)
    key.strength, shine.strength, rim.strength, fill.strength = day, day, .35*day, .3*day
    fire.strength = P.stops({6.6: 0, 7.5: .5})
    s.add(floor, sheet, strip, key, shine, rim, fill, fire)

    # The camera: from overhead, where the dragon is a drawing, down and round to where it is a thing.
    far = P.stops({-1: 29.5, 1.4: 25.5, 3.1: 20.5, 5.8: 31, 9: 27}, ratio=True)
    s.camera.set(look_at=(P.stops({2: -.8, 6: 0}), P.stops({0: 1.6, 1.6: 1.85, 6: .75}), P.stops({0: 0, 3.5: .8, 6.2: 1.9})),
                 distance=.2/math.tan(20*P.DEGREES)*far, fov=40*P.DEGREES, azimuth=P.stops({-1: 101, 9: 46})*P.DEGREES,
                 elevation=P.stops({-.5: 85, 5.5: 38, 9: 32})*P.DEGREES, bloom=2)
    s.wait(LONG)
    return s


if __name__ == "__main__":
    P.run(build())
