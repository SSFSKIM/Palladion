"""Eight seconds from "What's inside the Statue of Liberty?": at nightfall a light goes on in her, and her copper opens like the
doors of a shrine. Green outside and brown within, it hangs in sheets on an iron tower, and in the tower people climb a stair.

Nothing here is a model from elsewhere: `sculpt/` carves the statue by formulas and bolts the iron together, once, into
`sculpt/statue.npz`. Lengths are metres, she stands on z = 0 and looks along -y.
"""
import math
from pathlib import Path
import subprocess
import sys

import numpy as np
import palladion as P
from palladion import expr as X

HERE = Path(__file__).resolve().parent
KEPT = HERE/"sculpt"/"statue.npz"
if not KEPT.exists():
    subprocess.run([sys.executable, str(HERE/"sculpt"/"build.py")], check=True)
S = np.load(KEPT)
D = math.pi/180
FPS = 60
SEA = -47.                                               # the water, below her feet
FACING = float(S["camera"])                              # the side of her that the film looks at, degrees round from straight ahead
FIRE = "#ffb04a"
rng = np.random.default_rng(12)


# ---- what was carved

def kept(name):
    a = S[name]
    if a.dtype != np.uint16:
        return a
    lo, hi = S[name + "_range"]
    return lo + a*((hi - lo)/65535)


def mesh(name, **look):
    return P.Mesh(kept(name + "_v"), kept(name + "_f"), **look)


def carved(name, material):
    c = kept(name + "_c")
    return P.Mesh(kept(name + "_v"), kept(name + "_f"), normals=kept(name + "_n"), uvs=kept(name + "_u"),
                  vertex_colors=np.clip(np.c_[c, 0*c[:, :1]], 0, 1), material=material)


def copper(metal, rough):
    row, first, wide, _ = S["seams"]
    rows = np.zeros((16, 4)); rows[:, 0] = S["shift"]
    return P.ShaderMaterial("copper.slang", "Copper", rows=rows, row=row, first=first, wide=wide, pale="#b4d6bd", green="#6fa58c",
                            deep="#24443a", stain="#3c5a48", brown="#c98a5c", umber="#8a5634", bright="#f0b074", worn=.7, within=(metal, rough))


# ---- the sheets that come off

def ease(t):
    t = np.clip(t, 0, 1)
    return t*t*t*(t*(6*t - 15) + 10)


def opened(material, begin):
    """Each sheet lifts off its bars and swings out about the edge of the opening, the middle ones first and row after row, until
    the front of the robe hangs as two open leaves, left and right, its folds seen from within."""
    sizes, about = S["sheets_sizes"], S["sheets_about"]
    v0, f0 = np.r_[0, np.cumsum(sizes[:, 0])], np.r_[0, np.cumsum(sizes[:, 1])]
    v, f, n, c, u = (kept("sheets_" + k) for k in "vfncu")
    c = np.clip(np.c_[c, 0*c[:, :1]], 0, 1)
    things = [P.Mesh(v[a:b], f[i:j], normals=n[a:b], uvs=u[a:b], vertex_colors=c[a:b], material=material)
              for a, b, i, j in zip(v0, v0[1:], f0, f0[1:])]
    x, y, z, phi, _, row = about.T
    many = len(x)
    lot = rng.uniform(-1, 1, (many, 6))
    away = phi - FACING + 6                              # degrees from the middle of the opening
    side = np.where(away >= 0, 1, -1)
    right, near = np.array((math.cos(FACING*D), math.sin(FACING*D))), np.array((math.sin(FACING*D), -math.cos(FACING*D)))
    p = np.stack([x*right[0] + y*right[1], x*near[0] + y*near[1]], -1)             # as the camera sees her: to the right, towards us
    out = p/np.linalg.norm(p, axis=1, keepdims=True)
    hinge = np.stack([4.75*side, 0*x + 1.5], -1)
    arm = p - hinge
    start = begin + .155*row + .45*(1 - np.clip(np.linalg.norm(arm, axis=1)/6, 0, 1)) + .07*lot[:, 0]
    t = np.arange(0, 8.5*FPS)[:, None]/FPS - start
    lift, swing, go = ease(t/.7), ease((t - .15)/2.5), ease((t - .1)/2.0)
    rest_in = ease((t - 1.5)/2.2)
    rest = rest_in*np.sin(.8*t + 3*lot[:, 1])                                      # then it hangs, and is never quite still
    turn = -side*(104 + 2.5*lot[:, 2])*D*swing + .7*D*rest
    grow = 1 + .15*go
    ca, sa = np.cos(turn), np.sin(turn)
    q = np.stack([grow*(ca*arm[:, 0] - sa*arm[:, 1]), grow*(sa*arm[:, 0] + ca*arm[:, 1])], -1)
    q = q + hinge + .9*(lift*(1 - .7*swing))[..., None]*out
    q[..., 0] += side*(2.7*go + .09*np.clip(t - 1.5, 0, None)*rest_in)            # and even then the leaves drift on apart
    q[..., 1] += .8*go + .7*lift*((side > 0) & (z > 17))                           # these have to pass the tablet
    high = z + (z - 11)*.105*go + (.8 + .08*lot[:, 3])*go + .05*rest
    place = np.concatenate([q[..., :1]*right + q[..., 1:]*near, high[..., None]], -1)
    lean = (4*np.sin(np.pi*np.clip(swing, 0, 1))*lot[:, 4] + .7*swing*lot[:, 5])*D
    a, b, c_, d = -np.sin(turn/2), np.cos(turn/2), np.sin(lean/2), np.cos(lean/2)         # seen from below, so the other way round
    turns = np.stack([b*c_, a*c_, a*d, b*d], -1)          # first the lean, then about the upright
    leaves = []
    for of in (np.nonzero(side < 0)[0], np.nonzero(side > 0)[0]):
        leaves.append(P.Copies([things[k] for k in of],
                               P.Rows.from_samples(FPS, dict(place=place[:, of], turn=turns[:, of]), which=np.arange(len(of)))))
    return leaves


# ---- people

def climbers(count):
    """People on the two stairs: a table of who is where, and one formula for how all of them walk."""
    rise, turn, _ = S["stair"]
    stair = np.arange(count) % 2
    up = np.where(stair == 0, 1, -1)                     # one stair leads up, the other down
    start = np.linspace(16, 109, count) + rng.uniform(-2, 2, count)
    coats = ["#e0452c", "#f2c14a", "#efe9da", "#3f7fc8", "#8fb45a", "#e07a3a", "#f4e6c8", "#5a6fa8"]
    table = dict(start=start, pace=up*rng.uniform(1.3, 1.7, count), stair=stair, ahead=up*math.pi/2, tint=[coats[k % 8] for k in range(count)])
    step = lambda r: r.start + r.pace*P.time()
    angle = lambda r: r.stair*math.pi + step(r)*turn

    def at(r, high, aside=0):
        reach = .98 + aside
        return reach*X.cos(angle(r)), reach*X.sin(angle(r)), -.4 + step(r)*rise + high + .03*X.sin(math.tau*step(r))

    people = [P.Copies(lambda r: mesh("torso", normals=kept("torso_n"), color=r.tint, roughness=.8),
                       P.Rows(place=lambda r: at(r, 0), turn=lambda r: angle(r) + r.ahead, **table))]
    for foot in (0, 1):
        def stride(r, foot=foot):
            yaw, pitch = angle(r) + r.ahead, .10 - .42*X.sin(math.pi*(step(r) + foot))
            a, b, c, d = X.sin(yaw/2), X.cos(yaw/2), X.sin(pitch/2), X.cos(pitch/2)
            return -a*c, b*c, a*d, b*d
        people.append(P.Copies(mesh("leg", normals=kept("leg_n"), color="#39415a", roughness=.8),
                               P.Rows(place=lambda r, foot=foot: at(r, .95, .16*foot - .08), turn=stride, **table)))
    return people


# ---- where she stands

def pedestal():
    stone = dict(material=P.ShaderMaterial("copper.slang", "Granite", stone="#b7a68e", dark="#7d6f5f"))
    slabs = [(13.6, .7, -.75), (12.6, .4, -.2), (15.2, .8, -1.5), (14.2, .9, -2.35), (13.2, 9.5, -7.5), (14.6, .7, -12.6), (13.6, 14, -20),
             (24, 12, -33), (60, 12, -41)]
    return P.Group(*(P.Box(w, w, h, bevel=.06, **stone).move_to((0, 0, z)) for w, h, z in slabs))


def city():
    """The far shore, in the evening's air."""
    n = 330
    bearing = rng.uniform(-66, 66, n)                    # from the middle of the picture
    far = rng.uniform(2500, 3600, n)
    crowd = 1.0*np.exp(-((bearing + 30)/9)**2) + .32*np.exp(-((bearing - 33)/11)**2) + .12
    high = 16 + 250*crowd*rng.uniform(.15, 1, n)**2.1
    wide = rng.uniform(24, 50, n)
    top = rng.uniform(0, 1, n) < .5                      # half of them step back near the top
    a = (bearing + FACING + 180)*D
    x, y = far*np.sin(a), -far*np.cos(a)
    size = np.r_[np.c_[wide, wide, high], np.c_[.55*wide, .55*wide, 1.22*high][top]]
    place = np.r_[np.c_[x, y, SEA + high/2], np.c_[x, y, SEA + .61*high][top]]
    b = (-29 + FACING + 180)*D                            # one stands above them all
    peak = np.array((2900*math.sin(b), -2900*math.cos(b)))
    size = np.r_[size, [(56, 56, 330), (44, 44, 390), (7, 7, 510)]]
    place = np.r_[place, [(*peak, SEA + h/2) for h in (330, 390, 510)]]
    look = P.ShaderMaterial("copper.slang", "Tower", air="#96606a", lamp="#ffc68a", cold="#e8ecff", thick=.27, lit=.8)
    shore = P.Box(9000, 30, 12, color=P.BLACK, emission="#5a3a48", emission_strength=.16).move_to((0, 2440, SEA + 2))
    towers = P.Copies(P.Box(1, 1, 1, material=look), P.Rows(place=place, size=size, turn=np.r_[a, a[top], b, b, b]))
    for far_off in (towers, shore):
        far_off.casts_shadows = False                    # or the lamps' shadows are measured out over miles, and coarse on her
    return [towers, shore.rotate(FACING*D, axis=P.OUT, about_point=P.ORIGIN)]


def build():
    # THE SHOT: nightfall; at .3 s a light goes on at her feet and climbs; from 1.2 s the copper opens after it, row by row; at 5.6 s
    # it hangs open and people are seen on the stair; at 5.9 s the torch is lit.
    far = P.stops({-1: 65, .5: 62.5, 5.8: 46.8, 9: 44.3}, ratio=True)
    round_ = P.stops({-1: FACING - 101, 9: FACING - 84})*D
    climbs = P.stops({.25: 0, 1.35: .35, 3.4: 1})
    torch = P.stops({5.85: 0, 6.15: 1.35, 6.6: 1})
    dusk = P.stops({0: .50, 5.5: .30, 9: .26})

    s = P.Scene(fps=FPS, sky=P.ClearSky(elevation=-3.5*P.DEGREES, from_camera=206*P.DEGREES, clouds=.45, haze=1.2))
    s.sky.strength = dusk
    s.camera.set(at=(far*X.cos(round_), far*X.sin(round_), 4.5), look_at=(0, 0, 20.4), fov=52*P.DEGREES)

    green = copper(.35, .56)
    body = {n: carved(n, green) for n in ("skin", "head", "arm", "hand", "tablet")}
    sheets = opened(copper(.85, .44), 1.15)
    handle = mesh("torch", color="#6fa58c", roughness=.65, normals="smooth")
    rays = mesh("rays", color="#86b8a0", roughness=.65)
    flame = mesh("flame", normals="smooth", material=P.ShaderMaterial("copper.slang", "Flame", gold="#e8a93a", heart="#ffd27a", edge="#ff5a0a",
                                                                      lit=1.8*torch, middle=(-5, -1.2)))
    crown = mesh("panes", color="#241a12", emission="#ffb45a", emission_strength=1.9*P.stops({3.2: 0, 3.9: 1}))
    iron = mesh("iron", color="#1f1a17", roughness=.6)
    ribs, cage = mesh("ribs", color="#4a382c", roughness=.6), mesh("cage", color="#1e1a18", roughness=.8)
    stair = [mesh("treads", color="#d8c9a8", roughness=.6), mesh("rails", color="#f3e3bd", roughness=.5)]
    people = climbers(16)
    sea = P.Sea(wind=(3, 4)).shift((0, 0, SEA))
    s.add(*body.values(), *sheets, handle, rays, flame, crown, iron, ribs, cage, *stair, *people, pedestal(), *city(), sea)
    s.add(P.Halo((-5, -1.2, 43.6), radius=5, color=FIRE, strength=1.1*torch))

    # The evening: a cool light from before her on the left, and the last red from where the sun went down.
    sun = (FACING - 100 + 180 + 26)*D
    s.add(P.Lamp(direction=(-.75, -.75, .55), color="#cfe0f2", strength=dusk*.8, angular_size=.2),
          P.Lamp(direction=(math.cos(sun), math.sin(sun), .22), color="#ff8f62", strength=dusk*1.1, angular_size=.1, exclude=sea),
          P.Lamp(direction=(math.cos(sun), math.sin(sun), .15), color="#ff9a6a", strength=dusk*.4, angular_size=.1, only=sea),
          P.Lamp(direction=(-.45, -.88, .12), color="#e4e6ea", strength=.16, only=body["head"], casts_shadows=False))
    # Within: lamps that shine at the copper behind the tower, others at the stair alone, others at the sheets that have come off.
    warm, white = P.color_of(temperature=2900), P.color_of(temperature=3600)
    for k, z in enumerate((3.0, 8.6, 14.2, 19.8)):
        on = X.clip(climbs*3.4 - .8*k, 0, 1)
        s.add(*(P.Lamp((x, .2, z), size=(.8, 1.6), aim=(1.2*x, 4.4, z), color=warm, exclude=[cage, iron, *sheets], strength=3.0*on) for x in (-2.05, 2.05)),
              P.Lamp((1.5, -7, z + 2), size=(2, 2), aim=(0, 0, z + 2), color=white, only=[*stair, *people, iron, cage], casts_shadows=False, strength=.9*on))
    # What falls on the open leaves comes from her too. Panels within left square dark tiles along the sheets' edges, so it is a far lamp each.
    for way, leaf, much in zip((1, -1), sheets, (1.3, .95)):
        to = (way*.96*math.cos(FACING*D) + .12*math.sin(FACING*D), way*.96*math.sin(FACING*D) - .12*math.cos(FACING*D), .05)
        s.add(P.Lamp(direction=to, color=warm, angular_size=.3, only=leaf, casts_shadows=False, strength=much*P.stops({1.25: 0, 3.3: .8, 4.7: 1})))
    s.add(P.Lamp((-3.6, -5, 43.5), size=(1.5, 1.5), aim=(-3, -1, 33), color=FIRE, only=[body["arm"], body["head"], handle, rays],
                 casts_shadows=False, strength=.42*torch))
    s.wait(8)
    return s


if __name__ == "__main__":
    P.run(build())
