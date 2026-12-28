"""The recipe ``figure``: a mesh on bones as a rigger gives it, brought to where it acts as its stand-in does.

A rigger that has learnt from many files gives good places and weights but no names, bones twice, and weights far from
where they belong. Mended, fitted and stood up as ``thing`` does; then every bone is named by where it is (``bones.py``), what
nobody moves is laid into what it goes with, stray weights are cleared, and a card is written with the places that were
measured on this body. A person's file says VRM's names, from which ``palladion.figures`` drafts the card itself."""

from __future__ import annotations

from typing import Any, Mapping, NamedTuple

import numpy as np

from .. import bodies, resting, standin_figures
from . import Job, NotMade, bones, legs, thing, wings
from .clean import places as one_place
from .glb import Glb, Unread
from .rays import Rays, unit

WINGED = ("bird", "four-legged")
EYES = ("eye.l", "eye.r")
OURS = np.array([[1.0, 0, 0], [0, 0, -1], [0, 1, 0]])  # glTF's axes (y up, front +z) to the engine's
GLTF = OURS.T


class Piece(NamedTuple):
    """A primitive on bones, in the engine's axes, as it stands."""

    node: int
    primitive: dict
    points: np.ndarray
    turns: np.ndarray  # of each point: what it goes through from the mesh's own space, but for the shift; the file's axes
    faces: np.ndarray
    joints: np.ndarray  # numbers of the skeleton's bones
    shares: np.ndarray
    over: bool  # its node mirrors it, so its triangles are turned over against the file's


def make(job: Job) -> dict:
    body = job.parameters.get("body", "person")
    if body != "person" and body not in bodies.BODIES:
        raise NotMade(f"body is {body!r}, and may be person, {', '.join(bodies.BODIES)}")
    has = job.parameters.get("wings", 0)
    if has not in (0, 2) or has and body not in WINGED:
        raise NotMade(f"{has} wings on a body of the kind {body!r}: a pair, on one that is " + " or ".join(WINGED))
    ask = thing.asked({k: v for k, v in job.parameters.items() if k not in ("body", "wings")})
    form = job.form
    lands = form.get("lands", True)
    if not lands and not has:
        raise NotMade("lands=False needs a pair of wings (wings=2)")
    sockets = {p["name"]: p["box"][0] for p in form["parts"] if "box" in p and p["box"][0] == p["box"][1]}
    # Where the stand-in has its origin, a part's too: about the ground under it.
    origin = np.array(standin_figures.origin(form))
    form = {**form, "parts": [p for p in form["parts"] if p["name"] not in sockets] or [{"name": "body"}],
            "origin": "ground" if form["origin"].startswith("part:") else form["origin"]}
    try:
        g = Glb.read(job.input("mesh"))
        if not g.doc.get("skins"):
            raise NotMade("the mesh has no bones: a figure comes from a skeleton step")
        thing.named(g, form)
        living = "of" not in form
        # SkinTokens welds points only for its predictions. The card's writer keeps each original node, its
        # material and its vertex tables. Ignore the weights it guessed for the balls, even in fitting the body.
        eyes: dict[str, list[Piece]] = {}
        if body != "person" and set(EYES) <= {n.get("name") for _, n, _ in g.nodes() if "mesh" in n}:
            eyes = {name: [] for name in EYES}
        g.authored_skin = bool(eyes) or any(k.startswith("_") for m in g.doc["meshes"] for p in m["primitives"] for k in p["attributes"])
        found = {} if eyes else thing.pictured(g, job, living)
        found |= thing.within(g, form["limits"], ask, living, apart=frozenset(eyes)) | _stood(g, form, ask, body, has)
        pieces, tree, called = _read(g, eyes)
        if eyes:  # on an upright body replace rather than duplicate any eye bones the file named
            called = {k: i for k, i in called.items() if k not in ("leftEye", "rightEye")}
        try:
            its = bones.person(tree, called) if body in bodies.HUMAN_BODIES else bones.creature(tree, body, has, lands=lands)
            how = None
            if has:
                lost, how, pieces = _winged(its, pieces, body, form, eyes)
        except bones.NotFound as e:
            advice = (". To land it needs legs apart down to the feet. If it only flies, ask for wings=2, lands=False" if has and lands else "")
            raise NotMade(f"its bones can't be told apart: {e}{advice}", unfit="mesh") from None
        by = origin
        if body in bodies.HUMAN_BODIES:  # as its stand-in does, a person stands with the hips over the ground's middle, whatever is held aside
            by = by + its.places[its.names.index("hips")] * (1, 1, 0)
        its.places = its.places - by
        pieces = [p._replace(points=p.points - by) for p in pieces]
        sockets = {n: np.array([float(v) for v in p]) - origin for n, p in sockets.items()}
        if not has:
            lost = _tidied(its, pieces, body)
        if form.get("lands") is not False:  # one that only flies has its legs drawn up or none
            found |= _legs(its, pieces, body)
        card = _card(its, pieces, body, how, form.get("hooves", False))
        if card and "eats" in card.get("never", {}):
            found["eats"] = "it hasn't the word: " + card["never"]["eats"]
        if eyes:
            _eyes(its, pieces, eyes, by, body, card)
        _written(g, pieces, its, body, sockets, form)
        g.compact(job.signs)
    except Unread as e:
        raise NotMade(f"the mesh {e}") from None
    (job.out / "figure.glb").write_bytes(g.bytes())
    files = [{"path": "figure.glb", "role": "model", "media_type": "model/gltf-binary"}]
    if card:
        (job.out / "card.toml").write_text(bodies.toml(card, "Measured on this body: a line in metres is where it is at rest, x to its left, y behind it, z up."))
        files.append({"path": "card.toml", "role": "card", "media_type": "application/toml"})
    said = f"{len(its.names) - len(eyes)} named of {len(tree.parents)}" + (", two eye bones added" if eyes else "")
    return {"main": "figure.glb", "files": files,
            "tools": {**thing.tools(), **found, "bones": said + (f", weights of {lost} points taken from bones that are elsewhere" if lost else "")}}


def _stood(g: Glb, form: Mapping[str, Any], ask: Mapping[str, Any], body: str, has: int = 0) -> dict[str, str]:
    """``thing.placed``, but which way it looks its bones say, where they can: a head that is turned makes a mesh alike on no side."""
    lands = form.get("lands", True)
    if has and ask["level"] == "rest":
        ask = {**ask, "level": "feet" if lands else "none"}
    if not ask["faced"]:
        return thing.placed(g, form, ask)
    said = [thing.placed(g, form, {**ask, "faced": False, "turned": "0"}).get("stood")]
    _, tree, called = _read(g)
    by = bones.facing(tree, body, called, float(ask["turned"]), has, lands=lands)
    if by is None:
        said.append(thing.placed(g, form, {**ask, "level": "none"}).get("stood"))
    else:
        thing.placed(g, form, {**ask, "level": "none", "faced": False, "turned": by})
        said.append(f"turned by {by:.1f} degrees, as its bones have it")
    return {"stood": ", ".join(s for s in said if s)}


# -- reading -------------------------------------------------------------------------------------------------
def _read(g: Glb, apart: dict[str, list[Piece]] | None = None) -> tuple[list[Piece], bones.Tree, dict[str, int]]:
    """What is drawn, on one skeleton; and the bones by VRM's names, where the file says them."""
    placed = {n: m for n, _, m in g.nodes()}
    nodes = g.doc["nodes"]
    above = {c: i for i, n in enumerate(nodes) for c in n.get("children", ())}
    joints = [j for j in dict.fromkeys(j for s in g.doc["skins"] for j in s["joints"]) if j in placed]
    number = {j: i for i, j in enumerate(joints)}

    def up(n: int | None) -> int:
        """The bone that a node hangs from."""
        while (n := above.get(n)) is not None:
            if n in number:
                return number[n]
        return -1

    parents = [up(j) for j in joints]
    at = np.array([placed[j][:3, 3] for j in joints]) @ OURS.T
    pieces, seen = [], set()
    for n, node, here in g.nodes():
        if "mesh" not in node:
            continue
        for p in g.doc["meshes"][node["mesh"]]["primitives"]:
            if p.get("mode", 4) != 4:
                raise Unread("is drawn as strips or lines")
            if id(p) in seen:
                raise Unread("shows one form several times, which can't move by itself then")
            seen.add(id(p))
            points = g.table(p["attributes"]["POSITION"]).astype(float)
            faces = (g.table(p["indices"]).astype(np.int64).ravel() if "indices" in p else np.arange(len(points)))
            faces = faces[: len(faces) // 3 * 3].reshape(-1, 3)
            if "skin" in node and "JOINTS_0" in p["attributes"]:
                skin = g.doc["skins"][node["skin"]]
                its = np.array([placed[j] for j in skin["joints"]])
                if "inverseBindMatrices" in skin:
                    its = its @ g.table(skin["inverseBindMatrices"]).reshape(-1, 4, 4).transpose(0, 2, 1)[: len(its)].astype(float)
                over = g.reflected(its)
                sets = [k for k in range(8) if f"JOINTS_{k}" in p["attributes"]]
                which = np.concatenate([g.table(p["attributes"][f"JOINTS_{k}"]).astype(np.int64) for k in sets], 1)
                share = np.concatenate([g.table(p["attributes"][f"WEIGHTS_{k}"]).astype(float) for k in sets], 1)
                share = np.where(np.isfinite(share), np.maximum(share, 0), 0)
                whole = share.sum(1, keepdims=True)
                share = np.where(whole > 0, share / np.where(whole > 0, whole, 1), np.eye(share.shape[1])[0])
                m = np.einsum("nk,nkij->nij", share, its[which])
                which = np.array([number[j] for j in skin["joints"]])[which]
            else:  # what isn't on bones goes with the one that it hangs from, else with the nearest
                k = number[n] if n in number else up(n)
                if k < 0:
                    k = int(np.linalg.norm(at - (points @ here[:3, :3].T + here[:3, 3]).mean(0) @ OURS.T, axis=1).argmin())
                m = np.repeat(here[None], len(points), 0)
                over = bool(np.linalg.det(here[:3, :3]) < 0)
                which, share = np.full((len(points), 1), k), np.ones((len(points), 1))
            if over:
                faces = faces[:, ::-1]
            posed = np.einsum("nij,nj->ni", m[:, :3, :3], points) + m[:, :3, 3]
            where = apart.get(node.get("name"), pieces) if apart else pieces
            where.append(Piece(n, p, posed @ OURS.T, m[:, :3, :3], faces, which, share, over))
    pieces = [p for p in pieces if len(p.faces)]
    if not pieces:
        raise Unread("has no body")
    points = np.concatenate([p.points for p in pieces])
    weights = np.zeros((len(points), len(joints)))
    first = 0
    for p in pieces:
        np.add.at(weights, (np.arange(first, first + len(p.points))[:, None], p.joints), p.shares)
        first += len(p.points)
    human = (g.doc.get("extensions", {}).get("VRMC_vrm") or {}).get("humanoid", {}).get("humanBones", {})
    called = {k: number[v["node"]] for k, v in human.items() if v.get("node") in number}
    if not called:
        plain = {str(nodes[j].get("name")): i for j, i in number.items()}
        called = {k: plain[k] for k in bodies.HUMAN if k in plain}
    return pieces, bones.Tree(parents, at, weights, points), called


def _whole(pieces: list[Piece]) -> tuple[np.ndarray, np.ndarray]:
    shift = np.cumsum([0, *(len(p.points) for p in pieces)])
    return np.concatenate([p.points for p in pieces]), np.concatenate([p.faces + s for p, s in zip(pieces, shift)])


def _tidied(its: bones.Named, pieces: list[Piece], body: str) -> int:
    points, faces = _whole(pieces)
    first, one = np.unique(one_place(points), return_index=True, return_inverse=True)[1:]
    one = one.reshape(-1)
    # A thick limb folds hard where one bone's hold ends at once; a thin one would lose its joint.
    soft = 0.0
    if body == "four-legged":
        soft = 0.5 * bones.thickness(its, points)
    weights, lost = bones.tidy(its.weights[first], its.parents, points[first], one[faces], soft=soft)
    its.weights = weights[one]
    if body == "four-legged":
        bones.toed(its, points)
    return lost


def _legs(its: bones.Named, pieces: list[Piece], body: str) -> dict[str, str]:
    """Refuses a mesh that has more legs than its bones, or fewer; where that isn't to be told, whoever chooses it is told so."""
    points, faces = _whole(pieces)
    first, one = np.unique(one_place(points), return_index=True, return_inverse=True)[1:]
    its = bones.Named(its.names, its.parents, its.places, its.weights[first])
    if (has := legs.counted(its, points[first], one.reshape(-1)[faces])) is None:
        return {}
    many = f"a body of the kind {body!r} stands on {has.stands}"
    if has.over:
        raise NotMade(f"its mesh has {', '.join(has.over)}, and {many}", unfit="mesh")
    if has.bare:
        raise NotMade(f"its mesh has nothing where its {' and its '.join(has.bare)} would be, and {many}", unfit="mesh")
    return {"look at": "its legs are too near one another, or covered, to be counted: see that there are as many as there should be"} if has.hidden else {}


def _winged(its: bones.Named, pieces: list[Piece], body: str, form: Mapping[str, Any], eyes: dict[str, list[Piece]]) -> tuple[int, dict, list[Piece]]:
    """Its wings laid out on bones of their own, and all of it brought to its size again: what counts is how high and long the body is and how wide the
    wings are when they are open, and the picture had them raised."""
    lost = _tidied(its, pieces, body)
    points, faces = _whole(pieces)
    first, one = np.unique(one_place(points), return_index=True, return_inverse=True)[1:]
    one = one.reshape(-1)
    its.weights = its.weights[first]
    new = wings.laid(its, points[first], one[faces], float(np.ptp(points[:, 2])))
    its.names, its.parents, its.places, its.weights = new.its.names, new.its.parents, new.its.places, new.its.weights[one]
    points, on = new.points[one], np.array([" wing " in n for n in its.names])
    own = points[its.weights[:, on].sum(1) < 0.5]
    low, high = own.min(0), own.max(0)
    low[0], high[0] = points[:, 0].min(), points[:, 0].max()
    size = high - low
    by = min(float(form["extent"]["xyz".index(k)]) / size["xyz".index(k)] for k in ("xyz" if form["exact"] == "room" else form["exact"]))
    middle = (low + high) / 2
    middle[0] = (own[:, 0].min() + own[:, 0].max()) / 2
    if form["origin"] != "middle":
        middle[2] = high[2] if form["origin"] == "top" else low[2]
    its.places = (its.places - middle) * by
    for name, parts in eyes.items():  # fixed in the head: only the final fitting applies
        eyes[name] = [p._replace(points=(p.points - middle) * by, turns=p.turns * by) for p in parts]
    points, turns, out, at = (points - middle) * by, new.turns[one] * by, [], 0
    for p in pieces:
        some = slice(at, at := at + len(p.points))
        out.append(p._replace(points=points[some], turns=np.einsum("ij,njk,kl,nlm->nim", GLTF, turns[some], OURS, p.turns)))
    return lost, {**new.how, "volume": new.how["volume"] * by ** 3}, out


def _eyes(its: bones.Named, pieces: list[Piece], eyes: dict[str, list[Piece]], origin: np.ndarray, body: str, card: dict) -> None:
    """Bind each ball rigidly *after* all joining and smoothing. A seam may give the iris more points on one side
    than the other, so fit the sphere rather than taking their mean."""
    pattern = "*Eye" if body == "upright" else "* eye"
    card["eyes"] = {"bone": pattern, "reach": [25, 17, 20], "moves": 1.0}
    head = its.names.index("head")
    rows = len(its.weights)
    its.weights = np.pad(its.weights, ((0, sum(len(p.points) for parts in eyes.values() for p in parts)), (0, 2)))
    for node, (side, _) in zip(EYES, bones.SIDES):
        parts = eyes[node]
        if len({p.node for p in parts}) != 1:
            raise Unread(f"needs one ball named {node!r}")
        points = np.concatenate([p.points[np.unique(p.faces)] for p in parts]) - origin
        middle = (points.min(0) + points.max(0)) / 2
        q = points - middle
        offset, _, rank, _ = np.linalg.lstsq(np.c_[2 * q, np.ones(len(q))], (q * q).sum(1), rcond=None)
        if rank == 4:
            middle += offset[:3]
        its.places = np.vstack([its.places, middle])
        its.parents.append(head)
        for p in parts:
            pieces.append(p._replace(points=p.points - origin))
            its.weights[rows:rows + len(p.points), len(its.names)] = 1.0
            rows += len(p.points)
        its.names.append(pattern.replace("*", side))
    card["face_middle"] = its.places[-2:].mean(0).round(6).tolist()


# -- the card -------------------------------------------------------------------------------------------------
class Skin:
    """The surface, for asking where it is."""

    def __init__(self, its: bones.Named, pieces: list[Piece]):
        self.its = its
        self.points, self.faces = _whole(pieces)
        self.rays = Rays(self.points, self.faces)
        self.size = float(np.ptp(self.points[:, 2]))

    def at(self, bone: str) -> np.ndarray:
        return self.its.places[self.its.names.index(bone)]

    def of(self, *names: str, least: float = 0.5) -> np.ndarray:
        """The points that these bones move most."""
        some = [i for i, n in enumerate(self.its.names) if n in names]
        return self.points[self.its.weights[:, some].sum(1) > least]

    def toward(self, start, way, most: float | None = None) -> np.ndarray | None:
        """The last place of the surface that a way comes through, no further than ``most``: a body may be of several shells in one another."""
        start, way = np.asarray(start, float), unit(np.asarray(way, float))
        out, at = None, start
        for _ in range(12):
            hit = self.rays.cast(at[None], way[None])
            here = at + way * hit.far[0]
            if hit.face[0] < 0 or most is not None and (here - start) @ way > most and out is not None:
                break
            out, at = here, here + way * 1e-4 * self.size
        return out

    def first(self, start, way) -> np.ndarray | None:
        start, way = np.asarray(start, float), unit(np.asarray(way, float))
        hit = self.rays.cast(start[None], way[None])
        return None if hit.face[0] < 0 else start + way * hit.far[0]


def _card(its: bones.Named, pieces: list[Piece], body: str, how: Mapping[str, float] | None = None, hooves: bool = False) -> dict[str, Any]:
    skin = Skin(its, pieces)
    if body in bodies.HUMAN_BODIES:
        return {} if {"leftEye", "rightEye"} <= set(its.names) else _persons(skin)
    known = {n: (None if p < 0 else its.names[p], tuple(at)) for n, p, at in zip(its.names, its.parents, its.places)}
    return bodies.card(body, known, {k: tuple(v) for k, v in _spots(skin, body).items() if v is not None}, how,
                       _some(skin) if body == "four-legged" else (), hooves)


def _some(skin: Skin, each: int = 90) -> list[resting.Point]:
    """Points of the skin that say how thick each part is and where it touches: for every bone its outermost ones, and others evenly among its own."""
    its, points = skin.its, skin.points
    heavy, some = its.weights.argmax(1), []
    ways = np.array([(a, b, c) for a in (-1, 0, 1) for b in (-1, 0, 1) for c in (-1, 0, 1) if a or b or c], float)
    for i in range(len(its.names)):
        if len(own := np.flatnonzero(heavy == i)):
            some += dict.fromkeys([*own[(points[own] @ ways.T).argmax(0)], *own[np.linspace(0, len(own) - 1, min(each, len(own))).astype(int)]])
    order = np.argsort(-its.weights[some], 1, kind="stable")[:, :4]
    return [resting.Point(tuple(map(float, points[i])), tuple((its.names[j], float(its.weights[i, j])) for j in row if its.weights[i, j] > .02)) for i, row in zip(some, order)]


def _persons(skin: Skin) -> dict[str, Any]:
    """Where the features of a face are that the mesh has only as colour: read off its profile."""
    neck, head = skin.at("neck") if "neck" in skin.its.names else skin.at("head") - (0, 0, 0.05 * skin.size), skin.at("head")
    its = skin.of("head", least=0.35)
    if not len(its):  # its head goes with its neck, and `palladion.figures` guesses from the bones
        return {}
    crown = float(its[:, 2].max())
    x = float(np.median(its[:, 0]))
    high = np.linspace(neck[2], crown, 161)
    profile = np.array([hit[1] if (hit := skin.first((x, -10 * skin.size, z), (0, 1, 0))) is not None else np.nan for z in high])
    ok = np.isfinite(profile)
    if ok.sum() < 40:
        return {}
    profile = np.interp(high, high[ok], profile[ok])
    tall = crown - float(head[2])
    # The nose is what stands out furthest of the middle of the head, over the line of the face about it.
    middle = (high > head[2] + 0.12 * tall) & (high < head[2] + 0.66 * tall)
    if not middle.any():  # the bone lies at its crown
        return {}
    around = np.convolve(np.pad(profile, 14, mode="edge"), np.ones(29) / 29, "valid")
    k = int(np.flatnonzero(middle)[np.argmin((profile - 0.55 * around)[middle])])
    nose = high[k]
    # The chin is where the profile falls back to the neck, the steepest below the nose.
    below = np.flatnonzero((high < nose - 0.10 * tall) & (high > neck[2] - 0.02 * tall))
    if len(below) < 4:
        return {}
    back = np.gradient(profile, high)
    chin = float(high[below[int(np.argmin(back[below]))]])
    face = float(np.clip(nose - chin, 0.026 * skin.size, 0.075 * skin.size))
    chin = float(nose - face)
    eyes, mouth = nose + 0.52 * face, chin + 0.57 * face
    inside = (x, float(np.interp(eyes, high, profile)) + 0.045 * skin.size, eyes)
    sides = [hit for s in (1, -1) if (hit := skin.first(inside, (s, 0, 0))) is not None]
    apart = float(np.clip(0.46 * abs(sides[0][0] - sides[-1][0]), 0.03 * skin.size, 0.08 * skin.size)) if len(sides) == 2 else 0.037 * skin.size

    def front(x_: float, z: float) -> np.ndarray:
        hit = skin.first((x_, -10 * skin.size, z), (0, 1, 0))
        return hit if hit is not None else np.array([x_, profile[int(np.argmin(np.abs(high - z)))], z])

    put = lambda p: ["head", *(round(float(v), 4) + 0.0 for v in p)]  # noqa: E731
    left, right = (front(x + s * apart / 2, eyes) for s in (1, -1))
    drop = eyes - mouth
    middle_of = [x, float(head[1]) - 0.03 * skin.size / 1.7, eyes - 0.3 * drop]
    return {"face_middle": [round(v, 4) + 0.0 for v in middle_of], "eyes": {"left": put(left), "right": put(right), "reach": [10, 6, 6]},
            "places": {"mouth": put(front(x, mouth)), "chin": put(front(x, chin + 0.08 * face)), "forehead": put(front(x, eyes + 0.75 * drop)),
                       "left cheek": put(front(x + 0.62 * apart, eyes - 0.6 * drop)), "right cheek": put(front(x - 0.62 * apart, eyes - 0.6 * drop))}}


def _spots(skin: Skin, body: str) -> dict[str, np.ndarray | None]:
    """The places that a creature's card asks for."""
    its, out = skin.its, {}
    names = set(its.names)
    out["ground"] = np.array([0.0, 0.0, skin.points[:, 2].min()])
    head = skin.at("head")
    heads = skin.of("head", *(n for n in names if n.startswith("snout")))
    if len(heads) < 4:
        raise NotMade("no skin goes with the bone of its head", unfit="mesh")
    snouts = bodies.row({n: 0 for n in names}, "snout")
    way = unit((skin.at(snouts[-1]) if snouts else heads[np.argmin(heads[:, 1])]) - head)
    if way[1] > -0.2:  # what lies before a head is before it
        way = np.array([0, -1.0, 0])
    nose = heads[int(np.argmax(heads @ way))]
    long = float((nose - head) @ way)
    out["beak's tip" if body == "bird" else "nose"] = nose
    flat = unit(np.array([way[0], way[1], 0.0]))
    left = np.array([-flat[1], flat[0], 0.0])  # to its left
    if body != "bird":
        out["mouth"] = skin.toward(nose - 0.12 * long * way + 1e-3 * skin.size, (0, 0, -1)) if long > 0 else nose
        if out["mouth"] is None or np.linalg.norm(out["mouth"] - nose) > 0.6 * long:
            out["mouth"] = nose
    # Where a head comes out of its beak or snout: going back from the tip, the first place that is nearly as high as the skull.
    on = (heads - head) @ way
    cuts = np.linspace(min(0.0, 0.3 * long), long, 25)
    rows = [heads[(on >= a) & (on < b), 2] for a, b in zip(cuts, cuts[1:])]
    thick = np.array([np.ptp(np.quantile(r, (0.04, 0.96))) if len(r) > 3 else 0.0 for r in rows])
    skull = float(thick.max()) or 0.1 * skin.size
    base = cuts[int(np.flatnonzero(thick >= 0.7 * skull)[-1])] if thick.any() else 0.3 * long
    mid = head + (base - 0.12 * skull) * way
    near = heads[np.abs((heads - mid) @ way) < 0.2 * skull]
    near = near if len(near) > 8 else heads
    low, high = np.quantile(near[:, 2], (0.03, 0.97))
    middle = (near - head) @ left
    centre, half = float((middle.min() + middle.max()) / 2), float(np.ptp(middle)) / 2
    for s, sign in (("left", 1.0), ("right", -1.0)):
        at = head + centre * left + (mid - head) @ flat * flat
        if body == "four-legged":  # which look ahead, over the snout
            at = at + sign * 0.5 * half * left
            at[2] = low + 0.72 * (high - low)
            hit = skin.first(at + 4 * long * flat, -flat)
            out[f"{s} eye"] = hit if hit is not None and np.linalg.norm(hit - at) < 1.5 * skull else at
        else:
            at[2] = low + {"snake": 0.75, "fish": 0.62}.get(body, 0.6) * (high - low)
            hit = skin.first(at, sign * left)
            out[f"{s} eye"] = hit if hit is not None and np.linalg.norm(hit - at) < 1.6 * half else at + sign * half * left
    top = mid + centre * left - 0.2 * skull * flat
    out["forehead"] = skin.toward(top, (0, 0, 1), 1.5 * skull)
    if out["forehead"] is None:
        out["forehead"] = np.array([*top[:2], high])
    trunk = [skin.at(n) for n in ["hips", *bodies.row({n: 0 for n in names}, "spine")]]
    fore, mid = trunk[-1], (trunk[0] + trunk[-1]) / 2
    far = 0.35 * skin.size
    out["back"], out["belly"] = skin.toward(mid, (0, 0, 1), far), skin.toward(mid, (0, 0, -1), far)
    out["chest"] = skin.toward(fore - (0, 0, 0.0 if body == "bird" else 0.05 * skin.size), (0, -1, 0), far) if body in ("four-legged", "bird") else None
    if tail := bodies.row({n: 0 for n in names}, "tail"):
        its_tail = next((s for s in (skin.of(tail[-1]), skin.of(*tail)) if len(s)), None)  # its last bone may move nothing
        out["tail's end"] = skin.first(skin.at(tail[-1]), (0, 1, 0)) if body == "fish" else None  # between its two halves
        if out["tail's end"] is None and its_tail is not None:
            out["tail's end"] = its_tail[int(np.argmax(np.linalg.norm(its_tail - skin.at(tail[0]), axis=1)))]
    for s, sign in (("left", 1.0), ("right", -1.0)):
        if f"{s} wing 5" in names and len(tip := skin.of(f"{s} wing 5")):
            out[f"{s} wing's tip"] = tip[int(np.argmax(sign * tip[:, 0]))]
        if f"{s} ear 1" in names and len(ear := skin.of(*bodies.row({n: 0 for n in names}, f"{s} ear"))):
            out[f"{s} ear's end"] = ear[int(np.argmax(np.linalg.norm(ear - head, axis=1)))]
    return out


# -- writing --------------------------------------------------------------------------------------------------
def _coat(value: Any, scale: float) -> Any:
    """The coat and its whiskers, in the same units as the positions. Counts and shares don't change."""
    if isinstance(value, dict):
        return {k: v * scale if k in ("radius", "length", "curl") and type(v) in (int, float) else _coat(v, scale)
                for k, v in value.items()}
    if isinstance(value, list):
        return [_coat(v, scale) for v in value]
    return value


def _written(g: Glb, pieces: list[Piece], its: bones.Named, body: str, sockets: Mapping[str, Any], form: Mapping[str, Any]) -> None:
    """The file anew: every point where it stands, in metres, on bones that stand straight, each by its name."""
    doc = g.doc
    count = len(its.names)
    nodes: list[dict] = []
    at = its.places @ GLTF.T
    for i, (name, p) in enumerate(zip(its.names, its.parents)):
        nodes.append({"name": name, "translation": [round(float(v), 6) + 0.0 for v in at[i] - (at[p] if p >= 0 else 0)]})
    for i, p in enumerate(its.parents):
        if p >= 0:
            nodes[p].setdefault("children", []).append(i)
    back = np.repeat(np.eye(4)[None], count, 0)
    back[:, :3, 3] = -at
    doc["accessors"].append({"bufferView": g.hold(back.transpose(0, 2, 1).astype("<f4").tobytes()), "componentType": 5126, "count": count, "type": "MAT4"})
    doc["skins"] = [{"joints": list(range(count)), "inverseBindMatrices": len(doc["accessors"]) - 1}]
    roots = [i for i, p in enumerate(its.parents) if p < 0]
    order = np.argsort(-its.weights, 1, kind="stable")[:, :4]
    share = np.take_along_axis(its.weights, order, 1)
    if count < 4:
        order, share = (np.pad(v, ((0, 0), (0, 4 - count))) for v in (order, share))
    share[share < 0.004] = 0
    share /= np.maximum(share.sum(1, keepdims=True), 1e-12)
    order = np.where(share > 0, order, 0)
    first, by_node, scales = 0, {}, {}
    for p in pieces:
        some = slice(first, first + len(p.points))
        first += len(p.points)
        a, turned = p.primitive["attributes"], lambda v, by=p.turns: np.einsum("nij,nj->ni", by, v)
        for k in [k for k in a if k.startswith(("JOINTS_", "WEIGHTS_"))]:
            del a[k]
        targets = [{k: g.put(turned(g.table(v)[:, :3].astype(float)).astype("<f4")) for k, v in t.items() if k == "POSITION"} for t in p.primitive.get("targets", ())]
        side = -1.0 if p.over else 1.0
        if p.over:
            p.primitive["indices"] = g.put(p.faces.ravel().astype("<u4"), corners=True)
        if "_COAT_COMB" in a:
            comb = doc["accessors"][a["_COAT_COMB"]]
            if comb["type"] != "VEC3" or not (comb["componentType"] == 5126 or comb["componentType"] in (5120, 5122) and comb.get("normalized")):
                raise Unread("needs _COAT_COMB as three floats or signed normalized bytes or shorts")
        if "NORMAL" in a or "_COAT_COMB" in a:  # by the cofactors, so that it stays upright on what is stretched, and on the front of its triangles
            m = p.turns
            across = np.stack([np.cross(m[:, i - 2], m[:, i - 1]) for i in range(3)], 1)
            normal = lambda k: unit(side * turned(g.table(a[k]).astype(float), across))  # noqa: E731
            if "_COAT_COMB" in a:
                a["_COAT_COMB"] = g.put(normal("_COAT_COMB").astype("<f4"))
            if "NORMAL" in a:
                a["NORMAL"] = g.put((up := normal("NORMAL")).astype("<f4"))
            if "NORMAL" in a and "TANGENT" in a:
                v = g.table(a["TANGENT"]).astype(float)
                along = turned(v[:, :3])
                a["TANGENT"] = g.put(np.concatenate([unit(along - up * (along * up).sum(1, keepdims=True)), side * v[:, 3:]], 1).astype("<f4"))
        if "NORMAL" not in a:
            a.pop("TANGENT", None)  # which mean nothing then
        extras = doc["meshes"][doc["nodes"][p.node]["mesh"]].get("extras")
        if "_COAT_LENGTH" in a or isinstance(extras, dict) and "coat" in extras:
            # This includes the node's scale, both fittings, and the opening of a wing. Rotations cost no length.
            scale = np.cbrt(np.abs(np.linalg.det(p.turns)))
            scales.setdefault(p.node, float(np.median(scale)))
            if "_COAT_LENGTH" in a:
                a["_COAT_LENGTH"] = g.put((g.table(a["_COAT_LENGTH"]) * scale[:, None]).astype("<f4"))
        a["POSITION"] = g.put((p.points @ GLTF.T).astype("<f4"))
        a["JOINTS_0"], a["WEIGHTS_0"] = g.put(order[some].astype("<u2")), g.put(share[some].astype("<f4"))
        if targets:
            p.primitive["targets"] = targets
        by_node.setdefault(p.node, []).append(p.primitive)
    meshes = []
    for n, primitives in by_node.items():
        was = doc["nodes"][n]
        old = doc["meshes"][was["mesh"]]
        name = was.get("name") or form["parts"][0]["name"]
        meshes.append({"name": name, "primitives": primitives, **{k: old[k] for k in ("extras", "weights") if k in old and "targets" in primitives[0]}})
        if isinstance(old.get("extras"), dict) and "coat" in old["extras"]:
            meshes[-1]["extras"] = {**old["extras"], "coat": _coat(old["extras"]["coat"], scales[n])}
        roots.append(len(nodes))
        nodes.append({"name": name, "mesh": len(meshes) - 1, "skin": 0})
    for name, p in sockets.items():
        roots.append(len(nodes))
        nodes.append({"name": name, "translation": [round(float(v), 6) + 0.0 for v in GLTF @ p]})
    doc["nodes"], doc["meshes"], doc["scenes"], doc["scene"] = nodes, meshes, [{"nodes": roots}], 0
    for k in ("animations", "cameras"):
        doc.pop(k, None)
    known = doc.get("extensions", {})
    for k in [k for k in known if k.startswith("VRM")]:
        del known[k]
    used = [k for k in doc.get("extensionsUsed", ()) if not k.startswith("VRM")]
    if body in bodies.HUMAN_BODIES:
        used.append("VRMC_vrm")
        known = {**known, "VRMC_vrm": {
            "specVersion": "1.0", "meta": {"name": form["parts"][0]["name"], "version": "1", "authors": ["generated"], "licenseUrl": "https://vrm.dev/licenses/1.0/"},
            "humanoid": {"humanBones": {n: {"node": i} for i, n in enumerate(its.names)}}}}
    for k, v in (("extensions", known), ("extensionsUsed", used)):
        if v:
            doc[k] = v
        else:
            doc.pop(k, None)
