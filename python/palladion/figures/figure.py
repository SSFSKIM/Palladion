"""A solid figure that acts: its file, its card and its words, worked out here for as many moments as are asked.

This is the plain form, in numpy, that the words are made with and that answers questions while a script is written; the engine's own
record takes the same values as its inputs."""

from __future__ import annotations

import functools
import math
import zlib
from typing import Mapping

import numpy as np

from palladion.rig import looks
from palladion.rig.pose import Pose, act

from . import draft, files, sheet
from . import turns as T
from .card import Card, add
from .words import HANDS, Goal, SolidControls, face_of

_D = math.pi / 180
#: How far an eye goes from straight ahead, in degrees, before the head has to help: aside, up, down. A card may say its own.
REACH = 32, 22, 34
#: How long a change takes at most unless an act says otherwise, and how much later than the eyes each part comes.
WITHIN = {"eyes": .16, "brows": .30, "mouth": .42, "face": .30, "head": .60, "neck": .60, "chest": .75, "hips": .85, "hands": .60, ...: .60}
OVERLAP = {"eyes": 0.0, "brows": .10, "mouth": .17, "head": .06, "neck": .06, "hands": .10}


def turned(turn, nod, tilt, share=1.0):
    """The rotation that `turn`, `nod` and `tilt` mean, in the figure's own space: it faces -y, its left is x, up is z."""
    a, b, c = (np.atleast_1d(np.asarray(v, float)) * share for v in (turn, nod, tilt))
    return T.about(2, a) @ T.about(0, -b) @ T.about(1, -c)


def toward(d):
    """How far aside and up a direction of the figure's own space lies."""
    return np.arctan2(d[..., 0], -d[..., 1]), np.arctan2(d[..., 2], np.hypot(d[..., 0], d[..., 1]))


class Figure:
    """A figure by its name or its folder: `girl = figures.Figure("rain")`."""

    def __init__(self, name: str, place=(0, 0, 0), facing: float = 0.0):
        self.file = files.opened(name)
        self.name = self.file.folder.name
        self.rig = self.file.rig
        self.card = Card.read(self.file.card, self.rig.bones)
        c = self.card
        self.reach = [v * _D for v in c.eyes.get("reach", REACH)]
        self.seed = zlib.crc32(self.name.encode())
        self.own_places = {**{n: self._place(v) for n, v in c.places.items()}, **self._sides()}
        self._controls = SolidControls(expressions=c.data.get("expressions"), shapes=c.data.get("shapes"), hands=("right", "left") if "hand" in c.body else (), feet=("right foot", "left foot") if "foot" in c.body else (),
            places=self.own_places, own=self.rig.bones,
            words=c.own, has=c.face, key_sides=tuple(c.key_sides.values()))
        self.stands = self._controls.pose(c.data.get("stands", {}))
        self.at, self.facing = np.asarray(place, float), facing

    def _place(self, v):
        bone, *p = v
        return lambda S, bone=bone, p=np.array(p, float): self._goes(S, bone, p)

    def _faces(self, name, S):
        """Which way a palm looks that lies on a place of her own: into the body, away from where the place looks."""
        bone, *p = self.card.places[name]
        R = S.matrix(bone)[:, :3, :3] @ self.rig.bones[bone]["back"][:3, :3]
        inward = self.rig.bones[bone]["rest"][:3, 3] - np.array(p, float)
        return R @ T.unit(inward * (1, 1, .25))

    def _goes(self, S, bone, p):
        """Where a point of the figure at rest goes with a bone, or stays with none."""
        if not bone:
            return np.repeat(p[None], S.n, 0)
        M = S.matrix(bone) @ self.rig.bones[bone]["back"]
        return M[:, :3, :3] @ p + M[:, :3, 3]

    def _sides(self):
        """The places a hand hangs at by itself."""
        out = {}
        for s in ("left", "right"):
            if "hand" not in self.card.body:
                break
            top, hand = (self.rig.bones[self.card.side(self.card.body[k], s)]["rest"][:3, 3] for k in ("arm", "hand"))
            long, x = np.linalg.norm(hand - top), 1 if s == "left" else -1
            by = np.array([.17 * x, -.10, -.97])
            out[f"{s} side"] = lambda S, s=s, by=by / np.linalg.norm(by) * long * 1.10: S.matrix(self.card.side(self.card.body["arm"], s))[:, :3, 3] + by
        return out

    def pose(self, says=None, **more) -> Pose:
        return self._controls.pose(says, None, **more)

    @property
    def rest(self) -> Pose:
        return self.stands

    # -- from words to the rig -----------------------------------------------------------
    def said(self, values: Mapping, n: int, gaze=None) -> dict:
        """What the rig's own controls are told: `values` a number or an array for each control of a pose, over how the figure stands; `gaze(state
        of the head as posed)`: how the look moves head and eyes."""
        c, out = self.card, {}
        values = {**self.stands._says, **values}
        full = lambda v: np.broadcast_to(np.asarray(v, float), (n,))  # noqa: E731
        for at, v in c.always.items():
            out[at] = full(v)
        get = lambda part, k: full(values.get((part, k), 0.0))  # noqa: E731
        add(out, c.breath, full(values.get(("face", ("number", "breath")), 0.0)), n)
        for (name, what), v in values.items():  # the rig's own controls, by their own names
            if isinstance(what, tuple) and what[0] in ("shift", "turn", "scale"):
                add(out, [(f"{name}|{dict(shift='location', turn='rotation_euler', scale='scale')[what[0]]}", what[1], 1.0)], full(v) - (what[0] == "scale"), n)
        for part in ("hips", "chest", "neck"):
            if part in c.body:
                self._joint(out, part, *(get(part, k) for k in ("turn", "nod", "tilt")), np.stack([get(part, "x"), -get(part, "y"), get(part, "z")], 1), n)
        for s in ("left", "right"):
            up, fore = get(f"{s} shoulder", "up"), get(f"{s} shoulder", "forward")
            if "shoulder" in c.body and (up.any() or fore.any()):
                x = 1 if s == "left" else -1
                self._turn(out, c.side(c.body["shoulder"], s), T.about(1, -x * up) @ T.about(2, -x * fore))
        head = np.stack([get("head", k) for k in ("turn", "nod", "tilt")], 1)
        lids = {}
        if gaze is not None:
            head, eyes, down = gaze(self, out, head, n)
            for k, v in eyes.items():
                lids[k] = v
            if down is not None:
                b = ("face", ("number", "blink"))
                values[b] = np.maximum(full(values.get(b, 0.0)), down)
        self._head(out, head, n)
        if gaze is not None:
            for k, v in gaze.aims(self, out, n, values).items():
                values["face", ("number", k)] = values.get(("face", ("number", k)), 0.0) + v
        for name, v in face_of(values, self._controls).items():
            add(out, c.face.get(name, ()), v if np.ndim(v) else full(v), n)
        if "hand" in c.body or "foot" in c.body:
            self._limbs(out, values, n)
        self._fingers(out, values, n)
        return {k: v for k, v in out.items() if not k.startswith("_")}

    def _turn(self, out, bone, R):
        """Turns a bone by a rotation told in the figure's space as it is at rest, over what it is told in its own channels."""
        B = self.rig.bones[bone]["rest"][:3, :3]
        local = B.T @ R @ B
        e = out.pop(f"{bone}|rotation_euler", None)
        if e is not None:
            local = local @ T.from_euler(e, "XYZ")
        q = out.get(f"{bone}|rotation_quaternion")
        out[f"{bone}|rotation_quaternion"] = T.to_quat(local if q is None else T.from_quat(q) @ local)
        if "rot_mode" in self.rig.bones[bone]["props"]:
            out[f"{bone}|prop:rot_mode"] = np.zeros(len(local))

    def _shift(self, out, bone, by):
        at = f"{bone}|location"
        out[at] = out.get(at, 0.0) + by @ self.rig.bones[bone]["rest"][:3, :3]

    def _joint(self, out, part, turn, nod, tilt, by, n):
        if turn.any() or nod.any() or tilt.any():
            self._turn(out, self.card.body[part], turned(turn, nod, tilt))
        if by.any():
            self._shift(out, self.card.body[part], by)

    def _head(self, out, head, n):
        for bone, share in self.card.body.get("head", ()):
            self._turn(out, bone, turned(*head.T, share))

    def _limbs(self, out, values, n):
        """Puts hands and feet where poses have them."""
        S = self.rig(out, n)
        for limb in self._controls.limbs:
            side, kind = limb.split(" ")
            bone, top = self.card.side(self.card.body[kind], side), self.card.side(self.card.body["arm" if kind == "hand" else "leg"], side)
            goals = [(w[1], v) for (name, w), v in values.items() if name == limb and isinstance(w, tuple) and w[0] == "on"]
            if not goals:
                continue
            total = sum(np.asarray(v, float) for _, v in goals)
            shoulder = S.matrix(top)[:, :3, 3]
            to, far = 0.0, 0.0
            if kind == "hand":
                by_with = [(w[1], np.asarray(v, float)) for (name, w), v in values.items() if name == limb and isinstance(w, tuple) and w[0] == "with" and np.any(v)]
                heavy = {w[1]: float(np.max(v)) for (name, w), v in values.items() if name == limb and isinstance(w, tuple) and w[0] == "drawing"}
            for g, v in goals:
                share = (np.asarray(v, float) / np.maximum(total, 1e-9) * np.ones(n))[:, None]
                by = np.stack([np.broadcast_to(np.asarray(values.get((limb, ("by", g, i)), 0.0), float), (n,)) for i in range(3)], 1)
                p = self.where(g, S, values.get("_t")) + by
                to, far = to + share * p, far + share[:, 0] * np.linalg.norm(p - shoulder, axis=1)
            d = to - shoulder
            to = shoulder + d * (far / np.maximum(np.linalg.norm(d, axis=1), 1e-9))[:, None]  # round the shoulder and not through it
            get = lambda k: np.stack([np.broadcast_to(np.asarray(values.get((limb, (k, i)), 0.0), float), (n,)) for i in range(3)], 1) * (1, -1, 1)  # noqa: E731, B023
            f, p = get("fingers"), get("palm")
            R = np.repeat(np.eye(3)[None], n, 0)
            hand = self.hand(side) if kind == "hand" else None
            if hand is not None:
                body = S.matrix(self.card.body["chest"])[:, :3, :3] @ self.rig.bones[self.card.body["chest"]]["rest"][:3, :3].T
                x = 1 if side == "left" else -1
                # Not told, the fingers go on as the arm does, and the palm looks to the body.
                along = T.unit(T.unit(to - shoulder) + .35 * (body @ np.array([-.3 * x, -1., 0])))
                f = np.where(np.abs(f).sum(1, keepdims=True) > 1e-9, f, along)
                usual = sum((np.asarray(v, float) * np.ones(n))[:, None] * (self._faces(g.at, S) if g.at in self.card.places else body @ np.array([-1. * x, .35, -.2])) for g, v in goals)
                p = np.where(np.abs(p).sum(1, keepdims=True) > 1e-9, p, usual)
                F = _frame(f, p)
                R = F @ hand.frame.T
                # What is put there is the palm, or the part of the hand that is named.
                shape = {k: v for k, v in HANDS[max(heavy, key=heavy.get) if heavy else "relaxed"].items()}
                part = sum((v * np.ones(n))[:, None] * hand.grip(k, shape) for k, v in by_with) if by_with else 0.0
                rest = 1 - sum(v for _, v in by_with) if by_with else 1.0
                to = to - np.einsum("nij,nj->ni", F, np.broadcast_to(part, (n, 3)) + (rest * np.ones(n))[:, None] * hand.grip("palm", shape))
            if f"{limb}|elbow" not in out and kind == "hand" and "elbow" in self.card.body:
                e = np.stack([np.broadcast_to(np.asarray(values.get((f"{side} elbow", k), 0.0), float), (n,)) for k in "xyz"], 1) * (1, -1, 1)
                e = np.where(np.abs(e).sum(1, keepdims=True) > 1e-9, e, np.array([.55 * x, .50, -.75]))
                self._put(out, self.card.side(self.card.body["elbow"], side), (shoulder + to) / 2 + T.unit(np.einsum("nij,nj->ni", body, e)) * .6, None, n)
            low = self.card.body.get("forearm" if kind == "hand" else "shin")
            if low is None:
                M = self.rig.bones[bone]["rest"]
                self._put(out, bone, to, R @ M[:3, :3], n)
                continue
            joint = "elbow" if kind == "hand" else "knee"
            way = np.stack([np.broadcast_to(np.asarray(values.get((f"{side} {joint}", k), 0.0), float), (n,)) for k in "xyz"], 1) * (1, -1, 1)
            x = 1 if side == "left" else -1
            usual = np.array([.55 * x, .50, -.75]) if kind == "hand" else np.array([.10 * x, -1., 0])
            told = np.abs(way).sum(1, keepdims=True) > 1e-9
            about = S.matrix(p_ := self.card.body["chest" if kind == "hand" else "hips"])[:, :3, :3] @ self.rig.bones[p_]["rest"][:3, :3].T
            way = np.einsum("nij,nj->ni", about, np.where(told, way, usual))
            if kind == "foot":  # a knee goes over its foot as much as with the hips
                way = np.where(told, way, T.unit(way) + T.unit(R @ np.array([.10 * x, -1., 0])))
            self._bends(out, S, [top, self.card.side(low, side), bone], to, R, way, np.array([0, 1. if kind == "hand" else -1., 0]), n)

    def _bends(self, out, S, bones, to, R, way, usual, n):
        """Bends a limb of plain bones so that its end is somewhere, turned by R from how it is at rest; its joint goes out to `way`, and at rest would to
        `usual`. The turn of the end about the lower half is shared along it, for a wrist doesn't twist by itself."""
        B = self.rig.bones
        a, b, c = (B[x]["rest"][:3, 3] for x in bones)
        L1, L2, first = np.linalg.norm(b - a), np.linalg.norm(c - b), S.matrix(bones[0])[:, :3, 3]
        d = to - first
        far = np.clip(np.linalg.norm(d, axis=1), abs(L1 - L2) * 1.0001 + 1e-6, (L1 + L2) * (1 - 1e-7))
        d = T.unit(d)
        hinge = T.unit(np.cross(way, d))
        up = np.cross(d, hinge)
        lean = np.arccos(np.clip((L1 ** 2 + far ** 2 - L2 ** 2) / (2 * L1 * far), -1, 1))[:, None]
        u = d * np.cos(lean) + up * np.sin(lean)
        v = T.unit(d * far[:, None] - u * L1)
        frame = lambda x, h: np.stack([x, h, np.cross(x, h)], -1)  # noqa: E731
        u0, v0 = T.unit(b - a), T.unit(c - b)
        h0 = lambda x: T.unit(np.cross(usual, x))  # noqa: E731
        upper, lower = frame(u, hinge) @ frame(u0, h0(u0)).T, frame(v, hinge) @ frame(v0, h0(v0)).T
        q = T.to_quat(np.swapaxes(lower, 1, 2) @ R)
        roll = 2 * np.arctan2(q[:, 1:] @ v0, q[:, 0])
        roll = (roll + np.pi) % (2 * np.pi) - np.pi
        chain = [bones[2]]
        while chain[-1] != bones[0]:
            chain.append(B[chain[-1]]["parent"])
        above = B[bones[0]]["parent"]
        was = S.matrix(above)[:, :3, :3] @ B[above]["rest"][:3, :3].T
        shares = dict(self.card.body.get("twist", {}))
        side = "left" if bones[0] == self.card.side(self.card.body["arm"], "left") else "right"
        shares = {self.card.side(k, side): v for k, v in shares.items()} if usual[1] > 0 else {}
        done, low = shares.get(bones[1], .5 if usual[1] > 0 and not shares else 0.0), False
        for x in chain[::-1]:
            low |= x == bones[1]
            if low and x != bones[1]:
                done += shares.get(x, 0.0)
            now = R if x == bones[2] else lower @ _spun(v0, roll * done) if low else upper
            M = B[x]["rest"][:3, :3]
            out.pop(f"{x}|rotation_euler", None)
            out[f"{x}|rotation_quaternion"] = T.to_quat(M.T @ np.swapaxes(was, 1, 2) @ now @ M)
            was = now

    def _put(self, out, bone, at, R, n):
        """Has a control of the rig's own space stand somewhere."""
        M = self.rig.bones[bone]["rest"]
        out[f"{bone}|location"] = (at - M[:3, 3]) @ M[:3, :3]
        if R is not None:
            out[f"{bone}|rotation_quaternion"] = T.to_quat(M[:3, :3].T @ R)
            if "rot_mode" in self.rig.bones[bone]["props"]:
                out[f"{bone}|prop:rot_mode"] = np.zeros(n)

    def _aim(self, out, side, eye, at, H, n):
        """Has an eye look at a place: by a control that it looks at, or by its own turn in the head."""
        e = self.card.eyes
        if "bone" not in e and "aim" not in e:
            return None  # it looks by its shape keys
        if "aim" in e:
            return self._put(out, self.card.side(e["aim"], side), at, None, n)
        yaw, pitch = toward(np.einsum("nji,nj->ni", H, at - eye))
        m = e.get("moves", 1.0)  # drawn-like faces with flat eyes turn them by less
        self._turn(out, self.card.side(e["bone"], side), turned(yaw * m, pitch * m, 0.0))

    def eye(self, S, side):
        """The middle of an eye: its bone's place, or the one that the card gives."""
        e = self.card.eyes
        if "bone" in e:
            return S.matrix(self.card.side(e["bone"], side))[:, :3, 3]
        return self._goes(S, e[side][0], np.array(e[side][1:], float))

    def where(self, goal: Goal, S, t=None):
        """A goal's place in the figure's own space, for each moment."""
        if isinstance(goal.at, str):
            return self.own_places[goal.at](S)
        p = np.asarray(goal.at(t) if callable(goal.at) else goal.at, float)
        return np.broadcast_to((p - self.at) @ T.about(2, np.array([self.facing]))[0], (S.n, 3))

    # -- hands -----------------------------------------------------------------------------
    @functools.lru_cache(None)
    def hand(self, side):
        return _Hand(self, side) if self.card.fingers else None

    def _fingers(self, out, values, n):
        for hand in self._controls.hands:
            side = hand.split(" ")[0]
            shape = {w[1]: v for (name, w), v in values.items() if name == hand and isinstance(w, tuple) and w[0] == "drawing"}
            if not shape or self.hand(side) is None:
                continue
            total = {}
            for name, w in shape.items():
                for k, v in HANDS[name].items():
                    total[k] = total.get(k, 0.0) + np.asarray(w, float)[..., None] * np.asarray(v if np.ndim(v) else (v,), float)
            for bone, R in self.hand(side).turns({k: np.broadcast_to(v, (n, v.shape[-1])) for k, v in total.items()}):
                self._turn(out, bone, R)

    def on_goals(self, keys):
        """A hand is on one thing at a time: a pose that names one has it on none of the others that the act names, and until it is said where a hand
        is, it is where the figure stands with it."""
        for h in self._controls.limbs:
            goals = dict.fromkeys(c for p in [self.stands, *keys.values()] for c in p if c[0] == h and isinstance(c[1], tuple) and c[1][0] == "on")
            for t, p in keys.items():
                mine = [c for c in p if c in goals]
                if mine:
                    keys[t] = Pose({**{g: 0.0 for g in goals if g not in mine}, **p._says}, p.of)

    # -- acting ----------------------------------------------------------------------------
    def act(self, poses, **how) -> "Acting":
        return Acting(self, poses, **how)

    def state(self, pose=None, t=0.0):
        """The rig in a pose alone, for a question or a picture."""
        return Acting(self, {0: pose or {}}, alive=0).state(np.atleast_1d(t))

    # -- pictures --------------------------------------------------------------------------
    @functools.cached_property
    def size(self):
        """The corners of the space it fills as it stands, of what is drawn."""
        S = self.state()
        P = np.concatenate([self.file.skins.points(n, S, "skin")[0] for n in self.file.skins.meshes if n not in self.card.hidden])
        return P.min(0), P.max(0)

    def view(self, S, of="face", wide=None, aside=.22, up=.02, turns=False):
        """Eyes for a picture of each moment. `of`: the "face"; the "body", from one place that sees all of it; or a hand, a foot or a place of the figure's
        own ("mouth"), which it then goes with. `wide`: metres across the picture there; `aside`: how far round to the figure's left it stands, in
        radians. Before a face it goes where the head goes, and turns with it only where that is asked (`turns`)."""
        way = np.array([math.sin(aside), -math.cos(aside), up])
        if of == "body":
            low, high = self.size
            wide = 1.12 * max(high[2] - low[2], .7 * (high[0] - low[0])) if wide is None else wide
            mid = np.array([*S.matrix(self.card.body["hips"])[:, :2, 3].mean(0), (low[2] + high[2]) / 2])
            return [draft.Eye(mid + 4 * wide * way, mid, wide)] * S.n
        if of != "face":
            limb = of.split(" ")[-1] in ("hand", "foot") and of.split(" ")[-1] in self.card.body
            at = S.matrix(self.card.side(self.card.body[of.split(" ")[-1]], of.split(" ")[0]))[:, :3, 3] if limb else self.own_places[of](S)
            wide = .28 if wide is None else wide
            return [draft.Eye(p + 4.6 * wide * way, p, wide) for p in at]
        wide = .36 if wide is None else wide
        b = self.card.body["head"][-1][0]
        M = S.matrix(b) @ self.rig.bones[b]["back"]
        mid = np.array(self.card.data["face_middle"], float)
        far = 4.6 * wide
        at = mid + far * way
        go = lambda p: M[:, :3, :3] @ p + M[:, :3, 3]  # noqa: E731
        if turns:
            return [draft.Eye(a, b_, wide, up=M[i, :3, :3] @ np.array([0, 0, 1.])) for i, (a, b_) in enumerate(zip(go(at), go(mid)))]
        # The way it looks is that of the head at its middle turn, held; so what turns is seen to turn.
        ahead = T.unit(np.median(np.einsum("nij,j->ni", M[:, :3, :3], np.array([0, -1., 0])), 0))
        yaw, pitch = toward(ahead)
        from_ = turned(yaw * .6 - aside + .22, pitch * .8, 0)[0] @ way
        return [draft.Eye(m + far * from_, m, wide) for m in go(mid)]

    def sheet(self, says=None, path=None, columns=8, size=240, of="face", wide=None, aside=.22):
        """A page of the face in each of the words it knows, or in those of `says`, `{"her words": pose}`; `of`, `wide` and `aside` as in `view`."""
        c = self._controls
        if says is None:
            says = {n: {n: 1} for n in c.whole["face"]} | {f"{p}: {s}": {p: s} for p in ("eyes", "brows", "mouth") for s in list(c.shapes[p])[1:] if not c.lacks(p, s)} | {w: {w: 1} for w in c.words}
        poses = {n: self.pose(v) for n, v in says.items()}
        self.on_goals(poses)
        poses = list(poses.values())
        keys = dict.fromkeys(k for p in poses for k in p)
        values = {k: np.array([p.get(k, self.stands.get(k, c.value_at_rest(k))) for p in poses]) for k in keys if k[0] != "gaze"}
        S = self.rig(self.said(values, len(poses), Gaze(_Still(len(poses)), [(0.0, (None, 0.0, True))])), len(poses))
        page = sheet.page(sheet.shots(self.file, S, self.view(S, of, wide, aside, turns=True), size, size, hidden=self.card.hidden), list(says), columns)
        if path:
            draft.write_png(path, page)
        return page


def _frame(f, p):
    """Rotations whose first axis is along f, the third as near p as it can be."""
    x = T.unit(np.asarray(f, float))
    z = p - x * (p * x).sum(-1, keepdims=True)
    z = T.unit(z)
    return np.stack([x, np.cross(z, x), z], -1)


class _Hand:
    """What a hand's bones say of it at rest: which way the fingers go, where the palm looks, and about what each joint curls."""

    def __init__(self, figure, side):
        c, B = figure.card, figure.rig.bones
        self.side = side
        self.bones = {f: [c.side(b, side) for b in bs] for f, bs in c.fingers.items()}
        at = lambda b: B[b]["rest"][:3, 3]  # noqa: E731
        wrist = at(c.side(c.body["hand"], side))
        first = {f: at(bs[0]) for f, bs in self.bones.items()}
        along = T.unit((first["index"] + first["pinky"]) / 2 - wrist)
        across = T.unit(first["index"] - first["pinky"])
        x = 1 if side == "left" else -1
        palm = T.unit(np.cross(along, across)) * x  # of a left hand that points left with its thumb forward: down
        self.along, self.palm, self.across = along, palm, T.unit(np.cross(palm, along)) * x
        self.frame = _frame(along, palm)
        self.x = x
        self.wrist, self.joints = wrist, {f: [at(b) for b in bs] for f, bs in self.bones.items()}
        ends = c.data.get("fingertips")  # bones past the last joints; without them the last joint is as long as the one before
        self.joints = {f: [*p, at(c.side(ends[f], side)) if ends else p[-1] + .8 * (p[-1] - p[-2])] for f, p in self.joints.items()}
        self.ways = {f: [T.unit(b - a) for a, b in zip(p, p[1:])] for f, p in self.joints.items()}
        self.knuckles = (first["index"] + first["pinky"]) / 2

    def grip(self, which, how):
        """Where the part of the hand is that is put on a place, from the wrist, in the hand's own frame: the "palm", the "fingers"' tips, between
        "pinch"ing thumb and forefinger, or the "wrist"."""
        if which == "wrist":
            return np.zeros(3)
        if which == "palm":
            return self.frame.T @ (.35 * self.wrist + .65 * self.knuckles + .012 * self.palm - self.wrist)
        tips, R = {}, {b: r[0] for b, r in self.turns({k: np.atleast_2d(np.asarray(v, float)) for k, v in how.items()})}
        for f, p in self.joints.items():
            M, at = np.eye(3), p[0]
            for b, u, v in zip(self.bones[f], p, p[1:]):
                M = M @ R[b]
                at = at + M @ (v - u)
            tips[f] = at
        first, other = ("thumb", "index") if which == "pinch" and "thumb" in tips else ("index", "middle" if "middle" in tips else "index")
        a = (tips[first] + tips[other]) / 2 + (.004 * self.palm - .010 * self.along if first == "thumb" else .008 * self.palm)
        return self.frame.T @ (a - self.wrist)

    def turns(self, how):
        """Each bone and its rotation in the figure's space, for the numbers of a held hand."""
        spread, order = how.get("spread"), [f for f in ("index", "middle", "ring", "pinky") if f in self.bones]
        for i, f in enumerate(order):
            for k, bone in enumerate(self.bones[f]):
                d = self.ways[f][k]
                axis = T.unit(np.cross(d, self.palm))
                R = _spun(axis, how[f][:, k])
                if k == 0 and spread is not None:
                    R = _spun(self.palm, spread[:, 0] * (1.5 - i) * -self.x) @ R
                yield bone, R
        if "thumb" in self.bones:
            a = how["thumb"]
            # The thumb swings round the hand's length over the palm, then its two joints curl toward the fingers' tips.
            yield self.bones["thumb"][0], _spun(self.along, a[:, 0] * self.x)
            for k, bone in enumerate(self.bones["thumb"][1:], 1):
                axis = T.unit(np.cross(self.ways["thumb"][k], T.unit(self.palm * .5 - self.across)))
                yield bone, _spun(axis, a[:, k])


def _spun(axis, by):
    c, s = np.cos(by)[:, None, None], np.sin(by)[:, None, None]
    x, y, z = axis
    K = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.eye(3) * c + s * K + (1 - c) * np.outer(axis, axis)


class _Still:
    """What `Gaze` asks of an act, for poses that go nowhere."""

    alive = 0.0

    def __init__(self, n):
        self.now = np.zeros(n)

    def darts(self, t):
        return 0.0, 0.0


class Gaze:
    """What an act's looks come to at each moment: how the head follows, where each eye aims, and how the lids go with them."""

    def __init__(self, acting, looks_):
        self.acting, self.looks, self.timed = acting, looks_, [None]  # [(seconds, (goal, head, blinks)), ...]

    def measured(self, figure):
        """By what angle each look goes, found once from where the head is then."""
        A = self.acting
        t = np.array([max(s, 0.0) for s, _ in self.looks])
        values = A.values(t)
        out = figure.said(values, len(t))
        S = figure.rig(out, len(t))
        mid, frame = self._head(figure, out, S)
        D = np.stack([self._way(figure, g, S, A.told(t))[k] for k, (_, (g, _, _)) in enumerate(self.looks)])
        self.timed, was = [], None
        for k, (s, (g, share, blinks)) in enumerate(self.looks):
            d = D[k]
            if was is None:
                self.timed.append(None)  # she begins with it
            else:
                turn = float(np.arccos(np.clip(d @ was, -1, 1)))
                yaw, pitch = toward(frame[k].T @ d)
                y0, p0 = toward(frame[k].T @ was)
                self.timed.append(looks.Look(s, turn, max(share, .25) * math.hypot(yaw - y0, pitch - p0), blinks))
            was = d
        return self

    def _head(self, figure, out, S):
        """Where the eyes' middle is and how the head stands before it turns of itself."""
        mid = sum(figure.eye(S, s) for s in ("left", "right")) / 2
        first = figure.card.body["head"][0][0]
        return mid, S.matrix(first)[:, :3, :3] @ figure.rig.bones[first]["rest"][:3, :3].T

    def _way(self, figure, goal, S, t):
        """The direction from between the eyes to a goal, and for none straight ahead."""
        mid, frame = self._head(figure, None, S)
        if goal is None:
            return frame @ np.array([0, -1., 0])
        return T.unit(figure.where(goal, S, t) - mid)

    def _shares(self, t, which):
        """How much of each look there is at each moment: of the eyes' or of the head's way."""
        out = [np.ones(len(t))]
        for L in self.timed[1:]:
            s = L.eyes(t) if which == "eyes" else L.heads(t)
            out = [o * (1 - s) for o in out] + [s]
        return out

    def __call__(self, figure, out, head, n):
        t = self.acting.now
        S = figure.rig(out, n)
        _, frame = self._head(figure, out, S)
        yaw, pitch = 0.0, 0.0
        for (s, (g, share, _)), w in zip(self.looks, self._shares(t, "head")):
            if g is None:
                a, b = head[:, 0], head[:, 1]
            else:
                a, b = toward(np.einsum("nji,nj->ni", frame, self._way(figure, g, S, t)))
                more = np.stack([a - head[:, 0], b - head[:, 1]], 1)
                need = np.stack([_over(more[:, 0], figure.reach[0], figure.reach[0]), _over(more[:, 1], figure.reach[2], figure.reach[1])], 1)
                a, b = (head[:, i] + share * more[:, i] + (1 - share) * need[:, i] for i in (0, 1))
            yaw, pitch = yaw + w * a, pitch + w * b
        down = 0.0
        for L in self.timed[1:]:
            down = np.maximum(down, L.lids(t))
        live = self.acting.alive
        sway = [live * a * looks.sway(t, figure.seed + k, f) for k, (a, f) in enumerate(((.012, 1.0), (.009, 1.2), (.010, .8)))]
        return np.stack([yaw + sway[0], pitch + sway[1], head[:, 2] + sway[2]], 1), {}, down * np.ones(n)

    def aims(self, figure, out, n, values):
        """Aims the eyes; how far the lids go with them comes back."""
        t, c = self.acting.now, figure.card
        S = figure.rig(out, n)
        mid, _ = self._head(figure, out, S)
        to = 0.0
        far = 0.0
        last = c.body["head"][-1][0]
        H = S.matrix(last)[:, :3, :3] @ figure.rig.bones[last]["rest"][:3, :3].T
        for (s, (g, _, _)), w in zip(self.looks, self._shares(t, "eyes")):
            d = H @ np.array([0, -1., 0]) if g is None else figure.where(g, S, t) - mid
            r = np.linalg.norm(d, axis=1, keepdims=True) if g is not None else np.full((n, 1), 1.5)
            to, far = to + w[:, None] * T.unit(d), far + w[:, None] / np.maximum(r, .12)
        look = lambda k: np.asarray(values.get(("face", ("number", f"look {k}")), 0.0)) * np.ones(n)  # noqa: E731
        yaw, pitch = toward(np.einsum("nji,nj->ni", H, T.unit(to)))
        jit = self.acting.darts(t)
        side, high, low = figure.reach
        yaw, pitch = yaw + side * look("x") + jit[0], pitch + high * look("y") + jit[1]
        yaw, pitch = _within(yaw, 1.08 * side, 1.08 * side), _within(pitch, 1.1 * low, 1.1 * high)
        d = np.stack([np.sin(yaw) * np.cos(pitch), -np.cos(yaw) * np.cos(pitch), np.sin(pitch)], 1)
        d, r = np.einsum("nij,nj->ni", H, d), 1 / far
        for s in ("left", "right"):
            eye = figure.eye(S, s)
            figure._aim(out, s, eye, mid + d * r + (1 - c.eyes.get("converge", 1.0)) * (eye - mid), H, n)
        up, down = np.clip(pitch / high, 0, 1.2), np.clip(-pitch / low, 0, 1.2)
        aside, other = np.clip(yaw / side, 0, 1.2), np.clip(-yaw / side, 0, 1.2)
        return {"eyeLookOutLeft": aside, "eyeLookInRight": aside, "eyeLookOutRight": other, "eyeLookInLeft": other, "eyeLookUpLeft": up, "eyeLookUpRight": up, "eyeLookDownLeft": down, "eyeLookDownRight": down}


def _over(v, low, high):
    """What of an angle lies past what the eyes reach."""
    return np.where(v > high, v - high, np.where(v < -low, v + low, 0.0))


def _within(v, low, high):
    """An angle that comes to its end softly."""
    lim = np.where(v > 0, high, low)
    u = np.abs(v) / lim
    return np.sign(v) * lim * np.where(u < .8, u, .8 + .2 * np.tanh((u - .8) / .2))


class Acting:
    """Poses at their seconds, as a figure goes through them: `girl.act({0: BENT, 4.4: {"gaze": clock}})`.

    A change takes no longer than `within` (seconds, or a dict by part), and until then she holds still; a moment that is a pair, `(5.2, 6.4)`,
    says when a change begins and when it is there. `overlap`: how much later than the eyes each part comes. `blinks`: moments at which she
    blinks; `alive` (0 to 1): breath, blinks of her own, and the small unrest of eyes and head."""

    def __init__(self, figure: Figure, poses: Mapping, *, within=None, overlap=None, push: float = 0.0, blinks=(), alive: float = 1.0, seconds: float | None = None):
        self.figure, self.alive = figure, float(alive)
        c, keys, begins, gazes = figure._controls, {}, {}, []
        for at, p in poses.items():
            start, t = at if isinstance(at, tuple) else (None, at)
            p = p if isinstance(p, Pose) else c.pose(p)
            says = dict(p._says)
            if ("gaze", "at") in says:
                gazes.append((float(t), says.pop(("gaze", "at"))))
            keys[float(t)] = Pose(says, c)
            if start is not None:
                begins[float(t)] = float(start)
        self.seconds = float(seconds if seconds is not None else max(keys) + .6)
        figure.on_goals(keys)
        within = {**WITHIN, **(within if isinstance(within, Mapping) else {} if within is None else dict.fromkeys(WITHIN, within))}
        overlap = {**OVERLAP, **(overlap or {})}
        hands = [h for h in c.hands]
        whole = {n: v for n, v in within.items() if n is ... or n not in ("hands",) or hands}
        self.ways = act(keys, figure.stands, overlap={n: v for n, v in overlap.items() if n != "hands" or hands}, push=push, within=whole, begins=begins) if any(len(p) for p in keys.values()) else {}
        self.now = None
        self.gaze = Gaze(self, sorted(gazes, key=lambda g: g[0]) if gazes and min(g[0] for g in gazes) == 0 else [(0.0, (None, 0.0, True)), *sorted(gazes, key=lambda g: g[0])])
        self.gaze.measured(figure)
        turns = [L.begins for L in self.gaze.timed[1:] if L.deep > .3]
        self.blinks = sorted([*blinks, *looks.blinks(figure.seed, self.seconds + 1, self.alive, (*blinks, *turns))])
        rng = np.random.default_rng(figure.seed + 7)
        at, self._darts = 0.0, []
        while at < self.seconds + 1:
            at += float(rng.gamma(3.0, .28)) + .25
            self._darts.append((at, *(rng.normal(0, 1, 2) * (.55 * _D, .30 * _D))))

    def told(self, t):
        return np.atleast_1d(np.asarray(t, float))

    def values(self, t):
        t = self.told(t)
        out = {c: w(t) for c, w in self.ways.items()}
        out["_t"] = t
        return out

    def darts(self, t):
        """The small unrest of eyes that rest on something: a jump of half a degree every second or so."""
        x, y = np.zeros(len(t)), np.zeros(len(t))
        px = py = 0.0
        for at, a, b in self._darts if self.alive else ():
            s = looks.smooth((t - at) / .035)
            x, y, px, py = x + (a - px) * s, y + (b - py) * s, a, b
        return self.alive * x, self.alive * y

    def said(self, t):
        t = self.told(t)
        self.now, values = t, self.values(t)
        b, w = ("face", ("number", "blink")), ("face", ("number", "breath"))
        down = values.get(b, 0.0) * np.ones(len(t))
        for at in self.blinks:
            down = np.maximum(down, looks.blink(t, at))
        values[b] = down
        values[w] = values.get(w, 0.0) + self.alive * .32 * (looks.breath(t, self.figure.seed) - .3)
        return self.figure.said(values, len(t), self.gaze)

    def state(self, t):
        return self.figure.rig(self.said(t), len(self.told(t)))

    def points(self, mesh, t, until="cage"):
        return self.figure.file.skins.points(mesh, self.state(t), until)

    def strip(self, start=0.0, stop=None, every=.125, path=None, columns=8, size=240, of="face", wide=None, aside=.22, eye=None, names=True):
        """Consecutive moments of it, each with its second and what moves: `of` the face or another part, as `view` has it, or by an `eye` of your own
        (one, or one for each moment)."""
        t = np.arange(start, (self.seconds if stop is None else stop) + 1e-6, every)
        S = self.state(t)
        F = self.figure
        eyes = eye if eye is not None else F.view(S, of, wide, aside)
        words = [f"{x:.2f}" for x in t]
        if names:
            words = [w + self.moves(x, every) for w, x in zip(words, t)]
        page = sheet.page(sheet.shots(F.file, S, eyes, size, size, hidden=F.card.hidden), words, columns)
        if path:
            draft.write_png(path, page)
        return page

    def moves(self, t, every):
        """What changes between a moment and the next, in words."""
        a, b, out = self.values(t), self.values(t + every), {}
        for c in self.ways:
            x, y = float(a[c][0]), float(b[c][0])
            what = c[1]
            if abs(x - y) > .02 and not (isinstance(what, tuple) and what[0] in ("on", "by", "with", "fingers", "palm") or isinstance(what, tuple) and what[0] == "drawing" and what[1] in ("rest", "relaxed")):
                part = "" if c[0] == "face" else c[0] + " "
                out[f"{part}{what if isinstance(what, str) else what[1]}"] = y
            elif abs(x - y) > .02 and what[0] != "drawing":
                out[c[0]] = None
        for k in [k for k in out if k.startswith("left ")]:  # both sides at once
            two = k[5:].split(" ")
            if out.get("right " + k[5:], 1e9) == out[k]:
                out[" ".join([two[0] + "s", *two[1:]])] = out.pop(k)
                del out["right " + k[5:]]
        out = [k if v is None else f"{k} {v:.2f}" for k, v in out.items()]
        for (at, _), L in zip(self.gaze.looks, self.gaze.timed):
            if L is not None and L.begins < t + every and L.ends > t:
                out.append("looks")
        if any(at - .075 < t + every and at + .2 > t for at in self.blinks):
            out.append("blinks")
        return "\n" + "\n".join(out[:3]) if out else ""


__all__ = ["Acting", "Figure"]
