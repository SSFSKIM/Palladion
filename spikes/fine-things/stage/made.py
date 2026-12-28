"""What `repaint.py` and `coat.py` made of a subject, as an object of a scene: `thing("made/rabbit", height=.4)`, its skin and its coat.

`rough`: its roughness, and `shine={"eyes": .05}` that of a part named there. `deep`: above 1 its colours are darker and further apart. `relief`: how strongly the paint's fine relief takes the light. `thick`: a hair's radius at its root, a share of the height. `seen`: how large it is in the picture, its height over the picture's; a strand is never thinner than .7 of a pixel, and there are fewer by as much."""
import json
import os
from pathlib import Path

import numpy as np

import palladion as P


GLOSS = {"polished": .09, "wet": .2, "satin": .42, "waxy": .36, "dull": .62}  # an author's word, a roughness
SHINES = {"eyes": .06, "nose": .35, "claws": .35}


def strand(points=7, sides=3, bend=.55, thin=.018):
    """A hair along z from 0 to 1 that bends towards x, thick below and pointed above: points, triangles, and how far along and round it each is."""
    t = np.linspace(0, 1, points)
    line = np.stack([bend * t ** 2, 0 * t, t * (1 - .18 * bend * t)], 1)
    r = thin * np.maximum(1 - t ** 1.6, .06)
    a = np.arange(sides) * 2 * np.pi / sides
    ring = line[:, None] + r[:, None, None] * np.stack([np.cos(a), np.sin(a), 0 * a], -1)[None]
    F = []
    for k in range(points - 1):
        for j in range(sides):
            i, n = (j + 1) % sides, sides
            F += [(k * n + j, k * n + i, k * n + n + i), (k * n + j, k * n + n + i, k * n + n + j)]
    return ring.reshape(-1, 3), np.array(F), np.stack([np.repeat(t, sides), np.tile(np.arange(sides) / sides, points)], 1)


def leaf(rows=9, wide=.42, bend=.22, over=7):
    """A feather or a scale along z from 0 to 1, across y, its hollow side towards the skin (-x is up): points, triangles, and where on it each lies."""
    t = np.linspace(0, 1, rows + 1)
    w = wide * np.sqrt(np.clip(t * 1.6 + .08, 0, 1)) * np.sqrt(np.clip((1 - t ** 3.2), 0, 1))
    y = np.linspace(-1, 1, over)
    P_ = np.stack([np.stack([bend * tt ** 2 + .35 * (ww * y) ** 2 / wide, ww * y, tt + 0 * y], 1) for tt, ww in zip(t, w)])
    F = [q for i in range(rows) for j in range(over - 1) for k in (i * over + j,) for q in ((k, k + 1, k + over + 1), (k, k + over + 1, k + over))]
    return P_.reshape(-1, 3), np.array(F)


def pixels(path):
    from palladion.paint.images import ImagePaint
    return np.asarray(ImagePaint(str(path)).pixels)[..., :3]


def eye(points, at, out, broad, colour, height=1.0, pupil=.45, iris=.9):
    """An eye set into a form: the form's own lump goes in behind it, and a ball of its own looks `out`, .28 of it before the lids. For a face of any kind.
    `broad`: how wide it is seen between the lids; `iris`: its share of the ball, .67 a person's; `pupil`: its share of the iris. The form's points anew, and the ball."""
    at, out, r = np.array(at), np.array(out), .56 * broad
    near = np.clip(1.6 - np.linalg.norm(points - at, axis=1) / (.5 * broad), 0, 1)
    look = P.ShaderMaterial("made.slang", "Eye", iris=tuple(float(v) ** 2.2 for v in colour), ahead=tuple(float(v) for v in out), pupil=pupil, broad=iris)
    return points - near[:, None] * out * .75 * r, P.Sphere(radius=r * height, material=look).move_to((at - .62 * r * out) * height)


def steeper(n, much):
    n = n * [much, much, 1]
    return n / np.linalg.norm(n, axis=-1, keepdims=True) * .5 + .5


def thing(folder, height=1.0, seen=1.0, coat=True, thick=.0004, deep=1.0, rough=None, shine=None, relief=1.0, inside=None, lamps=(), gloss=1.0, colour="texture.png", high=1080, **surface):
    name, folder = folder, Path(__file__).parent / folder
    words = json.loads((folder / "words.json").read_text()) if (folder / "words.json").exists() else {}
    rough = GLOSS[words.get("gloss", "dull")] if rough is None else rough
    d = np.load(folder / "thing.npz")
    uv = np.stack([d["uv"][:, 0], 1 - d["uv"][:, 1]], 1)
    look, parts = dict(roughness=rough) | (dict(metalness=1.0) if words.get("metal") else {}), list(json.loads((folder / "parts.json").read_text())) if (folder / "parts.json").exists() else []
    shines = {k: v for k, w in enumerate(parts) for said, v in (SHINES | (shine or {})).items() if said in w and (folder / f"part-{k}.png").exists()}
    if shines or (folder / "gloss.png").exists():
        paper = pixels(f"{name}/gloss.png")[..., 0] / 255. if (folder / "gloss.png").exists() else float(rough)
        for k, v in shines.items():
            paper = paper * (v / np.maximum(paper, .01)) ** (pixels(f"{name}/part-{k}.png")[..., 0] / 255.)
        look["roughness"] = P.ImagePaint(np.repeat((255 * paper).astype(np.uint8)[..., None], 3, 2))
    if inside:  # how far round light reaches in it, by colour
        look = dict(material=P.ShaderMaterial("made.slang", "Juicy", colour=f"{name}/{colour}", rough=float(rough), far=tuple(inside), shine=1.0, lamps=list(lamps)))
    else:
        look["color"] = P.ImagePaint(f"{name}/{colour}" if deep == 1 else (255 * (pixels(f"{name}/{colour}") / 255.) ** deep).astype(np.uint8))
    c = np.load(folder / "coat.npz") if coat and (folder / "coat.npz").exists() else None
    relief *= .2 if words.get("metal") else float(np.clip((rough - .1) / .25, 0, 1))  # what is polished has none; a metal shows by nothing else
    if c is None and relief and (folder / "relief.png").exists():
        look["normal"] = P.ImagePaint(pixels(f"{name}/relief.png") if relief == 1 else (255 * steeper(pixels(f"{name}/relief.png") / 127.5 - 1, relief) + .5).astype(np.uint8))
    form = dict(d if c is None else c)  # the form under a coat is calmer
    form["normals"] = np.where(np.linalg.norm(form["normals"], axis=1, keepdims=True) > .5, form["normals"], (0, 0, 1.0))
    if words.get("kind") != "animal" and c is None:  # it lies as it would come to rest
        from glbs import rests
        turn = rests(form["points"][np.unique(d["faces"])])
        form["points"], form["normals"] = form["points"] @ turn.T, form["normals"] @ turn.T
    places, balls = form["points"], []
    for e in json.loads((folder / "eyes.json").read_text()) if (folder / "eyes.json").exists() and not inside else ():
        places, ball = eye(places, height=height, **e)
        balls.append(ball)
    skin = P.Mesh(places * height, d["faces"], normals=form["normals"], uvs=uv, **look | surface)
    down = height * float(form["points"][np.unique(d["faces"])][:, 2].min())  # it stands on its lowest point
    if c is None:
        return P.Group(skin, *balls).shift((0, 0, -down))
    if "along" in c.files:
        many = min(len(c["size"]), int(len(c["size"]) * min(1.0, float(np.median(c["size"])) * seen * high / 6)))  # one of six pixels at least
        points, faces = leaf()
        wear = lambda r: P.Mesh(points, faces, double_sided=True, material=P.ShaderMaterial("made.slang", "Leaf", colour=f"{name}/{colour}", at0=(r.u0, r.u1), along=(r.v0, r.v1), across=(r.w0, r.w1),  # noqa: E731
                                                                                            skin=(r.n0, r.n1, r.n2), rough=rough, deep=float(deep), own=.55))
        up = lambda x, v, i: 1 - x if (v, i) == ("uv", 1) else -x if i == 1 and v != "skin" else x  # the engine's v runs upwards  # noqa: E731
        rows = P.Rows(place=c["place"][:many] * height, turn=c["turn"][:many], size=c["size"][:many] * height,
                      **{f"{n}{i}": up(c[v][:many, i], v, i) for n, v, w in (("u", "uv", 2), ("v", "along", 2), ("w", "across", 2), ("n", "skin", 3)) for i in range(w)})
        print(f"{folder.name}: {many} leaves")
        return P.Group(skin, *balls, P.Copies(wear, rows)).shift((0, 0, -down))
    if os.environ.get("STRANDS", "1") == "1":  # as a body of strands, all of them
        z = np.load(folder / os.environ.get("COAT_FILE", "strands-as-timed.npz"))
        lin = lambda v: np.where(v <= .04045, v / 12.92, ((np.maximum(v, 0) + .055) / 1.055) ** 2.4) ** deep  # noqa: E731
        shown = lambda v: np.where(v <= .0031308, v * 12.92, 1.055 * np.maximum(v, 1e-9) ** (1 / 2.4) - .055).clip(0, 1)  # noqa: E731
        r = z[os.environ.get("RADIUS", "radius")] * height * float(os.environ.get("THICKER", "1"))
        return P.Group(skin, *balls, P.Strands(z["points"] * height, radius=r, color=shown(lin(z["color"])), tip_color=shown(lin(z["tip_color"])), roughness=float(os.environ.get("HAIR_ROUGH", ".3")), ground=z["ground"])).shift((0, 0, -down))
    own = 2 * thick * seen * high  # pixels
    wider = max(1.0, .7 / own)
    many = int(len(c["size"]) / wider)
    long = c["size"][:many]
    kind = np.round(np.log2(long / long.min()) * 1.5).astype(int)  # a shape for each length, for hair is as thick where it is short
    print(f"{folder.name}: {many} strands of {len(c['size'])}, {wider:.2f} times as wide, {kind.max() + 1} shapes")
    coats = []
    for k in np.unique(kind):
        one = np.flatnonzero(kind == k)
        points, faces, uv = strand(thin=min(thick * wider / float(np.median(long[one])), .2), points=7 if wider < 2 else 4)
        kind_of = (lambda **k: P.ShaderMaterial("made.slang", "Fur", gloss=gloss, through=.5, lamps=list(lamps), **k)) if lamps else (lambda **k: P.ShaderMaterial("made.slang", "Hair", rough=.5, own=.45, **k))
        hair = lambda r, points=points, faces=faces, uv=uv: P.Mesh(points, faces, uvs=uv, material=kind_of(root=(r.a0, r.a1, r.a2), tip=(r.b0, r.b1, r.b2), skin=(r.n0, r.n1, r.n2)))  # noqa: E731
        rows = P.Rows(place=c["place"][one] * height, turn=c["turn"][one], size=c["size"][one] * height,
                      **{f"{n}{i}": c[v][one, i] if n == "n" else c[v][one, i] ** deep for n, v in (("a", "root"), ("b", "tip"), ("n", "skin")) for i in range(3)})
        coats.append(P.Copies(hair, rows))
    return P.Group(skin, *balls, *coats).shift((0, 0, -down))
