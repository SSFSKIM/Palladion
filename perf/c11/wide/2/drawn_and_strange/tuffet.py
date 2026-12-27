"""Tuffet, a meadow beast: its sculpted parts, its fur, and a rig whose every joint takes a value.

It is built looking along -y, x to its left, z up; the head turns about NECK."""
import numpy as np
import palladion as P
from palladion import expr as X
from sculpt import Blob, joined, scatter, strand, tuft, unit

D = P.DEGREES
RUST, DARK, CREAM, PLUM = (.91, .50, .20), (.55, .24, .11), (1.0, .93, .76), "#3b2030"
NECK = np.array([0, .75, -.15])
EYE, EYE_R = np.array([.40, -.62, .33]), .205

HEAD = Blob(((0, .30, .25), (.98, .90, .80), .1), ((0, -.74, -.16), (.64, .54, .40), .30), ((.62, -.2, -.26), (.48, .50, .42), .30),
            ((-.62, -.2, -.26), (.48, .50, .42), .30), ((0, -.62, .12), (.24, .46, .22), .25), ((.40, -.34, .52), (.30, .28, .18), .22),
            ((-.40, -.34, .52), (.30, .28, .18), .22))
JAW = Blob(((0, -.62, -.52), (.46, .50, .16), .1), ((0, -.25, -.55), (.55, .45, .2), .2))
BODY = Blob(((0, 1.65, -.35), (1.35, 1.15, 1.15), .1), ((0, 3.2, -.05), (1.75, 1.9, 1.45), .6), ((1.05, 1.1, -.95), (.55, .8, .55), .3),
            ((-1.05, 1.1, -.95), (.55, .8, .55), .3), ((1.52, 3.5, -.62), (.72, 1.0, .85), .28), ((-1.52, 3.5, -.62), (.72, 1.0, .85), .28))
PAW = Blob(((0, .35, 0), (.36, .6, .26), .1), ((0, -.2, -.02), (.38, .34, .24), .2), ((.22, -.44, -.05), (.16, .2, .16), .08),
           ((0, -.5, -.05), (.17, .2, .17), .08), ((-.22, -.44, -.05), (.16, .2, .16), .08))
EAR = Blob(((0, 0, .26), (.27, .10, .30), .1))


def lerp(a, b, t):
    return np.asarray(a) * (1 - t) + np.asarray(b) * t


def step(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def turned(q, a):
    """A row's resting turn, and then by `a` about its own y: a lock leans further along the way it is combed."""
    s, c = X.sin(.5 * a), X.cos(.5 * a)
    x, y, z, w = q
    return c * x - z * s, w * s + c * y, c * z + x * s, w * c - y * s


EYES = []                                                    # where the camera is over the shot, in his own frame: hair that it never sees is left out


def met(p, n, turn=0., slack=.35, at=(0., 0., 0.)):
    """Which places of a coat some camera sees, with some to spare for what moves; the part was turned by `turn` and put `at`."""
    if not EYES:
        return np.ones(len(p), bool)
    c, s = np.cos(turn), np.sin(turn)
    R = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])
    p, n = p @ R.T + at, n @ R.T
    return np.any([(unit(np.array(e) - p) * n).sum(-1) > -slack for e in EYES], axis=0)


def fur(lock, sun, place, normal, way, size, tint, lean=None, wide=1.0, through=1.5, deep=.35, gloss=1.0, push=None):
    v, f, n = lock
    q = np.asarray(P.turn(z=normal, x=way), float)
    tint = np.clip(tint, 0, 1)
    extra = {} if push is None else dict(px=push[0])
    at = place - .02 * size[:, None] * normal
    rows = dict(size=np.stack([size * wide, size * wide, size], -1), tint=tint, **extra)
    rows["place"] = at if push is None else (lambda r: tuple(c + push[1] * k for c, k in zip(r.at, r.px)))
    if push is not None:
        rows["at"] = at
    if lean is None:
        rows["turn"] = q
    else:
        rows["q"] = q
        rows["turn"] = lambda r: turned(r.q, lean)
    return P.Copies(lambda r: P.Mesh(v, f, normals=n, material=P.ShaderMaterial(
        "look.slang", "Hair", lamps=list(sun), tint=tuple(r.tint), deep=deep, through=through, gloss=gloss)), P.Rows(**rows))


def comb(n, way, rng, loose=.22):
    way = way - (way * n).sum(-1, keepdims=True) * n
    way = unit(unit(way) + loose * rng.normal(size=way.shape))
    way = way - (way * n).sum(-1, keepdims=True) * n
    return unit(way)


def skin(blob, origin, far, color, n=72, m=120, **more):
    v, f = blob.skin(origin, far, n, m)
    return (v, f), P.Mesh(v, f, normals="smooth", color=color, roughness=.9, **more)


def head_tint(p, rng):
    mask = 1 - step(.0, .16, HEADMASK(p))
    c = lerp(np.array(RUST)[None], np.array(DARK)[None], (.55 * step(.2, 1.0, p[:, 1]) + .5 * step(.45, .95, p[:, 2]) * (np.abs(p[:, 0]) < .3))[:, None].clip(0, 1))
    c = lerp(c, np.array(CREAM)[None], mask[:, None])
    return c * rng.uniform(.80, 1.12, (len(p), 1))


HEADMASK = Blob(((0, -.98, -.26), (.62, .42, .30), .1), ((.42, -.6, -.45), (.42, .42, .2), .2), ((-.42, -.6, -.45), (.42, .42, .2), .2))


def head_fur(rng, locks, sun, lean, puff, count):
    (v, f), under = skin(HEAD, (0, -.1, .05), 3, "#9a5a2c", 96, 160)

    def weight(p):
        w = np.ones(len(p))
        for s in (1, -1):
            w *= np.linalg.norm(p - EYE * [s, 1, 1], axis=1) > .235
        w *= (((p - [0, -1.24, .07]) / [.25, .17, .17]) ** 2).sum(1) > 1                    # the nose pad
        w *= 1 + 1.6 * step(.1, -.6, p[:, 1]) + 2.2 * step(-1.0, -1.2, p[:, 1])
        return w * (1 - .8 * step(.7, 1.1, p[:, 1]))

    p = scatter(v, f, count, rng, weight)
    n = HEAD.normal(p)
    seen = met(p, n, slack=.62)
    p, n = p[seen], n[seen]
    way = np.stack([p[:, 0] * .55, .8 + 0 * p[:, 0], np.where(p[:, 2] > .3, .1, -.35)], -1)
    for s in (1, -1):                                       # round the eyes it lies away from them
        o = p - EYE * [s, 1, 1]
        d = np.linalg.norm(o, axis=1, keepdims=True)
        way = lerp(way, unit(o) * 1.4, 1 - step(.22, .42, d))
    way = comb(n, way, rng)
    short = step(-1.15, -.2, p[:, 1])                       # short on the muzzle, long behind
    size = lerp(.085, .24, short) * rng.uniform(.8, 1.2, len(p))
    for s in (1, -1):
        size *= lerp(.45, 1, step(.23, .40, np.linalg.norm(p - EYE * [s, 1, 1], axis=1)))
    cheek = np.stack([np.sign(p[:, 0]), -.25 + 0 * p[:, 0], .1 + 0 * p[:, 0]], -1) * (np.exp(-(((np.abs(p[:, 0:1]) - .62) / .4) ** 2 + ((p[:, 1:2] + .45) / .4) ** 2 + ((p[:, 2:3] + .25) / .35) ** 2)))
    return under, fur(locks, sun, p, n, way, size, head_tint(p, rng), lean=lean, wide=1.05, push=(cheek, puff), deep=.5)


def nose_pad():
    b = Blob(((0, 0, .03), (.27, .13, .15), .1), ((0, .02, -.08), (.12, .12, .13), .12))
    v, f = b.skin((0, 0, 0), 1, 48, 80)
    for s in (1, -1):                                       # a dent for each nostril
        o = (v - np.array([s * .125, -.10, -.0])) / [.075, .09, .055]
        v = v + np.exp(-(o ** 2).sum(1))[:, None] * np.array([0, .085, 0])
    return P.Mesh(v, f, normals="smooth", color=PLUM, roughness=.32, coat=.7, coat_roughness=.15)


def lid(rng, locks, sun, upper, tint):
    """Half a shell over an eye, furred; it turns about the eye's x axis."""
    n, m = 14, 40
    a, b = np.meshgrid(np.linspace(0, np.pi, n), np.linspace(0, np.pi, m), indexing="ij")
    w = np.stack([np.cos(b), -np.sin(b) * np.cos(.5 * a - np.pi * 0), np.sin(b) * np.sin(.5 * a)], -1).reshape(-1, 3)   # from the rim in front up and over
    v = w * EYE_R * 1.06
    i, j = np.meshgrid(np.arange(n - 1), np.arange(m - 1), indexing="ij")
    i, j = i.ravel(), j.ravel()
    f = np.concatenate([np.stack([i * m + j, i * m + j + 1, (i + 1) * m + j + 1], -1), np.stack([i * m + j, (i + 1) * m + j + 1, (i + 1) * m + j], -1)])
    out = np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]])
    ok = np.linalg.norm(out, axis=1) > 1e-9
    f, out = f[ok], out[ok]
    if (out * v[f].mean(1)).sum() < 0:
        f = f[:, ::-1]
    shell = P.Mesh(v, f, normals="smooth", color="#6e3a1e", roughness=.8, double_sided=True)
    p = scatter(v, f, 900, rng)
    nn = unit(p)
    size = np.full(len(p), .055) * rng.uniform(.8, 1.2, len(p))
    c = np.array(tint)[None] * rng.uniform(.85, 1.1, (len(p), 1))
    hair = fur(locks, sun, p, nn, comb(nn, np.array([0, .3, 1.]) + 0 * p, rng), size, c, wide=1.2)
    r = EYE_R * 1.10
    lash = P.Curve3D([(r * np.cos(b_), -r * np.sin(b_), 0) for b_ in np.linspace(.12, np.pi - .12, 15)], thickness=.011 if upper else .006, color="#2a130c", roughness=.7)
    one = P.Group(shell, hair, lash)
    return one if upper else one.rotate(P.PI, axis=P.UP, about_point=P.ORIGIN)


def leaf():
    t = np.linspace(0, 1, 7)
    w = .26 * np.sin(np.pi * t ** .8) + .004
    z = .22 * np.sin(1.4 * t)
    v = np.concatenate([np.stack([t, s * w, z + abs(s) * .3 * w], -1) for s in (-1, 0, 1)])
    f = [(a, b, c) for i in range(6) for k in (0, 7) for a, b, c in ((k + i, k + i + 1, k + i + 8), (k + i, k + i + 8, k + i + 7))]
    return v, np.array(f)


def antler(s, rng):
    bark = dict(color="#8b6a45", roughness=.8)
    base = np.array([s * .33, .22, .92])
    trunk = base + np.array([[0, 0, 0], [s * .05, .02, .16], [s * .14, .04, .30], [s * .20, .02, .46]])
    side = trunk[1] * .4 + trunk[2] * .6 + np.array([[0, 0, 0], [s * .11, -.03, .04], [s * .20, -.08, .13]])
    twig = trunk[1] + np.array([[0, 0, 0], [-s * .06, -.05, .09], [-s * .08, -.09, .20]])
    tubes = [P.Curve3D(trunk, thickness=.045, **bark), P.Curve3D(side, thickness=.032, **bark), P.Curve3D(twig, thickness=.028, **bark)]
    knobs = [P.Sphere(tuple(q[-1]), r, **bark) for q, r in ((trunk, .047), (side, .034), (twig, .030))]
    lv, lf = leaf()
    leaves = []
    for q, a, r in ((trunk[-1], .5, .24), (trunk[-1], 2.6, .20), (side[-1], .1, .19), (side[-1], 1.9, .15), (twig[-1], 3.6, .15)):
        one = P.Mesh(lv * r, lf, normals="smooth", color="#8fc04a", roughness=.55, double_sided=True)
        leaves.append(one.rotate(a + (0 if s > 0 else np.pi), about_point=P.ORIGIN).rotate(.35 * s, axis=P.UP, about_point=P.ORIGIN).shift(tuple(q)))
    return P.Group(*tubes, *knobs, *leaves)


def ear(s, rng, locks, sun):
    v, f = EAR.skin((0, 0, .26), 1, 40, 64)
    front = np.exp(-((v[:, 0] / .18) ** 2 + ((v[:, 2] - .27) / .2) ** 2)) * (v[:, 1] < 0)
    v = v + np.stack([0 * front, .09 * front, 0 * front], -1)
    p = scatter(v, f, 2600, rng)
    n = EAR.normal(p)
    inside = (n[:, 1] < -.3) & (((p[:, 0]) / .2) ** 2 + ((p[:, 2] - .27) / .22) ** 2 < 1)
    c = np.where(inside[:, None], np.array([[.93, .66, .52]]), lerp(RUST, DARK, .45)[None]) * rng.uniform(.82, 1.1, (len(p), 1))
    size = np.where(inside, .07, .15) * rng.uniform(.8, 1.2, len(p))
    return P.Group(P.Mesh(v, f, normals="smooth", color="#7c4326", roughness=.9),
                   fur(locks, sun, p, n, comb(n, np.array([0, .1, 1.]) + 0 * p, rng), size, c, wide=1.1, through=2.2))


def garden(rng, sun):
    """Daisies and clover that have taken root along his back."""
    from meadow import petals

    (v, f) = BODY.skin((0, 2.6, -.2), 5, 60, 90)
    p = scatter(v, f, 1900, rng)
    n = BODY.normal(p)
    ok = (n[:, 2] > .55) & (p[:, 1] > 1.5) & (rng.random(1900) < np.exp(-(p[:, 0] / .85) ** 2))
    p, n = p[ok], unit(n[ok] + rng.normal(0, .22, (ok.sum(), 3)))
    pv, pf = petals(13, 1.0, .13, .10)
    lv, lf = petals(3, 1.0, .46, .25, .05)
    daisy = P.Group(P.Mesh(pv, pf, color="#fffaf0", roughness=.7, double_sided=True), P.Sphere(radius=.30, color="#f5b81f", roughness=.8, resolution=(12, 12)).stretch(.55, 2))
    clover = P.Mesh(lv, lf, color="#7fb53c", roughness=.7, double_sided=True)
    kind = (rng.random(len(p)) < .62).astype(int)
    return P.Copies([daisy, clover], P.Rows(place=p + n * np.where(kind == 1, .19, .27)[:, None], turn=P.turn(z=n), which=kind, size=np.where(kind == 1, .12, .10) * rng.uniform(.8, 1.35, len(p))))


def tuffet(sun, *, nod=0., yaw=0., tilt=0., ahead=0., up=0., jaw=0., wiggle=0., flare=0., gaze=((0., 0.), (0., 0.)), lids=(0., 0.), low=(0., 0.),
           brows=(0., 0.), ears=(0., 0.), puff=0., lean=0., swell=0., count=52000, quick=1.0, rng=None):
    """Its head as a group with its joints by value, and its body."""
    rng = rng or np.random.default_rng(11)
    locks = tuft(rng, hairs=5, points=4, spread=.21, thick=.025)
    long = tuft(rng, hairs=9, spread=.10, bend=.75, points=8, thick=.013)
    under, coat = head_fur(rng, locks, sun, lean, puff, int(count * quick))
    face = [under, coat]

    # the eyes, a lid above and one below each: 0 open, 1 shut
    for k, s in enumerate((1, -1)):
        at = tuple(EYE * [s, 1, 1])
        ball = P.Sphere(radius=EYE_R, material=P.ShaderMaterial("look.slang", "Eye", iris="#3f8f7a", rim="#0d2b2a", white="#fff4e2", pupil=.52), resolution=(64, 64))
        ball.rotate(gaze[k][1], axis=P.RIGHT, about_point=P.ORIGIN).rotate(gaze[k][0], axis=P.OUT, about_point=P.ORIGIN)
        top = lid(rng, locks, sun, True, RUST).rotate(-(52 - 66 * lids[k]) * D, axis=P.RIGHT, about_point=P.ORIGIN)
        low_ = lid(rng, locks, sun, False, lerp(RUST, CREAM, .12)).rotate((52 - 40 * low[k]) * D, axis=P.RIGHT, about_point=P.ORIGIN)
        face.append(P.Group(ball, P.Group(top, low_).rotate(s * -8 * D, axis=P.UP, about_point=P.ORIGIN)).shift(at))
        # a brow: a brush of long cream hairs
        m = 420
        u = rng.uniform(-1, 1, m)
        p = np.stack([s * (.42 + .20 * u), -.60 + .06 * u ** 2 + rng.normal(0, .02, m), .60 + .05 * (1 - u ** 2) + rng.normal(0, .022, m)], -1)
        n = unit(np.stack([.25 * s + .2 * s * u, np.full(m, -.8), np.full(m, .75)], -1))
        way = comb(n, np.stack([s * (.7 + .4 * u), np.full(m, .1), np.full(m, .55)], -1), rng)
        brow = fur(locks, sun, p, n, way, rng.uniform(.12, .19, m), np.array(CREAM)[None] * rng.uniform(.85, 1.05, (m, 1)))
        face.append(brow.shift((0, 0, .11 * brows[k])).rotate(s * .25 * brows[k], axis=P.UP, about_point=(s * .42, -.6, .6)))

    # the nose: a pad that wriggles, whiskers, and the hollows of its nostrils
    pad = P.Group(nose_pad(), *(P.Sphere((s * .125, -.075, .0), .05, color="#0b0508", roughness=.9).stretch(1.25 + .5 * flare, 0).stretch(.85 + .5 * flare, 2) for s in (1, -1)))
    face.append(pad.scale(1 + .07 * flare, about_point=P.ORIGIN).rotate(.22 * wiggle, axis=P.UP, about_point=P.ORIGIN).shift((.02 * wiggle, -1.235, .07 + .05 * flare)))
    for s in (1, -1):
        for a, b in ((.15, .0), (-.05, .06), (-.28, .02), (-.5, .08)):
            root = np.array([s * (.40 + b), -1.0, -.14 + .18 * a])
            path = [root + np.array([s * (.75 * u), .05 * u + .35 * u * u, a * .5 * u - .22 * u * u]) for u in np.linspace(0, 1, 6)]
            face.append(P.Curve3D(path, thickness=.0032, color="#fff1d8", roughness=.5).rotate(s * (.10 * wiggle - .25 * flare), axis=P.UP, about_point=tuple(root)))

    # the lower jaw, on its hinge, and the mouth behind it
    (jv, jf), chin = skin(JAW, (0, -.45, -.52), 2, "#d9bd92")
    p = scatter(jv, jf, int(9000 * quick), rng, lambda q: np.where(q[:, 2] < -.42, 1., .25))
    n = JAW.normal(p)
    c = np.array(CREAM)[None] * rng.uniform(.82, 1.06, (len(p), 1))
    beard = fur(locks, sun, p, n, comb(n, np.array([0, .7, -.5]) + 0 * p, rng), lerp(.08, .20, step(-1.0, -.4, p[:, 1])) * rng.uniform(.8, 1.2, len(p)), c, wide=1.05, deep=.5)
    tongue = P.Sphere(radius=1, color="#e8788a", roughness=.35).stretch(.27, 0).stretch(.40, 1).stretch(.10, 2).move_to((0, -.64, -.335))
    teeth = [P.Box(.10, .05, .09, bevel=.02, color="#fff6e2", roughness=.3).move_to((x, -1.02, -.40)) for x in (-.056, .056)]
    hinge = (0, .05, -.42)
    face.append(P.Group(chin, beard, tongue, *teeth).rotate(jaw, axis=P.RIGHT, about_point=hinge))
    hollow = P.Sphere(radius=1, color="#2a0810", roughness=1, specular=0).stretch(.40, 0).stretch(.44, 1).stretch(.05 + .31 * jaw, 2)
    face.append(hollow.move_to((0, -.50, -.47)).rotate(.5 * jaw, axis=P.RIGHT, about_point=hinge))

    # ears, antlers, the forelock
    for k, s in enumerate((1, -1)):
        one = ear(s, rng, locks, sun).scale(1.25, about_point=P.ORIGIN).rotate(s * -.35, about_point=P.ORIGIN).rotate(s * (68 + 26 * ears[k]) * D, axis=P.UP, about_point=P.ORIGIN)
        face.append(one.rotate(.35 * ears[k], axis=P.RIGHT, about_point=P.ORIGIN).shift((s * .80, .28, .62)))
        face.append(antler(s, rng).scale(1.75, about_point=(s * .33, .22, .92)))
    m = 420
    a, r = rng.uniform(0, 2 * np.pi, m), np.sqrt(rng.random(m))
    p = HEAD.cast(np.array([0, .1, .2]), unit(np.stack([.24 * r * np.cos(a), -.10 + .30 * r * np.sin(a), np.full(m, .8)], -1)), 3)
    n = unit(HEAD.normal(p) + [0, -.25, .3])
    way = comb(n, np.stack([p[:, 0] * 2.2 + .25, np.full(m, -.9), np.zeros(m)], -1), rng, .3)
    c = lerp(np.array(RUST)[None], np.array(DARK)[None], rng.uniform(.2, .8, (m, 1)))
    face.append(fur(long, sun, p, n, way, rng.uniform(.36, .56, m), c, lean=1.6 * lean, wide=.9, through=2))

    head = P.Group(*face).rotate(tilt, axis=P.UP, about_point=tuple(NECK)).rotate(nod, axis=P.LEFT, about_point=tuple(NECK))
    head.rotate(yaw, axis=P.OUT, about_point=tuple(NECK)).shift((0, -ahead, up))

    (bv, bf), hide = skin(BODY, (0, 2.6, -.2), 5, "#6b3416", 96, 140)
    p = scatter(bv, bf, int(40000 * quick), rng, lambda q: (1 + 2 * step(2.2, .8, q[:, 1])) * (q[:, 2] > -1.4))
    n = BODY.normal(p)
    seen = met(p, n, slack=.25)
    p, n = p[seen], n[seen]
    way = comb(n, np.stack([p[:, 0] * .3, np.full(len(p), .8), np.full(len(p), -.45)], -1), rng, .3)
    size = lerp(.42, .30, step(1.0, 3, p[:, 1])) * rng.uniform(.75, 1.25, len(p))
    chest = 1 - step(-.1, .35, Blob(((0, .5, -.7), (.75, .5, .7), .1))(p))
    c = lerp(lerp(np.array(RUST)[None], np.array(DARK)[None], (.25 + .6 * step(-.2, 1.2, p[:, 2]))[:, None]), np.array(CREAM)[None], chest[:, None])
    spots = scatter(bv, bf, 260, rng)
    keep = []
    for q in spots[(spots[:, 2] > -.1) & (spots[:, 1] > 1.7)]:
        if all(np.linalg.norm(q - k) > .46 for k in keep):
            keep.append(q)
    near = np.min([np.linalg.norm(p - k, axis=1) / (.10 + .045 * np.sin(9 * k[0] + 5 * k[1])) for k in keep], axis=0)
    c = lerp(np.array([[1.0, .80, .52]]), c, step(.8, 1.25, near)[:, None])
    body = [hide, fur(locks, sun, p, n, way, size, c * rng.uniform(.8, 1.12, (len(p), 1)), lean=.6 * lean, wide=.92)]
    for s, ahead_, wide_ in ((1, 0, 1.0), (-1, 0, 1.0), (1, 2.75, 1.95), (-1, 2.75, 1.95)):
        (qv, qf), foot = skin(PAW, (0, 0, 0), 2, "#c9a878", 48, 72)
        p = scatter(qv, qf, int((7000 if ahead_ == 0 else 3500) * quick), rng)
        n = PAW.normal(p)
        seen = met(p, n, s * 10 * D, .3, (s * wide_, .1 + ahead_, -1.12))
        p, n = p[seen], n[seen]
        c = lerp(np.array(CREAM)[None], np.array(RUST)[None], step(-.3, .3, p[:, 1])[:, None]) * rng.uniform(.82, 1.08, (len(p), 1))
        hair = fur(locks, sun, p, n, comb(n, np.array([0, -.7, -.3]) + 0 * p, rng), lerp(.09, .2, step(-.5, .3, p[:, 1])) * rng.uniform(.8, 1.2, len(p)), c)
        claws = [P.Cone(.045, .15, direction=np.array([0, -1, -.45]), color="#4b3340", roughness=.35).move_to((x, y - .17, -.10)) for x, y in ((.22, -.46), (0, -.52), (-.22, -.46))]
        body.append(P.Group(foot, hair, *claws).rotate(s * 10 * D, about_point=P.ORIGIN).shift((s * wide_, .1 + ahead_, -1.12)))
    body.append(garden(rng, sun))
    return head, P.Group(*body)
