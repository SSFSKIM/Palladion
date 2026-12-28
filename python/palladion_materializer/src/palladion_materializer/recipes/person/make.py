"""The recipe ``person``: somebody good enough for a close shot, who acts.

The body is that of a mesh on bones, as the recipe ``figure`` reads it. Its face is too small a part of it to hold from near, so the head
is that of a second mesh, made from a picture of the face alone: our plain face, whose lids close and whose lips meet, laid on it
(``head.py``), with eyes, teeth and a tongue (``within.py``), and the whole set on the neck (``whole.py``). Where no face can be laid on, the
person is as ``figure`` gives one, and the result says what it lacks."""

from __future__ import annotations

from dataclasses import replace
from importlib.metadata import version

import numpy as np

from ... import bodies, standin_figures
from ...formats.recipes import FACE_LEAST
from .. import Job, NotMade, bones, figure, thing, thin
from ..clean import places
from ..colour import lab
from ..glb import Glb, Unread
from ..rays import unit
from . import detect, head, marks, neck, paint, plain, wears, whole, within
from .stuffs import Shot
from .surface import OURS, Near, Nothing, Surface, calmed, combed, normals, outside, pictures, read, trued

#: How the triangles are shared out, in thousandths; what lies in a face is small, and its edges show.
SHARES = {"body": 430, "neck": 50, "head": 205, "face": 235, "teeth": 60, "tongue": 8, "glasses": 30}
#: Those that are skin and what is worn, each with a picture of its own, and how large that is; one goes on under another's edge.
SKINS = {"body": 1, "neck": 2, "head": 1, "face": 1}
NEAR = 24_000  # triangles from which somebody is seen near enough for every lash
CLEAR = ("left cornea", "right cornea")
ROUGH = {"face": .52, "head": .62, "teeth": .28, "tongue": .35, "lashes": .7, "eye": .22, "cornea": .1, "glasses": .35}


def make(job: Job) -> dict:
    ask = thing.asked(job.parameters)
    if ask.setdefault("colours", "picture") not in ("picture", "led", "own"):
        raise NotMade(f"colours is {ask['colours']!r}, and may be picture, led, own")
    keeps, leads = ask["colours"] != "picture", ask["colours"] != "own"
    most = job.form["limits"]["triangles"]
    if not any(r == "near" for r, _ in job.inputs):
        return _as_figure(job, "there is no picture of the face from near")
    if most < FACE_LEAST:
        return _as_figure(job, f"{most} triangles are too few for one, which takes {FACE_LEAST} at least")
    if any(p.get("moves") for p in job.form["parts"]):
        return _as_figure(job, "a part of it is to be moved by itself, and head and body are made one here")
    said: list[str] = []
    log = said.append
    try:
        for role in ("mesh", "near"):
            if why := _more(Glb.read(job.input(role))):
                return _as_figure(job, f"{'its mesh' if role == 'mesh' else 'the mesh of its head'} has {why}, which one skin made of head and body doesn't carry")
        close = read(job.input("near"))
        its = marks.found(close)
        if its is None:
            return _as_figure(job, "no face was found on the mesh of its head")
        g = Glb.read(job.input("mesh"))
        if not g.doc.get("skins"):
            raise NotMade("the mesh has no bones: a person comes from a skeleton step")
        figure._stood(g, _alone(job.form), ask, "person")
        body, tree = _body(g)
    except Unread as e:
        raise NotMade(f"the mesh {e}") from None
    except bones.NotFound as e:
        raise NotMade(f"its bones can't be told apart: {e}", unfit="mesh") from None
    there = marks.found(body, _about(body, tree))
    if there is None:
        return _as_figure(job, "no face was found on the body")
    pictures = {r: _picture(job, r) for r in ("near_picture", "picture")}
    own, light = {}, []  # and their colours without light
    for role, its_unlit, called in (("picture", "unlit", "of the whole"), ("near_picture", "near_unlit", "of the head")):
        own[role], how = paint.unlit(pictures[role], _picture(job, its_unlit))
        light += [f"{called}, {how}"] if how else []
    shown, shots = None, [None, None]
    if (p := pictures["near_picture"]) is not None and (seen := detect.face(p)) is not None:
        its, seen = paint.together(its, p, seen)
        shown, to = (p, seen, own["near_picture"]), paint.between(its.pixels, seen)
        shots[0] = Shot(its.view, to, p, 1.0)
        if leads:
            close = paint.as_in_picture(close, its.view, shown[2], to, lambda t: log(f"of the head, {t}"))
    if (p := pictures["picture"]) is not None and (seen := detect.face(p)) is not None:
        low, high = body.points.min(0), body.points.max(0)
        v = whole.View([body], (low + high) / 2, 1.06 * float((high - low)[[0, 2]].max()), 900)
        to = paint.nearer(v, p, paint.between(v.pixels(there.at), seen))
        shots[1] = Shot(v, to, p, 1.0)
        if leads:
            body = paint.as_in_picture(body, v, own["picture"], to, lambda t: log(f"of the body, {t}"))
    body, tree, there, was = _upright(body, tree, there, log)
    shots[1] = None if shots[1] is None else replace(shots[1], back=was)
    k, r, t = whole.laid_over(close, its, body, there, log)
    go = lambda x: k * x @ r.T + t  # noqa: E731
    close, its = replace(close, points=go(close.points)), its.moved(go, lambda y: (y - t) @ r / k)

    try:
        h, inside, frame = faced(close, its, shown, log, most >= NEAR, keeps)
    except Nothing as e:
        return _as_figure(job, str(e))
    tone, top = head.Skin(h.whole, its), tree.names.index("head")
    shots[0] = None if shots[0] is None else replace(shots[0], back=its.back)
    try:
        skin, rest, ours, body, joint = neck.joined(h, body, tree, shots, log)
    except Nothing as e:
        return _as_figure(job, str(e))

    rest = outside(rest, skin)
    ear = np.min([np.abs(rest.points - its.at[i]).max(1) for i in (234, 454)], 0) < .45 * its.wide
    rest = combed(rest, its.wide, ~ear | (tone.of(lab(rest.colours)) < .5))
    rest = calmed(rest, 1 - tone.of(lab(rest.colours)))
    parts = {"body": _dull(outside(body), tone), "neck": _dull(ours, tone), "head": _dull(rest, tone), "face": skin, **inside.meshes}
    if frame is not None:
        parts["glasses"] = frame
    for side, ball in zip(plain.SIDES, inside.balls):
        name = f"{side}Eye"
        if name not in tree.names:
            tree.names.append(name), tree.parents.append(top)
            tree.places = np.vstack([tree.places, ball.middle])
        tree.places[tree.names.index(name)] = ball.middle
    for n, s in parts.items():
        s.bones = np.zeros((len(s.points), 0)) if s.bones is None else s.bones
        wide = np.zeros((len(s.points), len(tree.names)))
        wide[:, :s.bones.shape[1]] = s.bones
        eye = next((f"{side}Eye" for side in plain.SIDES if n.startswith(side)), None)
        if eye or not s.bones.shape[1]:
            wide[:, tree.names.index(eye or "head")] = 1
        for name in ("leftEye", "rightEye"):  # what a rigger let an eye move goes with the head
            if not eye:
                i = tree.names.index(name)
                wide[:, top], wide[:, i] = wide[:, top] + wide[:, i], 0
        s.bones = wide
    few = shared(parts, most, held(parts, its.wide, h.lids))
    # Hair that was made twice isn't as high both times: what is left of all of it takes the room that was asked for, once, at the end.
    k, base = fitted([s.points[few[n][0] if n in few else s.faces] for n, s in parts.items()], job.form)
    origin = np.array(standin_figures.origin(job.form))
    by = lambda x: (x - base) * k - origin  # noqa: E731
    parts = {n: replace(s, points=by(s.points), shapes={m: d * k for m, d in s.shapes.items()}) for n, s in parts.items()}
    tree.places, its = by(tree.places), its.moved(by, its.back)
    inside.balls = [replace(b, middle=by(b.middle), size=b.size * k) for b in inside.balls]
    g = _file(parts, {n: (faces, far * k) for n, (faces, far) in few.items()}, tree, h.under, job.form, origin, log)
    g.compact(job.signs, painted={*SKINS, "glasses"})  # the neck and the arms of glasses take their colours from those pictures too
    (job.out / "figure.glb").write_bytes(g.bytes())
    card = _card(inside, its, tree, parts["head"])
    (job.out / "card.toml").write_text(bodies.toml(card, "Measured on this person: a line in metres is where it is at rest, x to its left, y behind it, z up."))
    return {"main": "figure.glb",
            "files": [{"path": "figure.glb", "role": "model", "media_type": "model/gltf-binary"}, {"path": "card.toml", "role": "card", "media_type": "application/toml"}],
            "tools": {**thing.tools(), "ai-edge-litert": version("ai-edge-litert"), "marks": "sha256:" + detect.FILES["face"].sha256, "face": "; ".join(said),
                      **({"picture": "; ".join(light)} if light else {})}}


def faced(close: Surface, its: marks.Marks, shown: tuple | None, log, fine: bool = True, keeps: bool = False) -> tuple[head.Head, within.Within, Surface | None]:
    """A generated head with a face that acts, what lies inside that, and its glasses. ``shown``: the picture that it was made from, the marks there, and its
    colours without light. ``keeps``: nothing is painted on the head."""
    face, frame, picture = plain.Face(), None, None if shown is None else shown[0]
    worn = wears.glasses(close, its, head.Skin(close, its).much, log)
    if shown is not None:
        shown = paint.Shown(its, *shown, None if worn is None else worn.which)
        if keeps:  # its eyes and marks alone hold
            shown.good, shown.clear, shown.stuffs = 0 * shown.good, 0 * shown.good, []
    if worn is not None:
        frame = worn.frame if shown is None else wears.coloured(worn.frame, paint.worn(worn.as_made, shown, over=True), head.Skin(close, its).tone)
        close = wears.off(close, worn.which, its)
    close = close if shown is None else paint.worn(close, shown, log)
    h = head.headed(face, close, its, log, shown, frame)
    frame = None if frame is None else wears.before(frame, h.face, its)
    return h, within.filled_in(face, h, picture, log, fine), frame


def _dull(s: Surface, tone: head.Skin) -> Surface:
    """A generator that knows nothing of how rough things are says the same of all, and cloth shines like leather: then skin is as skin is, and the rest dull."""
    rough = s.pictures.get("rough")
    if rough is not None and np.ptp(np.percentile(rough, (3, 97))) > 20:
        return s
    im = s.pictures["colour"]
    skin = np.concatenate([tone.of(lab(rows / 255)) for rows in np.array_split(im, 16)])
    return replace(s, pictures={**s.pictures, "rough": np.round(255 * (.88 - .34 * skin)).astype("u1")})


def _as_figure(job: Job, why: str) -> dict:
    """What it is without a face that acts. Its colours are still those that were asked for: only ``picture`` has one laid on them. (``led`` goes by a face,
    of which there is none, so it paints nothing either.)"""
    if job.parameters.get("colours", "picture") != "picture":
        job = replace(job, inputs=tuple((r, p) for r, p in job.inputs if r not in ("picture", "unlit")))
    made = figure.make(job)
    return {**made, "tools": {**made["tools"], "face": f"it has none that acts: {why}"}}


def _picture(job: Job, role: str) -> np.ndarray | None:
    from PIL import Image

    if not any(r == role for r, _ in job.inputs):
        return None
    with Image.open(job.input(role)) as im:
        return np.asarray(im.convert("RGB"))


def _alone(form) -> dict:
    """The form without its places, standing on the ground, whose middle a person's stand-in has its origin about."""
    parts = [p for p in form["parts"] if "box" not in p or p["box"][0] != p["box"][1]]
    return {**form, "parts": parts or [{"name": "body"}], "origin": "ground" if form["origin"].startswith("part:") else form["origin"]}


def _more(g: Glb) -> str | None:
    """What a mesh has that a generator's hasn't and that the join would lose."""
    its = [p for m in g.doc["meshes"] for p in m["primitives"]]
    if len({p.get("material") for p in its}) > 1:
        return "several materials"
    return "shapes of its own" if any(p.get("targets") for p in its) else None


def _body(g: Glb) -> tuple[Surface, bones.Named]:
    """The body as one skin on bones that have names, its hips over the middle of the ground."""
    pieces, tree, called = figure._read(g)
    its = bones.person(tree, called)
    aside = its.places[its.names.index("hips")] * (1, 1, 0)
    its.places = its.places - aside
    pieces = [p._replace(points=p.points - aside) for p in pieces]
    figure._tidied(its, pieces, "person")
    points, faces = figure._whole(pieces)
    uv = np.concatenate([(g.table(p.primitive["attributes"]["TEXCOORD_0"]).astype(float) if "TEXCOORD_0" in p.primitive["attributes"] else np.zeros((len(p.points), 2)))[p.faces] for p in pieces])
    one = places(points)
    _, first = np.unique(one, return_index=True)
    count = np.bincount(one)
    weights = np.stack([np.bincount(one, its.weights[:, k]) for k in range(its.weights.shape[1])], 1) / count[:, None]
    faces = one[faces]
    s = Surface(points[first], faces, uv, pictures(g, pieces[0].primitive.get("material")), weights)
    return s.only((faces[:, 0] != faces[:, 1]) & (faces[:, 1] != faces[:, 2]) & (faces[:, 2] != faces[:, 0])), its


def _upright(body: Surface, tree: bones.Named, there: marks.Marks, log) -> tuple:
    """Somebody whose soles lie flat on the ground: a generator may give one who leans, stiff, on the toes. All of it is turned about the line from side to
    side, with its bones, and what bends in it stays bent; also what brings its places back to where they were. Where no soles are seen it stays."""
    if (lean := _lean(body, tree)) is None or abs(lean) < np.radians(1.5):
        return body, tree, there, lambda x: x
    c, s = np.cos(lean), np.sin(lean)
    r = np.array([[1, 0, 0], [0, c, s], [0, -s, c]])
    turned = body.points @ r.T
    by = np.array([0, *(-tree.places[tree.names.index("hips")] @ r.T)[1:2], body.points[:, 2].min() - turned[:, 2].min()])
    go = lambda x: x @ r.T + by  # noqa: E731
    back = lambda x: (x - by) @ r  # noqa: E731
    tree.places = go(tree.places)
    log(f"it leaned by {abs(np.degrees(lean)):.0f} degrees {'forward' if lean > 0 else 'back'}, soles and all, and was turned upright")
    return replace(body, points=go(body.points)), tree, there.moved(go, back), back


def _lean(body: Surface, tree: bones.Named) -> float | None:
    """How far somebody's soles lean forward: the way from under the heel to under the ball of each foot, whatever is between, as an angle."""
    from scipy.spatial import ConvexHull, QhullError

    out, tall = [], float(np.ptp(body.points[:, 2]))
    for side in plain.SIDES:
        its = [tree.names.index(n) for n in (f"{side}Foot", f"{side}Toes") if n in tree.names]
        x = body.points[body.bones[:, its].sum(1) > .5][:, 1:]
        if len(x) < 30 or np.ptp(x[:, 0]) < .06 * tall:  # none, or under a skirt
            return None
        try:
            p = x[ConvexHull(x).vertices]
        except QhullError:  # all of it in one line
            return None
        d = np.roll(p, -1, 0) - p
        under = d[:, 0] > 0  # the hull goes round against the clock: its lower side from before to behind
        i = np.flatnonzero(under)[np.argmax(d[under, 0])]
        if d[i, 0] < .45 * np.ptp(x[:, 0]):  # no two places far enough apart that touch the ground
            return None
        out.append(np.arctan2(d[i, 1], d[i, 0]))
    return float(np.mean(out)) if abs(out[0] - out[1]) < np.radians(8) and max(map(abs, out)) < np.radians(35) else None


def _about(body: Surface, tree: bones.Named) -> tuple:
    """Where the face of a body is, and how wide a picture of it is to be."""
    of = body.points[body.bones[:, tree.names.index("head")] > .6]
    if len(of) < 50:
        return None
    low, high = np.percentile(of, 1, axis=0), np.percentile(of, 99, axis=0)
    return (low + high) / 2, 1.5 * float((high - low)[2])


# -- its size --------------------------------------------------------------------------------------------------------------
def held(parts: dict[str, Surface], wide: float, lids: np.ndarray) -> dict[str, np.ndarray]:
    """The points that stay however few triangles are left: where one skin goes on under the edge of another, or a gap opens between them; and the
    edges of the lids (``lids``, points of the face), which shut only as they were made."""
    skins, out = [n for n in SKINS if n in parts], {}
    for n in skins:
        s = parts[n]
        rim = _rim(s)
        near = [Near(o.points, o.faces) for o in (parts[m] for m in skins if m != n)]
        far = np.min([np.linalg.norm(o.at(o.points, o(s.points[rim], among=6)) - s.points[rim], axis=1) for o in near], 0) if len(rim) and near else np.zeros(0)
        out[n] = np.zeros(len(s.points), bool)
        rim = rim[:len(far)][far < .015 * wide]
        out[n][rim[np.unique(np.round(s.points[rim] / (.04 * wide)), axis=0, return_index=True)[1]]] = True  # one here and there: they lie further over one another than an edge bends between
    out["face"] |= lids
    return out


def _rim(s: Surface) -> np.ndarray:
    two, times = np.unique(np.sort(np.concatenate([s.faces[:, [i, (i + 1) % 3]] for i in range(3)]), 1), axis=0, return_counts=True)
    return np.unique(two[times == 1])


def shared(parts: dict[str, Surface], most: int, stays: dict[str, np.ndarray]) -> dict[str, tuple[np.ndarray, float]]:
    """The parts of ``SHARES`` within ``most`` triangles, all of them counted: which are left of each, and how far it strays. What one can't do with less than
    is taken from the others."""
    left, shares = most - sum(len(s.faces) for n, s in parts.items() if n not in SHARES), {n: v for n, v in SHARES.items() if n in parts}
    wants, out = {n: v * left // sum(shares.values()) for n, v in shares.items()}, {}
    for _ in range(8):
        for n, many in wants.items():
            if n not in out or len(out[n][0]) > many:
                s = parts[n]
                out[n] = thinned(s, many, n in ("head", "face", "neck"), stays.get(n)) if len(s.faces) > many else (s.faces, 0.0)
        over = sum(len(f) for f, _ in out.values()) - left
        if not all(len(f) for f, _ in out.values()):  # so few that something went as a whole
            break
        if over <= 0:
            return out
        may = {n: shares[n] for n in out if len(out[n][0]) <= wants[n]}
        wants = {n: min(w, len(out[n][0])) - (-(-over * may[n] // sum(may.values())) if n in may else 0) for n, w in wants.items()}
        if not may or min(wants.values()) < 12:
            break
    raise NotMade(f"it can't be thinned to {most} triangles with a face that acts: ask for limits= of {max(most + over, FACE_LEAST)} or more")


def fitted(corners: list[np.ndarray], form) -> tuple[float, np.ndarray]:
    """How many times as large all of it is made, and the place that comes to lie where the form has its origin: under or over the hips, which stand
    at the middle."""
    low, high = (f([f(c.reshape(-1, 3), 0) for c in corners], 0) for f in (np.min, np.max))
    k = min(float(form["extent"][i]) / (high - low)[i] for i in ((0, 1, 2) if form["exact"] == "room" else ("xyz".index(form["exact"]),)))
    return k, np.array([0, 0, {"top": high[2], "middle": (low[2] + high[2]) / 2}.get(form["origin"], low[2])])


# -- the file ---------------------------------------------------------------------------------------------------------------
def _file(parts: dict[str, Surface], few: dict[str, tuple[np.ndarray, float]], its: bones.Named, under: np.ndarray, form, origin: np.ndarray, log) -> Glb:
    """The parts as one file, each laid flat anew over those of its triangles that are left (``few``), and painted from itself as it was."""
    size, count = form["limits"]["picture"], 0
    nodes = [{"name": n, "translation": [round(float(v), 6) + 0.0 for v in OURS.T @ (its.places[i] - (its.places[p] if p >= 0 else 0))]} for i, (n, p) in enumerate(zip(its.names, its.parents))]
    for i, p in enumerate(its.parents):
        if p >= 0:
            nodes[p].setdefault("children", []).append(i)
    g = Glb({"asset": {"version": "2.0", "generator": "palladion"}, "buffers": [{"byteLength": 0}], "bufferViews": [], "accessors": [], "meshes": [], "materials": [], "nodes": nodes}, b"")
    back = np.repeat(np.eye(4)[None], len(nodes), 0)
    back[:, :3, 3] = -its.places @ OURS
    g.doc["accessors"].append({"bufferView": g.hold(back.transpose(0, 2, 1).astype("<f4").tobytes()), "componentType": 5126, "count": len(nodes), "type": "MAT4"})
    g.doc["skins"] = [{"joints": list(range(len(nodes))), "inverseBindMatrices": 0}]
    roots, before, facing = [i for i, p in enumerate(its.parents) if p < 0], sum(len(s.faces) for s in parts.values()), _facing(parts, under)
    for n, s in parts.items():
        first = _placed(g, n, s, facing[n])
        p = next(q for q in thin.pieces(g) if q.drawn.primitive is g.doc["meshes"][-1]["primitives"][0])
        got, strayed = few.get(n, (s.faces, 0.0))
        whole_ = n in SKINS
        if len(got) < len(s.faces) or whole_:
            its_faces = np.arange(3 * len(s.faces)).reshape(-1, 3)
            thin.laid_anew(g, [(p, its_faces, np.zeros(len(s.faces), bool), np.zeros(len(s.faces), bool), first[got])], p.material, max(size // SKINS.get(n, 4), 4), strayed, whole_, np.radians(70))
        count += len(got)
        roots.append(len(g.doc["nodes"]) - 1)
    g.doc["scenes"], g.doc["scene"] = [{"nodes": roots}], 0
    for p in form["parts"]:
        if "box" in p and p["box"][0] == p["box"][1]:  # a place with a name
            roots.append(len(g.doc["nodes"]))
            g.doc["nodes"].append({"name": p["name"], "translation": [round(float(v), 6) + 0.0 for v in OURS.T @ (np.array([float(v) for v in p["box"][0]]) - origin)]})
    g.doc["extensionsUsed"] = [*g.doc.get("extensionsUsed", ()), "VRMC_vrm"]
    g.doc["extensions"] = {**g.doc.get("extensions", {}), "VRMC_vrm": {
        "specVersion": "1.0", "meta": {"name": form["parts"][0]["name"], "version": "1", "authors": ["generated"], "licenseUrl": "https://vrm.dev/licenses/1.0/"},
        "humanoid": {"humanBones": {n: {"node": i} for i, n in enumerate(its.names)}}}}
    thin.pictures_within(g, size)
    log(f"{before} triangles to {count}")
    return g


def thinned(s: Surface, many: int, still: bool, stays: np.ndarray | None = None) -> tuple[np.ndarray, float]:
    """Fewer triangles over the same points; where bones or shapes take two points apart the surface bends. ``still``: its whole edge stays, where that
    takes few of them; ``stays``: the points that do whatever comes."""
    from .. import meshopt

    size = float(np.linalg.norm(np.ptp(s.points, axis=0)))
    extra = [s.bones @ (np.random.default_rng(1).normal(size=(s.bones.shape[1], 6)) / 6 ** .5) * size * .04]
    if s.shapes:
        extra.append(thin._spread_out(np.concatenate(list(s.shapes.values()), 1), 8) * .7)
    aim, still = many, still and 5 * len(_rim(s)) < many
    for _ in range(5):
        got, strayed = meshopt.thinned(s.points, s.faces, aim, attributes=np.concatenate(extra, 1), still=stays, options=meshopt.REGULARIZE_LIGHT | (meshopt.LOCK_BORDER if still else meshopt.PRUNE))
        if len(got) <= many:
            break
        aim, still = int(aim * .9 * many / len(got)), still and len(got) < 1.5 * many
    return got, strayed


def _facing(parts: dict[str, Surface], under: np.ndarray) -> dict[str, np.ndarray]:
    """Which way each point looks; where what stays of the head ends on another skin as that does there, or a lamp from aside draws the line between them.
    ``under``: which points of the face lie under the head. How it dips there isn't seen, nor is it on that line."""
    out = {n: normals(s.points, s.faces) for n, s in parts.items()}
    if (s := parts.get("face")) is not None:
        out["face"] = np.where(under[:, None], out["face"], normals(s.points, s.faces[~under[s.faces].any(1)]))
    if (s := parts.get("head")) is not None:
        rim = _rim(s)
        for n in ("neck", "face"):
            if n in parts and len(rim):
                near = Near(parts[n].points, parts[n].faces)
                at = near(s.points[rim], among=6)
                on = np.linalg.norm(near.at(parts[n].points, at) - s.points[rim], axis=1) < 1e-3 * float(np.ptp(s.points[:, 0]))
                out["head"][rim[on]] = unit(near.at(out[n], at))[on]
    return out


def _placed(g: Glb, name: str, s: Surface, n: np.ndarray) -> np.ndarray:
    """A surface as a mesh of the file, each corner a point of its own; one corner's number for each of its points. ``n``: which way these look."""
    of = s.faces.ravel()
    order = np.argsort(-s.bones, 1, kind="stable")[:, :4]
    share = np.take_along_axis(s.bones, order, 1)
    share = np.where(share < .004, 0, share)
    share = share / np.maximum(share.sum(1, keepdims=True), 1e-12)
    order = np.where(share > 0, order, 0)
    a = {"POSITION": g.put((s.points @ OURS)[of].astype("<f4")), "NORMAL": g.put((n @ OURS)[of].astype("<f4")), "TEXCOORD_0": g.put(s.uv.reshape(-1, 2).astype("<f4")),
         "JOINTS_0": g.put(order[of].astype("<u2")), "WEIGHTS_0": g.put(share[of].astype("<f4"))}
    q = {"attributes": a, "indices": g.put(np.arange(len(of), dtype="<u4"), corners=True), "material": len(g.doc["materials"]), "mode": 4}
    mesh = {"name": name, "primitives": [q]}
    if s.shapes:
        q["targets"] = [{"POSITION": g.put((d @ OURS)[of].astype("<f4"))} for d in s.shapes.values()]
        mesh["extras"] = {"targetNames": list(s.shapes), "halfway": {n: n[:-4] for n in s.shapes if n.endswith(".mid")}}
    m = {"name": name, "pbrMetallicRoughness": {"metallicFactor": 0.0, "roughnessFactor": next((r for k, r in ROUGH.items() if name.endswith(k)), .8)}}
    if s.pictures["colour"].shape[0] > 8:
        m["pbrMetallicRoughness"]["baseColorTexture"] = {"index": _picture_of(g, s.pictures["colour"], name)}
    else:
        c = s.pictures["colour"][0, 0] / 255
        m["pbrMetallicRoughness"]["baseColorFactor"] = [*(round(float(v), 5) for v in np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)), 1.0]
    if "rough" in s.pictures:
        rough = s.pictures["rough"]
        m["pbrMetallicRoughness"] |= {"metallicRoughnessTexture": {"index": _picture_of(g, np.stack([rough * 0, rough, rough * 0], -1), name + " rough")}, "roughnessFactor": 1.0}
    if "relief" in s.pictures and name in ("body", "head"):  # what a generator has beyond its own triangles: a weave; pores, by half, for the face beside them has none
        m["normalTexture"] = {"index": _picture_of(g, trued(s.pictures["relief"]), name + " relief"), "scale": 1.0 if name == "body" else .5}
    if name == "lashes" or name in SKINS:  # and nobody sees through a sleeve, a collar or a lock of hair from behind
        m["doubleSided"] = True
    if name in CLEAR:
        m |= {"alphaMode": "BLEND"}
        m["pbrMetallicRoughness"]["baseColorFactor"] = [1.0, 1.0, 1.0, .04]
    g.doc["materials"].append(m)
    g.doc["meshes"].append(mesh)
    g.doc["nodes"].append({"name": name, "mesh": len(g.doc["meshes"]) - 1, "skin": 0})
    g.doc["scenes"], g.doc["scene"] = [{"nodes": [*(i for i in range(len(g.doc["nodes"])) if not any(i in x.get("children", ()) for x in g.doc["nodes"]))]}], 0
    first = np.zeros(len(s.points), int)
    first[of[::-1]] = np.arange(len(of))[::-1]
    return first


def _picture_of(g: Glb, pixels: np.ndarray, name: str) -> int:
    from ..bake import written

    d = g.doc
    d.setdefault("images", []).append({"bufferView": g.hold(written(pixels)), "mimeType": "image/png", "name": name})
    d.setdefault("samplers", []).append({"magFilter": 9729, "minFilter": 9987, "wrapS": 33071, "wrapT": 33071})
    d.setdefault("textures", []).append({"source": len(d["images"]) - 1, "sampler": len(d["samplers"]) - 1})
    return len(d["textures"]) - 1


# -- the card ---------------------------------------------------------------------------------------------------------------
def _card(inside: within.Within, its: marks.Marks, tree: bones.Named, rest: Surface) -> dict:
    """What the names of its bones and shapes don't say: which meshes are clear, what lies in the mouth, where a hand goes to its face."""
    put = lambda i, out=.0, name="head": [name, *(round(float(v), 4) + 0.0 for v in np.atleast_2d(its.at[i]).mean(0) - (0, out, 0))]  # noqa: E731
    left, right = inside.balls
    eye = lambda n, b: [n, *(round(float(v), 4) + 0.0 for v in b.middle)]  # noqa: E731
    size = (left.size + right.size) / 2
    middle = (left.middle + right.middle) / 2
    chest = next(b for b in ("upperChest", "chest", "spine") if b in tree.names)
    ears = {f"{side} ear": ["head", *(round(float(v), 4) + 0.0 for v in p)] for side, p in _ears(its, rest).items()}
    shoulders = ["*Shoulder ~turn.y -.03"] if {"leftShoulder", "rightShoulder"} <= set(tree.names) else []
    return {"breath": [f"{chest} turn.x -.025", *shoulders], "clear": list(CLEAR), "inside": ["teeth", "tongue"], "face_middle": [round(float(v), 4) + 0.0 for v in (middle[0], middle[1] + .03 * its.wide / .16, its.at[4, 2])],
            "eyes": {"left": eye("leftEye", left), "right": eye("rightEye", right), "reach": [28, 20, 24], "moves": 1.0, "glint": ["*Eye", round(size * 1.05, 5), round(size * .10, 5)]},
            "places": {"mouth": put([13, 14], .003), "chin": put([152, 175], .003), "forehead": put([151, 9], .004), "left cheek": put([425, 411], .003), "right cheek": put([205, 187], .003), **ears},
            "face": {"browInnerLift": ["key:browInnerUp 1"], "mouthNarrow": ["key:mouthPucker .5"], "browIn": ["key:browDown* .4"], "mouthRollOut": ["key:mouthRollOut .625"]}}


def _ears(its: marks.Marks, rest: Surface) -> dict[str, np.ndarray]:
    """Where a hand goes to an ear: to what stands out farthest beside the head from the height of the eyes to a little below, drawn in a bit."""
    p, out = rest.points, {}
    eyes, middle = its.at[[33, 263], 2].mean(), its.at[[33, 263], 0].mean()
    some = p[(p[:, 2] < eyes) & (p[:, 2] > eyes - .25 * its.wide) & (np.abs(p[:, 1] - its.at[[234, 454], 1].mean()) < .35 * its.wide)]
    for side, way in (("left", 1), ("right", -1)):
        x = some[(some[:, 0] - middle) * way > .3 * its.wide]
        x = x[np.argmax((x[:, 0] - middle) * way)] if len(x) else its.at[454 if way > 0 else 234]
        out[side] = np.array([middle + .94 * (x[0] - middle), x[1], x[2]])
    return out
