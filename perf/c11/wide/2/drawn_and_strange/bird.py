"""Pip, the small teal bird that rides on Tuffet's head. It looks along -y and stands at the origin."""
import numpy as np
import palladion as P
from palladion import expr as X
from sculpt import Blob, scatter, tuft, unit
from tuffet import comb, fur, lerp, step

TEAL, SUNNY, INK = (.16, .56, .62), (.99, .80, .34), "#15161c"
BODY = Blob(((0, 0, .16), (.125, .14, .12), .1), ((0, -.045, .29), (.098, .10, .095), .06), ((0, .13, .13), (.06, .10, .05), .08))


def pip(rng, sun, flap=0., look=0., nod=0., duck=0.):
    lock = tuft(rng, hairs=5, spread=.3, bend=.9, points=3, thick=.05)
    v, f = BODY.skin((0, 0, .2), 1, 48, 64)
    p = scatter(v, f, 5200, rng)
    p = p[np.linalg.norm(np.abs(p) - [.062, -.115, .315], axis=1) > .027]
    n = BODY.normal(p)
    belly = step(.02, -.05, p[:, 1] + .35 * (p[:, 2] - .2)) * step(.33, .27, p[:, 2])
    c = lerp(np.array(TEAL)[None] * lerp(1.0, .62, step(.02, .14, p[:, 1]))[:, None], np.array(SUNNY)[None], belly[:, None]) * rng.uniform(.8, 1.15, (len(p), 1))
    coat = fur((lock), sun, p, n, comb(n, np.array([0, .8, -.5]) + 0 * p, rng, .15), rng.uniform(.03, .042, len(p)), c, wide=1.0, through=1.0, deep=.5)
    black, horn = dict(color=INK, roughness=.06), dict(color="#f08a2a", roughness=.4)
    parts = [P.Mesh(v, f, normals="smooth", color="#1c5a63", roughness=.9), coat,
             *(P.Sphere((s * .066, -.122, .318), .025, **black) for s in (1, -1)),
             *(P.Sphere((s * .068 - .008, -.146, .327), .006, color="#ffffff", emission="#ffffff", emission_strength=1.2, lights_others=0) for s in (1, -1)),
             P.Cone(.024, .06, direction=np.array([0, -1, -.12]), **horn).move_to((0, -.165, .288))]
    for s in (1, -1):                                       # wings: three rows of plain feathers on a hinge
        t = np.linspace(0, 1, 9)
        w = .075 * np.sin(np.pi * np.clip(t * .8 + .16, 0, 1)) ** .7
        fv = np.concatenate([np.stack([.26 * t, q * w + .05 * t ** 2, .012 * np.cos(q * 1.5) + 0 * t], -1) for q in (-1, 0, 1)])
        ff = np.array([(a, b, c_) for i in range(8) for k in (0, 9) for a, b, c_ in ((k + i, k + i + 1, k + i + 10), (k + i, k + i + 10, k + i + 9))])
        wing = P.Mesh(fv, ff, normals="smooth", color="#1d6f7d", roughness=.7, double_sided=True)
        if s < 0:
            wing.rotate(P.PI, axis=P.UP, about_point=P.ORIGIN)
        folded = 1 - X.clip(flap, 0, 1)
        beat = X.clip(flap, 0, 1) * 1.05 * X.sin(2 * P.PI * 11 * X.time())
        wing.rotate(s * 72 * P.DEGREES * folded, about_point=P.ORIGIN)
        wing.rotate(s * (62 * P.DEGREES * folded - beat), axis=P.UP, about_point=P.ORIGIN)
        parts.append(wing.shift((s * .108, .0, .215)))
    tail = P.Box(.05, .16, .012, bevel=.004, color="#14525d", roughness=.7).rotate(.35, axis=P.RIGHT).move_to((0, .235, .15))
    legs = [P.Line3D((s * .04, 0, .06), (s * .045, -.01, -.02), thickness=.008, **horn) for s in (1, -1)]
    one = P.Group(*parts, tail).rotate(nod, axis=P.RIGHT, about_point=(0, 0, .12)).shift((0, 0, -.06 * duck))
    return P.Group(one, *legs).rotate(look, about_point=P.ORIGIN)
