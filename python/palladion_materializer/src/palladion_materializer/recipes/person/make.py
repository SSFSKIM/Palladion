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
from .. import Job, NotMade, bones, figure, thing, thin
from ..clean import places
from ..colour import lab
from ..glb import Glb, Unread
from . import detect, head, marks, paint, plain, wears, whole, within
from .surface import OURS, Surface, calmed, combed, normals, outside, read

#: How the triangles are shared out, in thousandths; what lies in a face is small, and its edges show.
SHARES = {"body": 455, "head": 215, "face": 240, "teeth": 60, "tongue": 8, "glasses": 30}
CLEAR = ("left cornea", "right cornea")
ROUGH = {"face": .52, "head": .62, "teeth": .28, "tongue": .35, "lashes": .7, "eye": .22, "cornea": .1, "glasses": .35}


def make(job: Job) -> dict:
    ask = thing.asked(job.parameters)
    if not any(r == "near" for r, _ in job.inputs):
        return _as_figure(job, "there is no picture of the face from near")
    said: list[str] = []
    log = said.append
    try:
        close = read(job.input("near"))
        its = marks.found(close)
        if its is None:
            return _as_figure(job, "no face was found on the mesh of its head")
        g = Glb.read(job.input("mesh"))
        if not g.doc.get("skins"):
            raise NotMade("the mesh has no bones: a person comes from a skeleton step")
        figure._stood(g, _alone(job.form), ask, "person")
        origin = np.array(standin_figures.origin(job.form))
        body, tree = _body(g, origin)
    except Unread as e:
        raise NotMade(f"the mesh {e}") from None
    except bones.NotFound as e:
        raise NotMade(f"its bones can't be told apart: {e}. Another seed of the skeleton may do") from None
    there = marks.found(body, _about(body, tree))
    if there is None:
        return _as_figure(job, "no face was found on the body")
    pictures = {r: _picture(job, r) for r in ("near_picture", "picture")}
    shown = None
    if (p := pictures["near_picture"]) is not None and (seen := detect.face(p)) is not None:
        its, seen = paint.together(its, p, seen)
        shown = p, seen
        close = paint.as_in_picture(close, its.view, p, paint.between(its.pixels, seen), lambda t: log(f"of the head, {t}"))
    if (p := pictures["picture"]) is not None and (seen := detect.face(p)) is not None:
        low, high = body.points.min(0), body.points.max(0)
        v = whole.View([body], (low + high) / 2, 1.06 * float((high - low)[[0, 2]].max()), 900)
        to = paint.between(v.pixels(there.at), seen)
        body = paint.as_in_picture(body, v, p, paint.nearer(v, p, to), lambda t: log(f"of the body, {t}"))
    k, r, t = whole.laid_over(close, its, body, there, log)
    go = lambda x: k * x @ r.T + t  # noqa: E731
    close, its = replace(close, points=go(close.points)), its.moved(go, lambda y: (y - t) @ r / k)

    h, inside, frame = faced(close, its, shown, log)
    tone, at = head.Skin(h.whole, its), dict(zip(tree.names, tree.places))
    necks = lambda body, log: whole.neck(h.whole, body, its, at.get("neck", at["head"] - (0, 0, .5 * its.wide)), at["head"], tone.of, log)  # noqa: E731
    bare = whole.bared(body, h.whole, its, necks(body, lambda _: None)[0], tone.of, log)
    body, (cut, far, far_body) = bare, necks(bare, log)
    top = tree.names.index("head")
    (skin, rest), body = whole.joined([h.face, h.rest], body, its, cut, far, far_body, top, lambda x, names: head.carried(h.room, its, x, names), log)

    rest = outside(rest, skin)
    ear = np.min([np.abs(rest.points - its.at[i]).max(1) for i in (234, 454)], 0) < .45 * its.wide
    rest = combed(rest, its.wide, ~ear | (tone.of(lab(rest.colours)) < .5))
    rest = calmed(rest, 1 - tone.of(lab(rest.colours)))
    parts = {"body": _dull(outside(body), tone), "head": _dull(rest, tone), "face": skin, **inside.meshes}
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
    # Hair that was made twice isn't as high both times; the form is right for the whole.
    tall = [f(f(s.points[:, 2]) for s in parts.values()) for f in (max, min)]
    k = float(job.form["extent"][2]) / (tall[0] - tall[1]) if "z" in job.form["exact"] or job.form["exact"] == "room" else 1.0
    if abs(k - 1) < .08:
        low = tall[1]
        by = lambda x: (x - origin - (0, 0, low)) * k + origin  # noqa: E731
        parts = {n: replace(s, points=by(s.points), shapes={m: d * k for m, d in s.shapes.items()}) for n, s in parts.items()}
        tree.places, its = by(tree.places), its.moved(by, its.back)
        inside.balls = [replace(b, middle=by(b.middle), size=b.size * k) for b in inside.balls]
    g = _file(parts, tree, job.form, origin, log)
    (job.out / "figure.glb").write_bytes(g.bytes())
    card = _card(h, inside, its, body, cut)
    (job.out / "card.toml").write_text(bodies.toml(card, "Measured on this person: a line in metres is where it is at rest, x to its left, y behind it, z up."))
    return {"main": "figure.glb",
            "files": [{"path": "figure.glb", "role": "model", "media_type": "model/gltf-binary"}, {"path": "card.toml", "role": "card", "media_type": "application/toml"}],
            "tools": {**thing.tools(), "ai-edge-litert": version("ai-edge-litert"), "marks": "sha256:" + detect.FILES["face"].sha256, "face": "; ".join(said)}}


def faced(close: Surface, its: marks.Marks, shown: tuple | None, log) -> tuple[head.Head, within.Within, Surface | None]:
    """A generated head with a face that acts, what lies inside that, and its glasses. ``shown``: the picture that it was made from, and the marks there."""
    face, frame, picture = plain.Face(), None, None if shown is None else shown[0]
    worn = wears.glasses(close, its, head.Skin(close, its).much, log)
    if shown is not None:
        shown = paint.Shown(its, *shown, None if worn is None else worn.which)
    if worn is not None:
        frame = worn.frame if shown is None else wears.coloured(worn.frame, paint.worn(worn.as_made, shown, over=True), head.Skin(close, its).tone)
        close = wears.off(close, worn.which, its)
    close = close if shown is None else paint.worn(close, shown, log)
    h = head.headed(face, close, its, log, shown, frame)
    frame = None if frame is None else wears.before(frame, h.face, its)
    return h, within.filled_in(face, h, picture, log), frame


def _dull(s: Surface, tone: head.Skin) -> Surface:
    """A generator that knows nothing of how rough things are says the same of all, and cloth shines like leather: then skin is as skin is, and the rest dull."""
    rough = s.pictures.get("rough")
    if rough is not None and np.ptp(np.percentile(rough, (3, 97))) > 20:
        return s
    im = s.pictures["colour"]
    skin = np.concatenate([tone.of(lab(rows / 255)) for rows in np.array_split(im, 16)])
    return replace(s, pictures={**s.pictures, "rough": np.round(255 * (.88 - .34 * skin)).astype("u1")})


def _as_figure(job: Job, why: str) -> dict:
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


def _body(g: Glb, origin: np.ndarray) -> tuple[Surface, bones.Named]:
    """The body as one skin on bones that have names, its hips over the origin."""
    pieces, tree, called = figure._read(g)
    its = bones.person(tree, called)
    aside = its.places[its.names.index("hips")] * (1, 1, 0) + origin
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
    s = Surface(points[first], faces, uv, _pictures(g, pieces[0].primitive.get("material")), weights)
    return s.only((faces[:, 0] != faces[:, 1]) & (faces[:, 1] != faces[:, 2]) & (faces[:, 2] != faces[:, 0])), its


def _pictures(g: Glb, material: int | None) -> dict[str, np.ndarray]:
    from ..bake import opened
    from ..glb import textures

    out = {}
    for name, use in textures(g.doc["materials"][material]) if material is not None else ():
        t = g.doc["textures"][use["index"]]
        source = t.get("source", next((e["source"] for e in t.get("extensions", {}).values() if "source" in e), None))
        if source is not None and name in ("baseColorTexture", "metallicRoughnessTexture"):
            p = opened(g.picture(source))
            out["colour" if name == "baseColorTexture" else "rough"] = p[..., :3] if name == "baseColorTexture" else p[..., 1]
    out.setdefault("colour", np.full((4, 4, 3), 160, "u1"))
    return out


def _about(body: Surface, tree: bones.Named) -> tuple:
    """Where the face of a body is, and how wide a picture of it is to be."""
    of = body.points[body.bones[:, tree.names.index("head")] > .6]
    if len(of) < 50:
        return None
    low, high = np.percentile(of, 1, axis=0), np.percentile(of, 99, axis=0)
    return (low + high) / 2, 1.5 * float((high - low)[2])


# -- the file ---------------------------------------------------------------------------------------------------------------
def _file(parts: dict[str, Surface], its: bones.Named, form, origin: np.ndarray, log) -> Glb:
    """The parts as one file: each thinned to its share, laid flat anew and painted from itself as it was."""
    most, size = form["limits"]["triangles"], form["limits"]["picture"]
    nodes = [{"name": n, "translation": [round(float(v), 6) + 0.0 for v in OURS.T @ (its.places[i] - (its.places[p] if p >= 0 else 0))]} for i, (n, p) in enumerate(zip(its.names, its.parents))]
    for i, p in enumerate(its.parents):
        if p >= 0:
            nodes[p].setdefault("children", []).append(i)
    g = Glb({"asset": {"version": "2.0", "generator": "palladion"}, "buffers": [{"byteLength": 0}], "bufferViews": [], "accessors": [], "meshes": [], "materials": [], "nodes": nodes}, b"")
    back = np.repeat(np.eye(4)[None], len(nodes), 0)
    back[:, :3, 3] = -its.places @ OURS
    g.doc["accessors"].append({"bufferView": g.hold(back.transpose(0, 2, 1).astype("<f4").tobytes()), "componentType": 5126, "count": len(nodes), "type": "MAT4"})
    g.doc["skins"] = [{"joints": list(range(len(nodes))), "inverseBindMatrices": 0}]
    roots, before = [i for i, p in enumerate(its.parents) if p < 0], sum(len(s.faces) for s in parts.values())
    fixed = sum(len(s.faces) for n, s in parts.items() if n not in SHARES)
    left = max(most - fixed, 0)
    if left < 4000:
        raise NotMade(f"{most} triangles are too few for a person with a face that acts: {fixed + 4000} at least, or ask for limits= of 60000")
    shares = {n: v for n, v in SHARES.items() if n in parts}
    wants, count = {n: v * left // sum(shares.values()) for n, v in shares.items()}, 0
    for n, s in parts.items():
        first = _placed(g, n, s)
        p = next(q for q in thin.pieces(g) if q.drawn.primitive is g.doc["meshes"][-1]["primitives"][0])
        many = wants.get(n, len(s.faces))
        if len(s.faces) > many or n in ("body", "head", "face"):
            got, strayed = thinned(s, many, still=n in ("head", "face"))
            its_faces = np.arange(3 * len(s.faces)).reshape(-1, 3)
            pictures = {"face": size, "body": size, "head": size}.get(n, size // 4)
            thin.laid_anew(g, [(p, its_faces, np.zeros(len(s.faces), bool), np.zeros(len(s.faces), bool), first[got])], p.material, pictures, strayed, n in ("body", "head", "face"), np.radians(70))
            count += len(got)
        else:
            count += len(s.faces)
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
    g.compact()
    log(f"{before} triangles to {count}")
    return g


def thinned(s: Surface, many: int, still: bool) -> tuple[np.ndarray, float]:
    """Fewer triangles over the same points; where bones or shapes take two points apart the surface bends. ``still``: its edge stays, for another surface lies there."""
    from .. import meshopt

    size = float(np.linalg.norm(np.ptp(s.points, axis=0)))
    extra = [s.bones @ (np.random.default_rng(1).normal(size=(s.bones.shape[1], 6)) / 6 ** .5) * size * .04]
    if s.shapes:
        extra.append(thin._spread_out(np.concatenate(list(s.shapes.values()), 1), 8) * .7)
    aim = many
    for _ in range(5):
        got, strayed = meshopt.thinned(s.points, s.faces, aim, attributes=np.concatenate(extra, 1), options=meshopt.REGULARIZE_LIGHT | (meshopt.LOCK_BORDER if still else meshopt.PRUNE))
        if len(got) <= many:
            break
        aim, still = int(aim * .9 * many / len(got)), still and len(got) < 1.5 * many
    return got, strayed


def _placed(g: Glb, name: str, s: Surface) -> np.ndarray:
    """A surface as a mesh of the file, each corner a point of its own; one corner's number for each of its points."""
    of = s.faces.ravel()
    n = normals(s.points, s.faces)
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
        mesh["extras"] = {"targetNames": list(s.shapes)}
    m = {"name": name, "pbrMetallicRoughness": {"metallicFactor": 0.0, "roughnessFactor": next((r for k, r in ROUGH.items() if name.endswith(k)), .8)}}
    if s.pictures["colour"].shape[0] > 8:
        m["pbrMetallicRoughness"]["baseColorTexture"] = {"index": _picture_of(g, s.pictures["colour"], name)}
    else:
        c = s.pictures["colour"][0, 0] / 255
        m["pbrMetallicRoughness"]["baseColorFactor"] = [*(round(float(v), 5) for v in np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)), 1.0]
    if "rough" in s.pictures:
        rough = s.pictures["rough"]
        m["pbrMetallicRoughness"] |= {"metallicRoughnessTexture": {"index": _picture_of(g, np.stack([rough * 0, rough, rough * 0], -1), name + " rough")}, "roughnessFactor": 1.0}
    if name == "lashes":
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
def _card(h: head.Head, inside: within.Within, its: marks.Marks, body: Surface, cut) -> dict:
    """What the names of its bones and shapes don't say: which meshes are clear, what lies in the mouth, where a hand goes to its face."""
    put = lambda i, out=.0, name="head": [name, *(round(float(v), 4) + 0.0 for v in np.atleast_2d(its.at[i]).mean(0) - (0, out, 0))]  # noqa: E731
    left, right = inside.balls
    eye = lambda n, b: [n, *(round(float(v), 4) + 0.0 for v in b.middle)]  # noqa: E731
    size = (left.size + right.size) / 2
    middle = (left.middle + right.middle) / 2
    return {"clear": list(CLEAR), "inside": ["teeth", "tongue"], "face_middle": [round(float(v), 4) + 0.0 for v in (middle[0], middle[1] + .03 * its.wide / .16, its.at[4, 2])],
            "eyes": {"left": eye("leftEye", left), "right": eye("rightEye", right), "reach": [28, 20, 24], "glint": ["*Eye", round(size * 1.05, 5), round(size * .10, 5)]},
            "places": {"mouth": put([13, 14], .003), "chin": put([152, 175], .003), "forehead": put([151, 9], .004), "left cheek": put([425, 411], .003), "right cheek": put([205, 187], .003)},
            "face": {"browInnerLift": ["key:browInnerUp 1"], "mouthNarrow": ["key:mouthPucker .5"], "browIn": ["key:browDown* .4"], "mouthRollOut": ["key:mouthRollUpper -.5", "key:mouthRollLower -.6"]}}

