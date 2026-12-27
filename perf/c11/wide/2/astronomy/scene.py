"""Eight seconds from "Could Solar Storms Destroy Civilization?": Europe at night from orbit. At the edge of the world the sun flares; the
aurora comes over the pole and down across the continent, and under it the lights of the towns go out, district by district, Rome last.
"""

import numpy as np

import palladion as P
from palladion import expr as X

import europe

R, SHADERS = 10, "storm.slang"
BOX = 120                       # the air's box, far larger than the Earth: with the shutter open its light smears when the camera comes near a side of it


def over(lat, lon, r=1.):
    """The point above a place, `r` radii of the Earth from its middle."""
    a, b = lat*P.DEGREES, lon*P.DEGREES
    return (r*X.cos(a)*X.cos(b), r*X.cos(a)*X.sin(b), r*X.sin(a))


def times(k, p):
    return tuple(k*c for c in p)


def eye(t):
    """Where the camera is: latitude, longitude, radii from the Earth's middle. It comes nearer all through the shot."""
    return 20.6 + .55*t, 7 + .8*t, 1.57 - .0315*t


AIM = lambda t: (53.4 - .62*t, 12.6 + .1*t)


def at_edge(t, aside, above):
    """The direction, seen from the camera at `t`, that lies `aside` degrees right of its aim and `above` degrees over the edge of the world."""
    def unit(p):
        p = np.array([float(c) for c in p])
        return p/np.linalg.norm(p)
    here = np.array([float(c) for c in over(*eye(t))])
    out, to = unit(here), unit(np.array([float(c) for c in over(*AIM(t))]) - here)
    level = unit(to - out*(to@out))
    side = np.cross(level, out)
    level = level*np.cos(np.radians(aside)) + side*np.sin(np.radians(aside))
    down = np.arccos(1/np.linalg.norm(here)) - np.radians(above)
    return level*np.cos(down) - out*np.sin(down)


def build():
    # THE SHOT: a quiet night; at .9 s the sun flares and sinks; the storm comes down over Europe; the last light goes out at 7.3 s.
    t = X.time()
    flare = P.stops({.45: 0, .95: 5, 1.5: 2, 2.8: .2})
    wave, burst = P.stops({.8: .01, 1.3: .17, 2: .48, 3: 1}), P.stops({.85: 0, 1.15: .16, 1.6: .09, 2.6: 0})   # what it throws out, and how that thins
    power = P.stops({1.1: .05, 2.6: .7, 5: 1})                                      # how violent the aurora is
    gain = P.stops({0: .30, 1.1: .32, 1.9: 1, 3: 1})                                # and how bright
    south = P.stops({0: 67, 1.2: 66.5, 2.4: 60, 3.6: 53, 5: 46.5, 6.6: 41.5, 9: 38})  # the magnetic latitude it has come down to
    fails = ((66, 2.3), (58, 2.95), (53, 3.55), (49, 4.15), (46, 4.7), (43.5, 5.2), (41.5, 5.6), (39.5, 6), (37, 6.3), (33, 6.6))
    holds_out = ((2.2, 41.4, 35, 6.1), (-3.7, 40.4, 40, 6.3), (29, 41, 40, 6.2), (15.1, 37.5, 28, 6.75), (23.7, 38, 35, 6.6), (10.2, 36.8, 30, 6.95),
                 (14.3, 40.9, 36, 7.05), (12.5, 41.9, 75, 7.4))                     # the last of them Naples, and Rome

    s = P.Scene(fps=60, background="#000000", light=None)
    lean, lon = P.stops({-1: -.05, 9: .035}), eye(t)[1]*P.DEGREES                    # the horizon tips slowly over: up is a little east of up
    up = tuple(a + lean*b for a, b in zip(over(*eye(t)[:2]), (-X.sin(lon), X.cos(lon), 0)))
    ahead = tuple(b - a for a, b in zip(over(*eye(t)), over(*AIM(t))))
    side = tuple(ahead[(k + 1) % 3]*up[(k + 2) % 3] - ahead[(k + 2) % 3]*up[(k + 1) % 3] for k in range(3))
    s.camera.set(at=times(R, over(*eye(t))), look_at=times(R, over(*AIM(t))), up=up, fov=29*P.DEGREES)

    # THE MAKING
    smooth = P.ShaderSampler()
    inner, outer = (a[..., None].astype("float32") for a in europe.lights())
    half, quarter = europe.halved(inner), europe.halved(europe.halved(inner))
    sheets = dict(light0=inner, light1=half, light2=quarter, far0=outer, far1=europe.halved(outer), land=europe.lands()[..., None],
                  high=europe.heights()[..., None], fails=europe.grid_fails(fails, holds_out)[..., None])

    storm = dict(t=t, south=south, power=power, lot=1)
    curtains = P.ShaderTexture(SHADERS, "Curtains", size=(6144, 3840), **storm)
    wider = P.ShaderTexture(SHADERS, "Wider", size=(1536, 960), fine=curtains, smooth=smooth)
    glow = P.ShaderTexture(SHADERS, "Wider", size=(256, 160), fine=wider, smooth=smooth)

    mirror = np.array([float(c) for c in over(39.6, 11.5)])                          # the moon stands where the sea here mirrors it
    seen = mirror - np.array([float(c) for c in over(*eye(6.5))])
    seen /= np.linalg.norm(seen)
    moon = seen - 2*(seen@mirror)*mirror

    earth = P.Sphere(radius=R, material=P.ShaderMaterial(
        SHADERS, "Night", **{k: a.astype("float16") for k, a in sheets.items()}, glow=glow, smooth=smooth,
        moon=tuple(moon), eye=over(*eye(t)), lamps=2.2, shine=1, **storm))
    sky = P.ShaderVolume(SHADERS, "Sky", size=BOX, fine=curtains, wider=wider, smooth=smooth, sun=tuple(at_edge(1, 9, .25)), dawn=P.stops({2: 1.6, 4: .7, 7: .35}), flare=flare,
                         disc=30, green=80*gain, red=26, violet=70, stars=1, ahead=ahead, side=side, wave=wave, burst=burst, tick=60*t).scale(R)
    s.add(earth, sky)
    s.camera.set(bloom=1, vignette=.8, grain=.6)
    s.wait(8)
    return s


if __name__ == "__main__":
    P.run(build())
