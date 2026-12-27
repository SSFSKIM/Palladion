"""The men: each a set of joints, dressed. A figure faces +x, its left is +y, it stands on z = 0. Metres."""

import sculpt as S  # first: it says how many threads numpy may take
import numpy as np
from river import INBOARD, PIN, gunwale
from sculpt import block, carve, egg, hexa, limb, melt, noise

SKIN, BUFF, BLUE, WOOL, LEATHER = "#a9745a", "#a8916a", "#20252f", "#4a4238", "#17110d"
V = lambda *a: np.array(a, float)

STANDS = dict(hips=V(0, 0, .97), chest=V(.02, 0, 1.34), neck=V(.03, 0, 1.54), head=V(.065, 0, 1.715),
              rs=V(.0, -.195, 1.47), re=V(.0, -.27, 1.2), rh=V(.12, -.24, .98), ls=V(.0, .195, 1.47), le=V(.0, .27, 1.2), lh=V(.12, .24, .98),
              rhip=V(0, -.1, .93), rk=V(.02, -.13, .5), ra=V(0, -.14, .09), lhip=V(0, .1, .93), lk=V(.02, .13, .5), la=V(0, .14, .09))


def part(f, points, colour, cell, pad=.13):
    points = np.asarray(points, float)
    v, t = S.skin(f, points.min(0) - pad, points.max(0) + pad, cell)
    return v, t, np.broadcast_to(hexa(colour), v.shape)


def head(h, turn=None, skin=SKIN, hair="#8d867c", queue=True, scarf=None, cell=.0042, brows="#4a3a2c"):
    """A head about its middle `h`: skin, hair, and a scarf round the neck."""
    R = np.eye(3) if turn is None else turn
    at = lambda x, y, z: h + R @ V(x, y, z)

    def face(p):
        skull = egg(p, at(-.012, 0, .03), (.098, .075, .094), R)
        front = egg(p, at(.022, 0, -.03), (.07, .056, .092), R)
        jaw = melt(limb(p, at(-.004, -.05, -.062), at(.064, -.014, -.102), .021, .019), limb(p, at(-.004, .05, -.062), at(.064, .014, -.102), .021, .019), k=.03)
        chin = egg(p, at(.073, 0, -.103), (.021, .023, .017), R)
        nose = melt(limb(p, at(.086, 0, .02), at(.107, 0, -.012), .0075, .0088), limb(p, at(.107, 0, -.012), at(.116, 0, -.027), .0088, .0098),
                    egg(p, at(.104, 0, -.031), (.013, .0155, .0075), R), k=.012)
        brow = melt(limb(p, at(.083, -.012, .02), at(.07, -.045, .021), .0115, .0105), limb(p, at(.083, .012, .02), at(.07, .045, .021), .0115, .0105), k=.02)
        cheeks = np.minimum(egg(p, at(.062, -.038, -.022), (.022, .018, .018), R), egg(p, at(.062, .038, -.022), (.022, .018, .018), R))
        d = melt(skull, front, jaw, k=.035)
        d = melt(d, chin, cheeks, brow, k=.02)
        for s in (-1, 1):
            d = carve(d, egg(p, at(.092, s*.031, .002), (.0125, .0155, .0095), R), k=.012)
            d = melt(d, egg(p, at(.0725, s*.031, .001), (.0135, .0145, .0118), R), k=.003)                      # the eyeball
            lid = np.maximum(np.abs(egg(p, at(.0725, s*.031, .001), (.0147, .0157, .013), R)) - .0012, -((p - at(0, 0, .0055)) @ R)[:, 2])
            d = melt(d, lid, k=.003)
            d = melt(d, egg(p, at(-.004, s*.078, -.008), (.018, .008, .03), R), k=.008)
        d = melt(d, nose, k=.011)
        lips = melt(egg(p, at(.0885, 0, -.0565), (.009, .02, .0055), R), egg(p, at(.086, 0, -.0675), (.009, .017, .0058), R), k=.003)
        d = melt(d, lips, k=.007)
        d = carve(d, melt(limb(p, at(.099, 0, -.062), at(.084, -.022, -.0635), .0016, .001), limb(p, at(.099, 0, -.062), at(.084, .022, -.0635), .0016, .001), k=.001), k=.003)
        return melt(d, limb(p, at(-.02, 0, -.06), at(-.045, 0, -.2), .053, .06), k=.03)

    v, f, _ = part(face, [h - .2, h + .15], skin, cell, 0)
    q = (v - h) @ R                                                             # and painted: eyes, brows, lips, what the cold reddens
    c = np.tile(hexa(skin), (len(v), 1))*(1 + .06*noise(v, .02, 2))[:, None]
    dab = lambda c, w, colour: c*(1 - w[:, None]) + hexa(colour)*w[:, None]
    near = lambda x, y, z, r: np.clip(1.5 - np.linalg.norm((q*V(1, 1, 1) - V(x, y, z))/np.asarray(r), axis=1), 0, 1)
    c = dab(c, .3*np.maximum(near(.112, 0, -.02, (.02, .016, .016)), np.maximum(near(.07, -.04, -.025, (.03, .02, .016)), near(.07, .04, -.025, (.03, .02, .016)))), "#a8503e")
    c = dab(c, .6*near(.09, 0, -.062, (.016, .019, .008)), "#8f4a40")
    c = dab(c, .35*np.maximum(near(.05, -.03, -.09, (.05, .03, .025)), near(.05, .03, -.09, (.05, .03, .025))), "#6f5a50")
    for s in (-1, 1):
        ball = np.linalg.norm((q - V(.0725, s*.031, .001))/V(.0143, .0153, .0126), axis=1) < 1.04
        white = ball & (q[:, 2] < .0062) & (q[:, 0] > .0735)
        c[white] = hexa("#a59c90")
        iris = white & (np.hypot(q[:, 1] - s*.031, q[:, 2] - .0012) < .0062)
        c[iris] = hexa("#1e2a33")
        t = np.clip((np.abs(q[:, 1]) - .012)/.034, 0, 1)
        c = dab(c, np.clip(1.6 - np.abs(q[:, 2] - .026 - .004*np.sin(np.pi*t))/.0042, 0, 1)*(q[:, 1]*s > .012)*(np.abs(q[:, 1]) < .047)*(q[:, 0] > .05)*.8, brows)
    parts = [(v, f, np.clip(c, 0, 1))]

    def locks(p):
        cap = egg(p, at(-.024, 0, .03), (.1, .085, .1), R)
        d = carve(cap, block(p, at(.105, 0, -.06), (.062, .12, .12), .02, R), k=.03)
        for s in (-1, 1):
            d = melt(d, limb(p, at(-.03, s*.081, -.012), at(.016, s*.081, -.008), .016, .013), k=.012)
        if queue:
            d = melt(d, limb(p, at(-.105, 0, -.03), at(-.15, 0, -.2), .026, .015), k=.03)
        return d + .0035*np.sin(75*(p @ R)[:, 2] + 3*noise(p, .05, 2))
    parts.append(part(locks, [h - .22, h + .16], hair, cell, .02))
    if scarf:
        parts.append(part(lambda p: melt(*(limb(p, at(-.045 + .07*np.cos(a), .07*np.sin(a), -.135 + .02*np.cos(a)),
                                               at(-.045 + .07*np.cos(a + .8), .07*np.sin(a + .8), -.135 + .02*np.cos(a + .8)), .034, .034) for a in np.arange(8)*.785), k=.02)
                          + .006*np.sin(60*p[:, 2] + 40*p[:, 1]), [h - .3, h + .1], scarf, .008, .02))
    return parts


def tricorne(h, turn=None, wool="#15130f", lace=None, size=1.0, droop=0.0, seed=0):
    """A cocked hat on the head at `h`: a round brim turned up on three sides, so that a point is in front."""
    R = np.eye(3) if turn is None else turn
    a = np.linspace(0, 2*np.pi, 121)[:-1]
    # how far the brim goes out before it turns up: the sides of a triangle, rounded where they meet
    side = (a + 2*np.pi) % (2*np.pi/3) - np.pi/3
    edge = 1/np.cos(side)
    out = .108*np.minimum(edge, 1.62)**1.1
    out = np.convolve(np.r_[out[-6:], out, out[:6]], np.hanning(9)/np.hanning(9).sum(), "same")[6:-6]
    brim, crown = .222, .083
    wave = .006*np.sin(2*a + seed) + .004*np.sin(5*a + 2*seed)
    rows = []
    for s in np.linspace(0, 1, 8):  # the crown, from its top
        t = s*np.pi/2
        rows.append(np.stack([1.17*crown*np.sin(t)**.7*np.cos(a), crown*np.sin(t)**.7*np.sin(a), np.full_like(a, .082*np.cos(t)**.55 + .0)], 1))
    for s in np.linspace(.12, 1, 7):  # the brim, flat
        r = crown + (out - crown)*s
        rows.append(np.stack([(1 + .17*(1 - s) + .1*s)*r*np.cos(a), r*np.sin(a), -.004 + .012*s*s + wave*s - droop*s*np.maximum(np.cos(a), 0)], 1))
    up = np.maximum(brim - out, .0)
    for s in np.linspace(.08, 1, 9):  # and turned up
        lean = .30*s
        r = out + .012*np.sin(np.pi*np.minimum(s*2, 1)) - up*lean*.35
        rows.append(np.stack([1.1*r*np.cos(a), r*np.sin(a), .008 + wave + up*s*1.02 - droop*np.maximum(np.cos(a), 0)], 1))
    g = np.array(rows)*size
    v, f = S.sheet(g, closed=True)
    c = np.tile(hexa(wool), (len(v), 1))
    if lace:
        c[-2*len(a):] = hexa(lace)
        lip = S.tube(np.r_[g[-1], g[-1][:1]], .0035, 6)
    else:
        lip = S.tube(np.r_[g[-1], g[-1][:1]], .0045, 6)
    v, f, c = S.join((v, f, c), (*lip, hexa(lace or wool)))
    tip = S.rot("y", .09)
    return v @ tip.T @ R.T + h + R @ V(-.014, 0, .058), f, c


def round_hat(h, turn=None, wool="#241d17", seed=1):
    """A farmer's hat, its brim gone limp in the wet."""
    R = np.eye(3) if turn is None else turn
    a = np.linspace(0, 2*np.pi, 97)[:-1]
    rows = [np.stack([.1*np.sin(t)**.6*np.cos(a), .086*np.sin(t)**.6*np.sin(a), np.full_like(a, .1*np.cos(t)**.5)], 1) for t in np.linspace(0, np.pi/2, 8)]
    for s in np.linspace(.15, 1, 8):
        r = .088 + .085*s
        rows.append(np.stack([1.12*r*np.cos(a), r*np.sin(a), -.055*s*s*(.5 + .5*np.cos(2*a + seed)) + .02*s*np.sin(3*a + 2*seed)], 1))
    v, f = S.sheet(np.array(rows), closed=True)
    return v @ R.T + h + R @ V(-.014, 0, .055), f, np.tile(hexa(wool), (len(v), 1))


def cap(h, turn=None, wool="#5a2a22"):
    R = np.eye(3) if turn is None else turn
    at = lambda x, y, z: h + R @ V(x, y, z)

    def f(p):
        q = (p - h) @ R
        top = melt(egg(p, at(-.022, 0, .055), (.112, .095, .1), R), limb(p, at(-.03, 0, .13), at(-.07, 0, .175), .05, .02), k=.05)
        d = carve(top, block(p, at(.05, 0, -.06), (.2, .2, .085), .01, R), k=.01)
        roll = np.abs(np.linalg.norm(q[:, :2]/V(1.17, 1.0) + V(.02, 0), axis=1) - .088) - .012
        return np.minimum(d, np.maximum(roll, np.abs(q[:, 2] - .045) - .022)) + .002*np.sin(55*np.arctan2(q[:, 1], q[:, 0]))
    return part(f, [h - .15, h + .22], wool, .006, 0)


def dressed(j, coat=BLUE, legs=BUFF, boots=LEATHER, cuff=BUFF, skirt=.36, bulk=1.0, belts=None, cell=.0105, waistcoat=BUFF, folds=1.0, mitts=None, hands_=True):
    """Coat, breeches, boots and hands on the joints `j`."""
    J = lambda *names: [j[n] for n in names]
    down = V(0, 0, -1)
    side = j["ls"] - j["rs"]
    side = side/np.linalg.norm(side)
    spine = j["neck"] - j["hips"]
    spine = spine/np.linalg.norm(spine)
    ahead = np.cross(side, spine)
    frame = np.stack([ahead, side, spine], 1)
    crease = lambda p, much: folds*much*(noise(p*V(1, 1, .45), .085, 3))

    def body(p):
        d = melt(egg(p, j["chest"] + .02*spine, V(.135, .185, .2)*bulk, frame), egg(p, (j["hips"] + j["chest"])/2 - .02*ahead, V(.125, .155, .25)*bulk, frame),
                 egg(p, j["hips"], V(.14, .165, .14)*bulk, frame), k=.1)
        d = melt(d, limb(p, j["rs"], j["ls"], .075*bulk, .075*bulk), limb(p, j["neck"] - .02*spine, j["neck"] + .045*spine, .075, .07), k=.07)
        for s, e, h in (("rs", "re", "rh"), ("ls", "le", "lh")):
            wrist = j[h] + (j[e] - j[h])*.2
            d = melt(d, limb(p, j[s], j[e], .074*bulk, .06*bulk), k=.05)
            d = melt(d, limb(p, j[e], wrist, .06*bulk, .054*bulk), k=.03)
        return d + crease(p, .012)
    lo = np.array([*J("hips", "chest", "neck", "rs", "re", "rh", "ls", "le", "lh")])
    out = [part(body, lo, coat, cell)]

    if skirt:
        def tails(p):
            q = p - (j["hips"] + .1*spine)
            z = np.clip(-q[:, 2]/(skirt + .1), 0, 1)
            wide = (.15 + .13*z)*bulk
            r = np.sqrt((q[:, 0]*1.05 + .02*z)**2 + (q[:, 1]*.92)**2)
            a = np.arctan2(q[:, 1], q[:, 0])
            d = np.abs(r - wide - .016*z*np.sin(7*a + 1.5) - .01*z*np.sin(11*a)) - .008
            d = np.maximum(d, np.abs(q[:, 2] + (skirt + .1)/2) - (skirt + .1)/2)
            opening = .55*z + .02 - np.abs(a)
            return np.maximum(d*.7, opening*.12)
        c = j["hips"]
        out.append(part(tails, [c + V(-.32, -.32, -skirt - .02), c + V(.32, .32, .12)], coat, cell, .02))

    def thighs(p):
        d = np.minimum(limb(p, j["rhip"], j["rk"], .098, .066), limb(p, j["lhip"], j["lk"], .098, .066))
        return melt(d, egg(p, j["hips"] - .05*spine, (.135, .16, .1), frame), k=.06) + crease(p, .008)
    out.append(part(thighs, J("rhip", "rk", "lhip", "lk", "hips"), legs, cell))

    def feet(p):
        d = np.full(len(p), 9.)
        for k, a in (("rk", "ra"), ("lk", "la")):
            shin = j[k] - j[a]
            shin = shin/np.linalg.norm(shin)
            toe = ahead*V(1, 1, 0) + 1e-6
            toe = toe/np.linalg.norm(toe)
            d = np.minimum(d, melt(limb(p, j[k] - .05*shin, j[a], .068, .047), limb(p, j[k] + .015*shin, j[k] - .05*shin, .077, .073),
                                   limb(p, j[a] - .035*V(0, 0, 1) - .03*toe, j[a] - .045*V(0, 0, 1) + .14*toe, .043, .036), k=.04))
        return d
    out.append(part(feet, J("rk", "ra", "lk", "la"), boots, cell*.85, .2))

    def hands(p):
        d = np.full(len(p), 9.)
        for e, h in (("re", "rh"), ("le", "lh")):
            way = (j[h] - j[e])/np.linalg.norm(j[h] - j[e])
            d = np.minimum(d, melt(egg(p, j[h], (.047, .04, .043)), limb(p, j[h] - .075*way, j[h], .036, .036), k=.02))
        return d + .004*np.sin(170*p[:, 2])*(mitts is None)
    if hands_:
        out.append(part(hands, J("rh", "lh"), mitts or SKIN, .0065, .09))

    if cuff:
        def cuffs(p):
            d = np.full(len(p), 9.)
            for e, h in (("re", "rh"), ("le", "lh")):
                way = j[h] - j[e]
                a, b = j[e] + way*.5, j[e] + way*.8
                tube = limb(p, a, b, .062*bulk, .068*bulk)
                t = ((p - a) @ (b - a))/((b - a) @ (b - a))
                d = np.minimum(d, np.maximum(tube, np.maximum(-t, t - 1)*.1))
            return d
        out.append(part(cuffs, J("re", "rh", "le", "lh"), cuff, .008, .06))
    if waistcoat:
        def front(p):
            q = (p - j["chest"]) @ frame
            d = melt(egg(p, j["chest"] + .02*spine, V(.145, .185, .2)*bulk, frame), egg(p, (j["hips"] + j["chest"])/2 - .012*ahead, V(.14, .155, .25)*bulk, frame),
                     egg(p, j["hips"], V(.15, .165, .14)*bulk, frame), k=.1) + crease(p, .008)
            return np.maximum(d, np.maximum(np.abs(q[:, 1]) - .05 - .10*np.clip(q[:, 2] + .1, 0, .3), -q[:, 0]))
        out.append(part(front, J("hips", "chest", "neck"), waistcoat, cell, .2))
    if belts:
        def crossed(p):
            q = (p - j["chest"]) @ frame
            d = np.abs(melt(egg(p, j["chest"] + .02*spine, V(.135, .185, .2)*bulk, frame), egg(p, (j["hips"] + j["chest"])/2 - .02*ahead, V(.125, .155, .25)*bulk, frame), k=.1) - .014) - .006
            strap = np.minimum(np.abs(q[:, 1]*.8 + q[:, 2]*.6), np.abs(q[:, 1]*.8 - q[:, 2]*.6)) - .026
            return np.maximum(np.maximum(d, strap), np.abs(q[:, 2] + .05) - .23)
        out.append(part(crossed, J("hips", "chest", "neck"), belts, .0095, .2))
    return out


def musket(butt, muzzle, up, wood="#3b2415", iron="#5a5f66"):
    """A long gun from `butt` to `muzzle` with its bayonet on; `up` is the side its lock looks to."""
    a, b = np.asarray(butt, float), np.asarray(muzzle, float)
    way = (b - a)/np.linalg.norm(b - a)
    up = np.asarray(up, float) - way*(np.asarray(up, float) @ way)
    up = up/np.linalg.norm(up)
    long = np.linalg.norm(b - a)
    at = lambda t, h=0: a + way*t + up*h
    stock = S.tube([at(0, -.03), at(.02, -.03), at(.2, -.015), at(.36, 0), at(.5, .004), at(long - .12, .006)], [.028, .032, .027, .02, .019, .013], 8)
    barrel = S.tube([at(.42, .018), at(long, .018)], [.012, .0095], 8)
    blade = S.tube([at(long - .06, .018), at(long - .03, .04), at(long + .06, .043), at(long + .4, .043)], [.013, .008, .0085, .001], 5)
    lock = S.tube([at(.4, .03), at(.44, .055), at(.47, .05)], [.009, .009, .006], 6)
    return S.join((*stock, hexa(wood)), (*barrel, hexa(iron)), (*blade, hexa("#8d949c")), (*lock, hexa(iron)))


def washington():
    """He stands with his right foot up, looks ahead, and holds a spyglass on his knee: his parts, his joints, and his head apart.
    His cloak is cloth of its own."""
    j = dict(STANDS)
    j |= dict(hips=V(0, 0, 1.0), chest=V(.0, 0, 1.38), neck=V(.0, 0, 1.585), head=V(.035, 0, 1.765),
              rs=V(-.01, -.2, 1.51), re=V(.02, -.30, 1.24), rh=V(.27, -.20, 1.13), ls=V(-.01, .2, 1.51), le=V(-.02, .29, 1.24), lh=V(.19, .17, 1.13),
              rhip=V(.01, -.1, .97), rk=V(.41, -.17, .98), ra=V(.40, -.15, .54), lhip=V(0, .1, .97), lk=V(-.02, .13, .53), la=V(-.07, .14, .09))
    turn = S.rot("z", -.16) @ S.rot("y", -.05)
    coat, buff, gold = "#1c222f", "#85704c", "#a3843f"
    parts = dressed(j, coat=coat, legs="#8a7550", cuff=buff, skirt=.42, cell=.0085, waistcoat="#4f422e", hands_=False, folds=1.25)
    top = head(j["head"], turn, skin="#b07a5e", hair="#b5aea0", cell=.0029, brows="#6d6455")
    top.append(tricorne(j["head"], turn, wool="#121111", lace="#8f7a4a", size=1.04))
    n = j["neck"]
    # the stock at his throat and its fall
    parts.append(part(lambda p: melt(limb(p, V(.012, 0, 1.625), V(.0, 0, 1.585), .062, .066), limb(p, V(.075, 0, 1.6), V(.105, 0, 1.5), .022, .034), k=.02) + .0035*np.sin(150*p[:, 2] + 60*p[:, 1]),
                      [V(-.05, -.1, 1.45), V(.12, .1, 1.68)], "#cfc8b8", .005, .03))
    # lapels turned back over the coat, and their buttons
    def shell(p):
        return melt(egg(p, j["chest"] + V(0, 0, .02), (.135, .185, .2)), egg(p, V(.02, 0, 1.19), (.125, .155, .25)), k=.1)

    def lapels(p):
        up = (p[:, 2] - 1.16)/.36
        inner, outer = .035 + .02*up, .075 + .065*np.clip(up, 0, 1)
        y = np.abs(p[:, 1])
        return np.maximum(np.maximum(np.abs(shell(p) - .012) - .009, np.maximum(inner - y, y - outer)), np.maximum(np.maximum(1.16 - p[:, 2], p[:, 2] - 1.545), -p[:, 0]))
    parts.append(part(lapels, [V(0, -.2, 1.15), V(.2, .2, 1.56)], buff, .0055, .02))
    for z in np.linspace(1.2, 1.5, 6):
        for s in (-1, 1):
            up = (z - 1.16)/.36
            y = s*(.06 + .06*up)
            x = np.linspace(.02, .25, 200)
            on = x[np.argmin(np.abs(shell(np.stack([x, 0*x + y, 0*x + z], 1)) - .021))]
            parts.append(part(lambda p: egg(p, V(on, y, z), (.006, .0095, .0095)), [V(on, y, z)], gold, .0035, .014))
    for k, a in (("rk", "ra"), ("lk", "la")):  # the brown tops of his boots
        up = (j[k] - j[a])/np.linalg.norm(j[k] - j[a])
        t = lambda p: np.maximum(limb(p, j[k] - .13*up, j[k] - .015*up, .071, .079), np.abs((p - j[k] + .07*up) @ up) - .05)
        parts.append(part(t, [j[k] - .13*up, j[k]], "#2c1d14", .007, .1))
    parts.append(fist(j["rh"], j["re"], V(.32, .02, .245), "#a87358"))
    parts.append(fist(j["lh"], j["le"], V(.5, 0, .75), "#a87358"))

    def fall(p):                                                                # the cloak's collar, which lies on its upper edge
        q = p - n - V(-.012, 0, 0)
        down = np.clip((.085 - q[:, 2])/.1, 0, 1)
        r = np.sqrt((q[:, 0]/.62)**2 + q[:, 1]**2)
        a = np.arctan2(q[:, 1], q[:, 0])
        d = np.abs(r - (.085 + .135*down**1.4) - .004*np.sin(7*a)) - .009
        return np.maximum(np.maximum(d*.7, np.abs(q[:, 2] - .03) - .06), (.75 - np.abs(a))*.08)
    parts.append(part(fall, [n + V(-.2, -.27, -.06), n + V(.2, .27, .13)], "#1a1e28", .006, 0))
    g = V(.32, .02, .245)/np.linalg.norm(V(.32, .02, .245))
    at = lambda t: j["rh"] + g*t
    glass = [S.tube([at(a), at(b)], [ra, rb], 16) for a, b, ra, rb in ((-.09, .06, .0135, .0135), (.055, .16, .0165, .0165), (.155, .29, .0195, .0205))]
    rings = [S.tube([at(t - .006), at(t - .004), at(t + .004), at(t + .006)], [r - .002, r, r, r - .002], 16) for t, r in ((-.09, .0165), (.057, .0195), (.157, .0225), (.286, .0245))]
    parts.append(S.join(*((*t, hexa("#4a2c1a")) for t in glass), *((*t, hexa("#a3843f")) for t in rings)))
    w = V(.5, 0, .75)/np.linalg.norm(V(.5, 0, .75))
    parts.append(S.join((*S.tube([j["lh"] + w*t for t in (.075, .055, .05, -.05, -.06)], [.012, .017, .011, .011, .02], 10), hexa("#a3843f")),
                        (*S.tube([j["lh"] - w*.06, j["lh"] - w*.5, j["lh"] - w*.92], [.013, .012, .007], 8), hexa("#1d1815"))))
    return parts, j, top


def fist(h, elbow, grip, colour, cell=.0048):
    """A hand at `h` closed round what runs along `grip`; it comes from `elbow`."""
    g = np.asarray(grip, float)/np.linalg.norm(grip)
    back = np.asarray(elbow, float) - h
    back = back - g*(back @ g)
    back = back/np.linalg.norm(back)
    aside = np.cross(g, back)

    def f(p):
        q = np.stack([(p - h) @ back, (p - h) @ aside, (p - h) @ g], 1)
        d = np.full(len(p), 9.)
        for i in range(4):
            r = np.hypot(q[:, 0]*1.05, q[:, 1]) - (.0245 - .001*abs(i - 1.2))
            d = melt(d, np.sqrt(r**2 + (q[:, 2] - (1.4 - i)*.0195)**2) - .0108, k=.004)
        d = melt(d, egg(q, (.026, .004, .0), (.02, .03, .042)), k=.012)
        d = melt(d, limb(q, (.03, -.02, .03), (-.006, -.029, .043), .0115, .0095), k=.006)
        return melt(d, limb(q, (.03, 0, 0), (.095, 0, 0), .027, .031), k=.03)
    v, t = S.skin(f, h - .13, h + .13, cell)
    return v, t, hexa(colour)*(1 + .1*noise(v, .012, 2))[:, None]


def cape(j, colour, long=.95, wide=1.0, blow=.16, seed=0, cell=.013, open_=.35):
    """A watch cloak or a blanket about the shoulders, down to `long` below the neck, its folds and its lean in the wind."""
    top = j["neck"]
    face = np.arctan2(*(j["ls"] - j["rs"])[[1, 0]]) - np.pi/2

    def f(p):
        q = p - top
        down = np.clip(-q[:, 2]/long, 0, 1.1)
        q = q + np.stack([blow*down**1.6, 0*down, 0*down], 1)
        a = np.arctan2(q[:, 1], q[:, 0]) - face
        a = (a + np.pi) % (2*np.pi) - np.pi
        folds = np.sin(6*a + seed + 1.5*np.sin(2*a + seed)) + .6*np.sin(11*a + 2.3*seed + 3*down)
        round_ = np.sqrt((q[:, 0]/.80)**2 + (q[:, 1]/1.06)**2)
        r = wide*(.085 + .175*np.clip(down*long/.15 + .22, 0, 1)**.7 + .055*down) + (.004 + .034*down)*folds + .012*noise(p + seed, .12, 3)
        d = (round_ - r)*.8
        d = np.maximum(d, -q[:, 2] - long + .02*np.sin(5*a + seed))
        d = np.maximum(d, q[:, 2] - .05)
        return carve(d, np.maximum((np.abs(a) - open_*down**1.4)*.25, .03 - round_), k=.03)
    return part(f, [top + V(-.6 - blow, -.55, -long - .05), top + V(.5, .55, .1)], colour, cell, 0)


def soldier(kind, cell=.0125, fine=.0055, far=None):
    """One who stands and waits: 0 with his gun before him, 1 wrapped in a blanket, 2 with crossed belts and the gun on his shoulder, 3 bowed."""
    j = dict(STANDS)
    bow = (.16, .28, .05, .42)[kind]
    R = S.rot("y", bow*.5)
    for n in ("chest", "neck", "head", "rs", "ls"):
        j[n] = j["hips"] + R @ (j[n] - j["hips"])
    j["head"] = j["neck"] + S.rot("y", bow) @ (V(.035, 0, .175))
    if kind in (1, 3):                                                          # shoulders drawn up and in
        j["rs"], j["ls"] = j["rs"]*V(1, .86, 1) - V(0, 0, .035), j["ls"]*V(1, .86, 1) - V(0, 0, .035)
    turn = S.rot("z", (.3, -.2, 0, .1)[kind]) @ S.rot("y", bow*1.1)
    if kind == 0:
        j |= dict(re=V(.1, -.3, 1.16), rh=V(.31, -.06, 1.22), le=V(.12, .28, 1.14), lh=V(.31, .05, 1.02))
    elif kind == 1:
        j |= dict(re=V(.1, -.24, 1.13), rh=V(.2, .02, 1.2), le=V(.1, .24, 1.12), lh=V(.22, -.02, 1.12))
    elif kind == 2:
        j |= dict(re=V(-.02, -.27, 1.18), rh=V(.12, -.24, .96), le=V(.06, .26, 1.16), lh=V(.24, .17, 1.05))
    else:
        j |= dict(re=V(.2, -.25, 1.1), rh=V(.33, -.02, 1.24), le=V(.2, .25, 1.1), lh=V(.34, .04, 1.16))
    coat = (BLUE, "#3d3124", "#4b3a2a", "#2d2a28")[kind]
    parts = dressed(j, coat=coat, legs=("#8b7a58", "#54483a", "#7e6c4d", "#4a4036")[kind], cuff=("#7c2b22", None, "#9a8155", None)[kind],
                    belts=("#b9b3a2", None, "#b9b3a2", None)[kind], cell=cell, bulk=1.07, mitts=(None, "#4c3b2c", None, "#3a3430")[kind], waistcoat=(BUFF, None, "#8b7a58", None)[kind])
    parts += head(j["head"], turn, hair=("#2c2018", "#5b4a38", "#3a2a1c", "#6d6459")[kind], queue=kind != 1, scarf=(None, "#6b2c25", None, "#59606a")[kind], cell=fine)
    if kind in (0, 2):
        parts.append(tricorne(j["head"], turn, wool="#17130f", lace=("#8d8778", None, "#8d8778")[kind], seed=kind, droop=.01))
    elif kind == 1:
        parts.append(round_hat(j["head"], turn, seed=2))
        parts.append(cape(j, "#6d6452", long=.98, blow=.2, seed=1.3, cell=cell))
    else:
        parts.append(cap(j["head"], turn, wool="#5e2f26"))
        parts.append(cape(j, "#39404a", long=.8, blow=.14, seed=4.0, cell=cell))
    if kind == 0:
        parts.append(musket(V(.36, .0, .06), V(.34, -.02, 1.56), V(-1, 0, 0)))
    elif kind == 2:
        parts.append(musket(V(.2, .2, .92), V(-.42, .2, 2.28), V(-1, 0, .4)))
    elif kind == 3:
        parts.append(musket(V(.40, .02, .1), V(.33, .02, 1.6), V(-1, 0, 0)))
    if far:
        guns = parts[-1:] if kind != 1 else []
        parts = [S.coarser(*S.join(*parts[:len(parts) - len(guns)]), far), *guns]
    v, f, c = S.join(*parts)
    return S.snowed(v, f, c, much=.5, scale=.07, low=.5)


def ensign(cell=.0125, fine=.0055):
    """He holds the colours: the staff is at (.25, 0), upright, leaning a little astern."""
    j = dict(STANDS)
    j |= dict(re=V(.08, -.31, 1.24), rh=V(.235, -.035, 1.42), le=V(.14, .27, 1.13), lh=V(.27, .035, 1.08), head=V(.075, 0, 1.715))
    turn = S.rot("z", -.12) @ S.rot("y", -.06)
    parts = dressed(j, coat="#33291f", legs="#7a6a4d", cuff="#6d2a22", belts=None, cell=cell, bulk=1.07, mitts="#3a3026", waistcoat="#8b7a58")
    parts += head(j["head"], turn, hair="#3a2a1c", scarf="#59606a", cell=fine)
    parts.append(tricorne(j["head"], turn, wool="#17130f", lace="#6d6a60", seed=3))
    v, f, c = S.join(*parts)
    v, f, c = S.snowed(v, f, c, much=.5, scale=.07, low=.5)
    a, b = V(.30, 0, .02), V(.30, 0, .02) + STAFF
    pole = S.tube([a, (a + b)/2, b, b + .02*STAFF/3, b + .05*STAFF/3, b + .1*STAFF/3], [.019, .018, .016, .034, .026, .002], 10)
    return S.join((v, f, c), (*pole, hexa("#4a3520")))


STAFF = V(-.33, 0, 3.42)                     # from its foot to its tip


# -- who rows ------------------------------------------------------------------------------------
PERIOD, SWING = 2.7, .46


def stroke(phase):
    """Where the oar points at a phase of the stroke, 0 to 1: how far round, how far down. It drives in the first half."""
    a = 2*np.pi*phase
    s = np.sin(a)
    return SWING*np.cos(a), -.272 - .066*s*(1.5 - .5*s*s)


def oar_way(phase, side):
    """The direction from the pin to the blade, in the boat's own axes."""
    a, b = stroke(phase)
    return np.array([np.sin(a)*np.cos(b), side*np.cos(a)*np.cos(b), np.sin(b)])


def bent(s, h, up, fore, hint):
    """The elbow between a shoulder and a hand."""
    d = h - s
    long = min(np.linalg.norm(d), (up + fore)*.999)
    d = d/np.linalg.norm(d)
    a = (long**2 + up**2 - fore**2)/(2*long)
    hint = hint - d*(hint @ d)
    return s + d*a + hint/np.linalg.norm(hint)*np.sqrt(max(up**2 - a**2, 0))


BONES = [("hips", "chest", .15), ("chest", "neck", .15), ("rs", "re", .07), ("re", "rh", .055), ("ls", "le", .07), ("le", "lh", .055),
         ("rhip", "rk", .1), ("rk", "ra", .07), ("lhip", "lk", .1), ("lk", "la", .07), ("neck", "head", .1)]


def rowing(phase, side):
    """The joints of a man on his bench at the boat's `side`, 1 its left, at a phase of the stroke.

    He looks astern: his +x is the boat's -x, so his own left is the boat's right."""
    pin_out, pin_up = gunwale(0)
    seat = V(0, 0, .70)
    mine = lambda w: V(-w[0], -w[1], w[2])                                  # the boat's axes to his, about his bench
    bench = V(0, side*.50, 0)
    pin = V(-PIN, side*(pin_out - .03), pin_up + .06)
    way = oar_way(phase, side)
    hands = sorted((mine(pin - way*(INBOARD - g) - bench) for g in (.1, .36)), key=lambda w: w[1])
    lean = .20 + .40*np.cos(2*np.pi*phase + .25)
    j = dict(hips=seat + V(.0, 0, .11))
    j["chest"] = j["hips"] + S.rot("y", lean) @ V(.0, 0, .36)
    j["neck"] = j["hips"] + S.rot("y", lean*1.15) @ V(.02, 0, .56)
    j["head"] = j["neck"] + S.rot("y", lean*.45 + .08) @ V(.035, 0, .175)
    for n, s in (("rs", -1), ("ls", 1)):
        j[n] = j["hips"] + S.rot("y", lean*1.12) @ V(.03, s*.195, .5)
    j["rh"], j["lh"] = hands
    for s, e, h, k in (("rs", "re", "rh", -1), ("ls", "le", "lh", 1)):
        j[e] = bent(j[s], j[h], .29, .30, V(-.15, k*.8, -.7))
    for n, s in (("r", -1), ("l", 1)):
        j[n + "hip"], j[n + "k"], j[n + "a"] = j["hips"] + V(.04, s*.1, -.03), V(.42, s*.17, .78), V(.62, s*.16, .36)
    return j


REST = .27


def rower(kind, side, cell=.018, fine=.0068):
    """The man, as he is at the phase `REST`: points, faces, colours, and how much each point goes with each bone."""
    rest = rowing(REST, side)
    turn = S.rot("z", (.1, -.15, .05, -.3)[kind]) @ S.rot("y", .12)
    coat = ("#4a4030", "#272d3a", "#5a4632", "#33302c")[kind]
    parts = dressed(rest, coat=coat, legs=("#6a5c44", "#8b7a58", "#4a4036", "#54483a")[kind], cuff=(None, "#7c2b22", None, None)[kind], belts=(None, "#a9a392", None, None)[kind],
                    skirt=0, cell=cell, bulk=1.06, waistcoat=None, mitts=("#4c3b2c", None, "#3a3430", "#5d5140")[kind])
    clothes = len(parts)
    parts += head(rest["head"], turn, hair=("#4a3726", "#2c2018", "#77706a", "#2a221c")[kind], queue=kind in (1, 2), scarf=("#6b2c25", None, "#6f6a5a", "#3d4c5c")[kind], cell=fine)
    parts.append([round_hat, tricorne, cap, cap][kind](rest["head"], turn, **({"wool": "#2e4350"} if kind == 3 else {})))
    v, f, c = S.join(*parts)
    v, f, c = S.snowed(v, f, c, much=.5, scale=.07, low=.5)
    first = sum(len(p[0]) for p in parts[:clothes])
    owner = np.concatenate([np.full(len(p[0]), k) for k, p in enumerate(parts)])
    may = {0: [0, 1, 2, 3, 4, 5], 1: [0, 6, 8], 2: [7, 9], 3: [3, 5]}         # coat, breeches, boots, hands
    w = np.zeros((len(v), len(BONES)), np.float32)
    for k in range(clothes):
        sel = owner == k
        use = may.get(k, [0, 1, 2, 3, 4, 5])
        near = np.stack([limb(v[sel], rest[BONES[b][0]], rest[BONES[b][1]], BONES[b][2], BONES[b][2]) for b in use], 1)
        g = np.exp(-(np.maximum(near - near.min(1, keepdims=True), 0)/.028)**1.5)
        w[np.ix_(sel, use)] = g/g.sum(1, keepdims=True)
    w[first:, 10] = 1
    return v, f, c, w


def strokes(v, w, side, moments=36):
    """Where the points of a rower are through one stroke, in the boat's axes, his bench at x = 0: moments by points by three."""
    def frame(j, b):
        """A bone's own axes: along it, and by the way he looks."""
        a, e = j[BONES[b][0]], j[BONES[b][1]]
        x = (e - a)/np.linalg.norm(e - a)
        hint = (j["ls"] - j["rs"]) if b in (0, 1, 10) else V(0, 1, 0) if b > 5 else np.cross(x, V(0, 0, 1))
        y = hint - x*(hint @ x)
        y = y/np.linalg.norm(y)
        return np.stack([x, y, np.cross(x, y)], 1), a
    rest, out = rowing(REST, side), []
    for m in range(moments + 1):
        j = rowing(m/moments, side)
        p = np.zeros_like(v)
        for b in range(len(BONES)):
            on = w[:, b] > 1e-4
            (F, a), (G, o) = frame(rest, b), frame(j, b)
            p[on] += w[on, b:b + 1]*((v[on] - a) @ (G @ F.T).T + o)
        out.append(np.stack([-p[:, 0], side*.50 - p[:, 1], p[:, 2]], -1))
    return np.array(out, np.float32)
