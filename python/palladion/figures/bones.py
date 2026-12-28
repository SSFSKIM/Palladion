"""An artist's rig worked out for many moments at once: bones, constraints, drivers, actions, curved bones, as Blender means them.

`Rig(data)` takes what `tools/figures/blend_rig.py` wrote, `rig(pose, n)` a pose: `{"bone|location": array of n x 3 or 3, "bone|rotation_euler": ...,
"bone|prop:name": ...}`. What comes back has `matrix[bone]` (n x 4 x 4 in the rig's space), `pieces[bone]` of a curved bone, and the
numbers that drivers gave. This is the slow, plain form: what the engine's own evaluator is held against."""
import ast
import functools
import math
import re

from . import turns as T
from .tape import V, block, np, plainly

AXES = {"X": 0, "Y": 1, "Z": 2}
FULL, CHANNELS = "FULL", {"location": 3, "rotation_euler": 3, "rotation_quaternion": 4, "scale": 3}
FUN = dict(max=np.maximum, min=np.minimum, pow=lambda a, b: np.power(np.asarray(a, float), b), abs=np.abs, sin=np.sin, cos=np.cos, tan=np.tan, sqrt=np.sqrt, radians=np.radians, degrees=np.degrees,
           clamp=lambda x, a=0., b=1.: np.clip(x, a, b), atan2=np.arctan2, asin=np.arcsin, acos=np.arccos, exp=np.exp, log=np.log, floor=np.floor, ceil=np.ceil, round=np.round, fabs=np.abs,
           lerp=lambda a, b, t: a + (b - a) * t, int=np.trunc, float=np.asarray, bool=lambda x: np.asarray(x) != 0)
#: Where Blender holds what is written into these.
HELD = {"influence": (0, 1), "weight": (0, 1), "value": (0, 1)}


class Circle(ValueError):
    pass


def formula(text):
    """A driver's own formula over its variables; `and`, `or`, `not` and `a if c else b` hold for arrays too."""
    def go(n, v):
        k = type(n)
        if k is ast.Constant:
            return n.value
        if k is ast.Name:
            return v[n.id] if n.id in v else {"pi": math.pi, "True": 1., "False": 0., "e": math.e}[n.id]
        if k is ast.BinOp:
            a, b = go(n.left, v), go(n.right, v)
            return {ast.Add: lambda: a + b, ast.Sub: lambda: a - b, ast.Mult: lambda: a * b, ast.Div: lambda: a / b, ast.Pow: lambda: FUN["pow"](a, b), ast.Mod: lambda: np.mod(a, b), ast.FloorDiv: lambda: np.floor(a / b)}[type(n.op)]()
        if k is ast.UnaryOp:
            a = go(n.operand, v)
            return -a if type(n.op) is ast.USub else a if type(n.op) is ast.UAdd else np.asarray(a) == 0
        if k is ast.Compare:
            out, a = True, go(n.left, v)
            for op, c in zip(n.ops, n.comparators):
                b = go(c, v)
                out = np.logical_and(out, {ast.Eq: np.equal, ast.NotEq: np.not_equal, ast.Lt: np.less, ast.LtE: np.less_equal, ast.Gt: np.greater, ast.GtE: np.greater_equal}[type(op)](a, b))
                a = b
            return out * 1.
        if k is ast.BoolOp:
            out = go(n.values[0], v)
            for x in n.values[1:]:
                b = go(x, v)
                out = np.where(np.asarray(out) != 0, b, out) if type(n.op) is ast.And else np.where(np.asarray(out) != 0, out, b)
            return out
        if k is ast.IfExp:
            return np.where(np.asarray(go(n.test, v)) != 0, go(n.body, v), go(n.orelse, v))
        if k is ast.Call and n.func.id in FUN:
            return FUN[n.func.id](*(go(a, v) for a in n.args))
        raise ValueError(f"{text!r}: {ast.dump(n)[:60]} is not known in a driver")
    tree = ast.parse(text.strip(), mode="eval").body
    return lambda v: go(tree, v)


class Curve:
    """A curve through keys: straight, held, or as its handles say."""

    def __init__(self, data):
        K = data["k"]
        self.x, self.y = np.array([k[3] for k in K], float), np.array([k[4] for k in K], float)
        self.kind, self.pieces = [k[0] for k in K], []
        for a, b in zip(K, K[1:]):
            p = np.array([[a[3], a[4]], [a[5], a[6]], [b[1], b[2]], [b[3], b[4]]], float)
            h1, h2, w = p[0] - p[1], p[3] - p[2], p[3, 0] - p[0, 0]
            long = abs(h1[0]) + abs(h2[0])
            if long > w and long:  # handles that pass each other are shortened
                p[1], p[2] = p[0] - h1 * (w / long), p[3] - h2 * (w / long)
            self.pieces.append(p)
        rise = lambda dx, dy: dy / dx if dx else 0.  # noqa: E731
        go = data["extend"] == "LINEAR"
        a, b = K[0], K[-1]
        line = lambda k: k[0] == "LINEAR" and len(K) > 1  # noqa: E731
        self.before = 0. if not go else rise(K[1][3] - a[3], K[1][4] - a[4]) if line(a) else rise(a[3] - a[1], a[4] - a[2])
        self.after = 0. if not go else rise(b[3] - K[-2][3], b[4] - K[-2][4]) if line(b) else rise(b[5] - b[3], b[6] - b[4])

    def __call__(self, t):
        if isinstance(t, V):
            return _along(self, t)
        t = np.asarray(t, float)
        out = np.where(t <= self.x[0], self.y[0] + (t - self.x[0]) * self.before, self.y[-1] + (t - self.x[-1]) * self.after)
        for i, p in enumerate(self.pieces):
            at = (t > self.x[i]) & (t < self.x[i + 1])
            if not at.any():
                continue
            u = t[at]
            if self.kind[i] == "CONSTANT" or p[0, 1] == p[1, 1] == p[2, 1] == p[3, 1]:
                v = np.full(len(u), p[0, 1])
            elif self.kind[i] == "LINEAR":
                v = p[0, 1] + (p[3, 1] - p[0, 1]) * (u - p[0, 0]) / (p[3, 0] - p[0, 0])
            elif self.kind[i] == "BEZIER":
                lo, hi = np.zeros(len(u)), np.ones(len(u))
                at_ = lambda s, c: ((1 - s) ** 3 * p[0, c] + 3 * (1 - s) ** 2 * s * p[1, c] + 3 * (1 - s) * s * s * p[2, c] + s ** 3 * p[3, c])  # noqa: E731, B023
                for _ in range(48):
                    m = (lo + hi) / 2
                    less = at_(m, 0) < u
                    lo, hi = np.where(less, m, lo), np.where(less, hi, m)
                v = at_((lo + hi) / 2, 1)
            else:
                raise ValueError(f"keys that go as {self.kind[i]}")
            out[at] = v
        exact = t[:, None] == self.x[None]
        return np.where(exact.any(1), self.y[exact.argmax(1)], out)

    def row(self):
        """Its numbers as the engine takes them (tape.laid_out)."""
        way = {"CONSTANT": 0, "LINEAR": 1, "BEZIER": 2}
        return np.array([len(self.x), self.before, self.after, *self.x, *self.y, *(v for k, p in zip(self.kind, self.pieces) for v in (way[k], *p.ravel()))], float)


@block("Curve", ("option", 1), 1)
def _along(curve, t):
    return curve(t)


class Rig:
    def __init__(self, data):
        self.bones = {b["name"]: b for b in data["bones"]}
        self.names, self.shapes = list(self.bones), data["shapes"]
        for b in self.bones.values():
            b["rest"] = np.array(b["rest"], float)
            b["back"] = np.linalg.inv(b["rest"])
        for b in self.bones.values():
            b["offset"] = self.bones[b["parent"]]["back"] @ b["rest"] if b["parent"] else b["rest"]
        self.actions = {n: {bone: [(w, i, Curve(k)) for w, i, k in cs] for bone, cs in a.items()} for n, a in data["actions"].items()}
        self.drivers, self.at = [], {}
        for d in data["drivers"]:
            if d["mute"]:
                continue
            if any(t["bone"] and t["bone"] not in self.bones for v in d["vars"] for t in v["targets"]):
                continue  # it can't be worked out, and what it wrote last stays
            bad = [m for m in d["mods"] if m[0] != "GENERATOR" or m[1] != [0., 1.]]
            if bad:
                raise ValueError(f"{d['path']}: a driver changed by {bad}")
            d["run"], d["curve"] = formula(d["expr"]) if d["type"] == "SCRIPTED" else None, Curve(d["keys"]) if d["keys"]["k"] and not d["mods"] else None
            self.at[d["owner"], d["path"], d["index"]] = len(self.drivers)
            self.drivers.append(d)
        self.given = {}  # of a constraint, by where it is: which of its numbers a driver gives
        for o, p, _ in self.at:
            if o == "rig" and (cut := p.rfind('"].')) > 0 and ".constraints[" in p and "." not in p[cut + 3:] and not p.endswith(".influence"):
                self.given.setdefault(p[:cut + 3], []).append(p)
        self.chains = {}
        for b in self.bones.values():
            for k in b["constraints"]:
                if k["type"] == "IK" and not k["mute"]:
                    chain = [b["name"]]
                    while len(chain) != k["chain_count"] and self.bones[chain[-1]]["parent"]:
                        chain.append(self.bones[chain[-1]]["parent"])
                    for c in chain:
                        self.chains[c] = b["name"]
                    b["chain"] = chain[::-1]

    def __call__(self, pose=None, n=1):
        return State(self, pose or {}, n)


class State:
    """The rig in one pose, or in one for each of n moments. Everything is worked out when it is asked for."""

    def __init__(self, rig, pose, n):
        self.rig, self.n, self.said = rig, n, {}
        for at, v in pose.items():
            b, what = at.split("|", 1)
            if b not in rig.bones:
                raise KeyError(f"no bone {b!r}")
            self.said[b, what] = np.broadcast_to(np.asarray(v, float), (n, CHANNELS[what]) if what in CHANNELS else (n,))
        self._been, self._busy = {}, []

    def _once(self, key, make):
        if key not in self._been:
            if key in self._busy:
                raise Circle(" > ".join(map(str, [*self._busy[self._busy.index(key):], key])))
            self._busy.append(key)
            self._been[key] = make()
            self._busy.pop()
        return self._been[key]

    # -- numbers -------------------------------------------------------------------------
    def driven(self, path, index=0, owner="rig"):
        i = self.rig.at.get((owner, path, index))
        return None if i is None else self._once(("number", owner, path, index), lambda: self._driver(self.rig.drivers[i]))

    def _driver(self, d):
        v = [self._variable(d, x) for x in d["vars"]]
        out = np.mean(v, axis=0) if d["type"] == "AVERAGE" else np.sum(v, axis=0) if d["type"] == "SUM" else d["run"]({x["name"]: y for x, y in zip(d["vars"], v)})
        out = np.broadcast_to(np.nan_to_num(np.asarray(out, float), nan=0., posinf=0., neginf=0.), (self.n,))
        if d["curve"] is not None:
            out = d["curve"](out)
        held = HELD.get(d["path"].rsplit(".", 1)[-1])
        return out if held is None else np.clip(out, *held)

    def _variable(self, d, x):
        t = x["targets"][0]
        if x["type"] == "SINGLE_PROP":
            return self._property(d, t["path"], t["id"])
        if x["type"] == "LOC_DIFF":
            a, b = (self.matrix(t["bone"])[:, :3, 3] for t in x["targets"])
            return np.linalg.norm(a - b, axis=1)
        if x["type"] != "TRANSFORMS":
            raise ValueError(f"{d['path']}: a variable of the kind {x['type']}")
        b, c = t["bone"], t["channel"]
        M = self.matrix(b) if t["space"] == "WORLD_SPACE" else self.local(b) if t["space"] == "LOCAL_SPACE" else self.channels(b)
        if c == "SCALE_AVG":
            return np.cbrt(T.volume(M))
        axis = AXES.get(c[-1])
        if c.startswith("SCALE"):
            return np.linalg.norm(M[:, :3, axis], axis=1)
        if c.startswith("LOC"):
            return M[:, axis, 3]
        return self.angles(M, t["mode"], self.order(b), t["mode"].startswith("SWING"))[:, 1 + (axis if axis is not None else -1)]

    def angles(self, M, mode, order, angles):
        """Four numbers for a turn in one of the ways of saying it: w and x, y, z."""
        out = np.zeros((self.n, 4))
        if mode == "AUTO" or mode in T.ORDERS:
            out[:, 1:] = T.to_euler(M, order if mode == "AUTO" else mode)
            return out
        q = T.to_quat(M)
        if mode == "QUATERNION":
            return self._pseudo(q, -1) if angles else q
        a = AXES[mode[-1]] + 1
        t = np.arctan2(q[:, a], q[:, 0])
        back = np.zeros((self.n, 4))
        back[:, 0], back[:, a] = np.cos(t), -np.sin(t)
        s = _times(q, back)
        if angles:
            s = self._pseudo(s, a - 1)
        s[:, a] = 2 * t
        return s

    @staticmethod
    def _pseudo(q, but):
        out = 2 * np.arcsin(np.clip(q, -1, 1))
        out[:, 0] = 2 * np.arccos(np.clip(q[:, 0], -1, 1))
        if but >= 0:
            out[:, but + 1] = q[:, but + 1]
        return out

    def _property(self, d, path, of=None):
        if m := re.fullmatch(r'pose\.bones\["(.+?)"\]\["(.+?)"\]', path):
            b, p = m.groups()
            got = self.driven(path)
            if got is not None:
                return got
            return self.said.get((b, "prop:" + p), np.full(self.n, float(self.rig.bones[b]["props"].get(p, 0.))))
        if m := re.fullmatch(r'pose\.bones\["(.+?)"\]\.(\w+)\[(\d)\]', path):
            return self.channel(m[1], m[2])[:, int(m[3])]
        if m := re.fullmatch(r'(?:pose|data)\.bones\["(.+?)"\]\.(bone\.)?(length|hide)', path):
            b = self.rig.bones[m[1]]
            return np.zeros(self.n) if m[3] == "hide" else np.full(self.n, b["length"]) if m[2] else b["length"] * np.linalg.norm(self.matrix(m[1])[:, :3, 1], axis=1)
        if path == "name":
            return np.zeros(self.n)
        if (shape := self.rig.shapes.get(of)) and (m := re.fullmatch(r'key_blocks\["(.+?)"\]\.value', path)):
            got = self.driven(path, 0, "keys:" + shape[0])
            return np.full(self.n, float(shape[1][m[1]])) if got is None else got
        raise ValueError(f"{d['owner']} {d['path']} reads {path!r}")

    # -- a bone's own channels -----------------------------------------------------------
    def mode(self, b):
        if (b, "rotation_quaternion") in self.said:
            return "QUATERNION"
        m = self.driven(f'pose.bones["{b}"].rotation_mode')
        return self.rig.bones[b]["mode"] if m is None else ("QUATERNION", "XYZ", "XZY", "YXZ", "YZX", "ZXY", "ZYX", "AXIS_ANGLE")[int(m[0])]

    def order(self, b):
        m = self.mode(b)
        return m if m in T.ORDERS else "XYZ"

    def channel(self, b, what):
        v = self.said.get((b, what))
        if v is None:
            v = np.broadcast_to(np.array(self.rig.bones[b][{"rotation_euler": "euler", "rotation_quaternion": "quaternion"}.get(what, what)], float), (self.n, CHANNELS[what]))
        for i in range(CHANNELS[what]):
            if (x := self.driven(f'pose.bones["{b}"].{what}', i)) is not None:
                v = v.copy()
                v[:, i] = x
        return v

    def channels(self, b):
        """The matrix of what a pose says of a bone."""
        return self._once(("said", b), lambda: self._composed(self.mode(b), lambda w: self.channel(b, w)))

    def _composed(self, mode, of):
        R = T.from_quat(of("rotation_quaternion")) if mode == "QUATERNION" else T.from_euler(of("rotation_euler"), mode)
        return T.join(of("location"), R, of("scale"))

    # -- from a bone's own space to the rig's --------------------------------------------
    def _parent(self, b):
        """The matrices that a bone's turn and its place go through, and what it is stretched by afterwards."""
        return self._once(("parent", b), lambda: self._parent_of(b))

    def _parent_of(self, b):
        d, n = self.rig.bones[b], self.n
        off, up = np.broadcast_to(d["offset"], (n, 4, 4)), d["parent"]
        if up is None:
            return off, off if d["local_location"] else T.join(off[:, :3, 3], T.eye(n, 3)), None
        P, how, post = self.matrix(up), d["inherit_scale"], None
        if d["inherit_rotation"] and how == FULL:
            turn = P @ off
        else:
            if d["inherit_rotation"]:
                A = P.copy()
                if how in ("NONE", "AVERAGE"):
                    A = T.right_angles(P)
                elif how == "ALIGNED":
                    A = T.right_angles(P, normal=False)
                    post = T.size(A)
                    A[:, :3, :3] = T.straight(A[:, :3, :3])
                elif how == "NONE_LEGACY":
                    A[:, :3, :3] = T.straight(A[:, :3, :3])
            else:
                A = np.broadcast_to(self.rig.bones[up]["rest"], (n, 4, 4)).copy()
                if how == FULL:
                    A[:, :3, :3] = T.straight(A[:, :3, :3]) * T.size(P)[:, None]
                elif how in ("FIX_SHEAR", "ALIGNED"):
                    s = T.size(T.right_angles(P, normal=False))
                    if how == "ALIGNED":
                        post = s
                    else:
                        A[:, :3, :3] = T.straight(A[:, :3, :3]) * s[:, None]
            if how == "AVERAGE":
                A[:, :3, :3] *= np.cbrt(np.abs(T.volume(P)))[:, None, None]
            turn = A @ off
            if how == "FIX_SHEAR":
                turn = T.right_angles(turn, normal=False)
        if d["local_location"]:
            return turn, P @ off, post
        return turn, T.join((P @ off)[:, :3, 3], P[:, :3, :3]), post

    def raise_(self, b, M):
        turn, place, post = self._parent(b)
        out = turn @ M
        out[:, :3, 3] = (place[:, :3, :3] @ M[:, :3, 3:])[:, :, 0] + place[:, :3, 3]
        if post is not None:
            out[:, :3, :3] *= post[:, None]
        return out

    def lower(self, b, M):
        turn, place, post = self._parent(b)
        M = M.copy()
        if post is not None:
            pass
        A, B = np.linalg.inv(turn), np.linalg.inv(place)
        out = A @ M
        out[:, :3, 3] = (B[:, :3, :3] @ M[:, :3, 3:])[:, :, 0] + B[:, :3, 3]
        if post is not None:
            out[:, :3, :3] /= post[:, None]
        return out

    def local(self, b):
        """Where a bone came to, constraints and all, in its own space."""
        return self._once(("local", b), lambda: self.lower(b, self.matrix(b)))

    def matrix(self, b):
        """Where a bone came to, in the rig's space."""
        if not b:
            return T.eye(self.n)
        chain = self.rig.chains.get(b)
        if chain is not None:
            return self._once(("chain", chain), lambda: self._solve(chain))[b]
        return self._once(("bone", b), lambda: self._constrained(b, self.raise_(b, self.channels(b))))

    def tail(self, b):
        M = self.matrix(b)
        return M[:, :3, 3] + M[:, :3, 1] * self.rig.bones[b]["length"]

    # -- constraints ---------------------------------------------------------------------
    def influence(self, b, k):
        v = self.driven(f'pose.bones["{b}"].constraints["{k["name"]}"].influence')
        return np.full(self.n, float(k["influence"])) if v is None else v

    def _told(self, b, k):
        """A constraint with those of its numbers that drivers give."""
        at = f'pose.bones["{b}"].constraints["{k["name"]}"].'
        given = self.rig.given.get(at)
        return {**k, **{p[len(at):]: self.driven(p) for p in given}} if given else k

    def _constrained(self, b, M):
        for k in self.rig.bones[b]["constraints"]:
            if k["mute"] or k["type"] == "IK":
                continue
            much = self.influence(b, k)
            if not much.any():
                continue
            do = getattr(self, "_" + k["type"].lower(), None)
            if do is None:
                raise ValueError(f"{b}: a constraint of the kind {k['type']}")
            k, space = self._told(b, k), k["owner_space"]
            own = self.lower(b, M) if space == "LOCAL" else M
            new = do(b, k, own)
            if space == "LOCAL":
                new = self.raise_(b, new)
            M = new if (much == 1).all() else np.where((much == 0)[:, None, None], M, np.where((much == 1)[:, None, None], new, T.between(M, new, much)))
        return M

    def target(self, k, i=0, plain=False):
        """The matrix of what a constraint goes by."""
        b = k["targets"][i][0]
        at = 0. if plain else k.get("head_tail", 0.)
        if k["target_space"] == "LOCAL":
            if at > 1e-6:
                raise ValueError("a place along a bone in its own space")
            return self.local(b)
        M = self.matrix(b)
        if at < 1e-6 and not k.get("use_bbone_shape"):
            return M
        M = M.copy()
        if k.get("use_bbone_shape") and self.rig.bones[b].get("curved"):
            P, (i, f) = self.pieces(b), _piece(at, self.rig.bones[b]["curved"]["segments"])
            if k["type"] == "COPY_TRANSFORMS":
                return M @ T.between(P[:, i], P[:, i + 1], f)
            loc = P[:, i, :3, 3] * (1 - f) + P[:, i + 1, :3, 3] * f
            M[:, :3, 3] += (M[:, :3, :3] @ loc[:, :, None])[:, :, 0]
        else:
            M[:, :3, 3] += M[:, :3, 1] * self.rig.bones[b]["length"] * at
        return M

    def _copy_location(self, b, k, M):
        t, out = self.target(k)[:, :3, 3], M.copy()
        for i, a in enumerate("xyz"):
            if k["use_" + a]:
                out[:, i, 3] = t[:, i] * (-1 if k["invert_" + a] else 1) + (M[:, i, 3] if k["use_offset"] else 0)
        return out

    def _copy_rotation(self, b, k, M):
        order = self.order(b) if k["euler_order"] == "AUTO" else k["euler_order"]
        loc, R, s = T.split(M)
        own = T.to_euler(M, order)
        e, how = T.to_near_euler(T.right_angles(self.target(k)), own, order), k["mix_mode"]
        for i, a in enumerate("xyz"):
            if not k["use_" + a]:
                e[:, i] = own[:, i] if how in ("OFFSET", "REPLACE") else 0
                continue
            if how == "OFFSET":
                turn = np.zeros((self.n, 3))
                turn[:, i] = own[:, i]
                e = T.to_euler(T.from_euler(e, order) @ T.from_euler(turn, order), order)
            if k["invert_" + a]:
                e[:, i] *= -1
        if how == "ADD":
            e = e + own
        new = T.from_euler(T.near(e, own), order)
        return T.join(loc, new @ R if how == "BEFORE" else R @ new if how == "AFTER" else new, s)

    def _copy_scale(self, b, k, M):
        if k["use_offset"] or k["use_add"] or k["use_make_uniform"] or k["power"] != 1:
            raise ValueError(f"{b}: a way of copying scale that isn't known")
        own, t, out = T.size(M), T.size(self.target(k)), M.copy()
        for i, a in enumerate("xyz"):
            if k["use_" + a]:
                out[:, :3, i] *= (t[:, i] / np.maximum(own[:, i], T.EPS))[:, None]
        return out

    def _copy_transforms(self, b, k, M):
        return self._mixed(k, M, self.target(k))

    @staticmethod
    def _mixed(k, A, B):
        how = k["mix_mode"]
        if how == "REPLACE":
            return B
        if how in ("AFTER", "BEFORE"):
            return T.aligned(A, B) if how == "AFTER" else T.aligned(B, A)
        if how in ("AFTER_FULL", "BEFORE_FULL"):
            return A @ B if how == "AFTER_FULL" else B @ A
        raise ValueError(f"{k['name']}: mixed as {how}")

    def _damped_track(self, b, k, M):
        axis = k["track_axis"]
        v = M[:, :3, AXES[axis[-1]]] * (-1 if "NEGATIVE" in axis else 1)
        v = T.unit(v)
        t = T.unit(self.target(k)[:, :3, 3] - M[:, :3, 3], v)
        c = np.cross(v, t)
        side = np.linalg.norm(c, axis=1)
        a = np.arccos(np.clip((v * t).sum(1), -1, 1))
        R = T.from_axis(T.unit(c, np.array([0., 1, 0])), np.where(side > 0, a, 0))
        out = M.copy()
        out[:, :3, :3] = R @ M[:, :3, :3]
        return out

    def _stretch_to(self, b, k, M):
        if k["keep_axis"] != "PLANE_X":
            raise ValueError(f"{b}: a stretch that keeps {k['keep_axis']}")
        own = T.size(M)
        v = M[:, :3, 3] - self.target(k)[:, :3, 3]
        far = np.linalg.norm(v, axis=1)
        v = T.unit(v)
        long = k["rest_length"] or self.rig.bones[b]["length"]
        s = np.stack([np.ones(self.n), far / long, np.ones(self.n)], 1)
        bulge = np.power(long / np.maximum(far, 1e-12), k["bulge"])
        for side, limit in ((1, "max"), (-1, "min")):
            if k["use_bulge_" + limit]:
                most = max(k["bulge_max"], 1.) if side > 0 else min(k["bulge_min"], 1.)
                hard, room = np.minimum(bulge, most) if side > 0 else np.maximum(bulge, most), abs(most - 1)
                soft = 1 + side * room * np.arctan(np.abs(bulge - 1) / room) / (np.pi / 2) if room else 1.
                bulge = np.where((bulge - 1) * side > 0, soft * k["bulge_smooth"] + hard * (1 - k["bulge_smooth"]), bulge)
        if k["volume"] in ("VOLUME_XZX",):
            s[:, 0] = s[:, 2] = np.sqrt(bulge)
        elif k["volume"] != "NO_VOLUME":
            raise ValueError(f"{b}: a stretch that keeps its volume by {k['volume']}")
        z = T.unit(np.cross(v, M[:, :3, 0]))
        x = T.unit(np.cross(z, -v)) * -1
        own[:, 1] = 1  # along the bone the length alone says it
        return T.join(M[:, :3, 3], np.stack([x, -v, z], 2), s * own)

    def _transform(self, b, k, M):
        t, order = self.target(k, plain=True), self.order(b)
        tail = {"LOCATION": "", "ROTATION": "_rot", "SCALE": "_scale"}
        if k["map_from"] == "ROTATION":
            v = self.angles(t, k["from_rotation_mode"], order, True)[:, 1:]
        elif k["map_from"] == "SCALE":
            v = T.size(t) * np.where(T.volume(t) < 0, -1, 1)[:, None]
        else:
            v = t[:, :3, 3].copy()
        share = np.zeros((self.n, 3))
        for i, a in enumerate("xyz"):
            lo, hi = k[f"from_min_{a}{tail[k['map_from']]}"], k[f"from_max_{a}{tail[k['map_from']]}"]
            x = v[:, i] if k["use_motion_extrapolate"] else np.where(v[:, i] < lo, lo, np.where(v[:, i] > hi, hi, v[:, i]))
            wide = np.asarray(hi - lo, float)
            share[:, i] = np.where(wide != 0, (x - lo) / np.where(wide != 0, wide, 1), 0)
        new = np.zeros((self.n, 3))
        for i, a in enumerate("xyz"):
            lo, hi = k[f"to_min_{a}{tail[k['map_to']]}"], k[f"to_max_{a}{tail[k['map_to']]}"]
            new[:, i] = lo + share[:, AXES[k[f"map_to_{a}_from"]]] * (hi - lo)
        loc, R, s = T.split(M)
        if k["map_to"] == "SCALE":
            s = new if k["mix_mode_scale"] == "REPLACE" else s * new
        elif k["map_to"] == "ROTATION":
            how, order = k["mix_mode_rot"], order if k["to_euler_order"] == "AUTO" else k["to_euler_order"]
            if how == "ADD":
                R = T.from_euler(new + T.to_euler(R, order), order)
            else:
                N = T.from_euler(new, order)
                R = N if how == "REPLACE" else N @ R if how == "BEFORE" else R @ N
        else:
            loc = new if k["mix_mode"] == "REPLACE" else loc + new
        return T.join(loc, R, s)

    def _limit_location(self, b, k, M):
        out = M.copy()
        for i, a in enumerate("xyz"):
            if k["use_min_" + a]:
                out[:, i, 3] = np.maximum(out[:, i, 3], k["min_" + a])
            if k["use_max_" + a]:
                out[:, i, 3] = np.minimum(out[:, i, 3], k["max_" + a])
        return out

    def _limit_rotation(self, b, k, M):
        order = self.order(b) if k["euler_order"] == "AUTO" else k["euler_order"]
        loc, R, s = T.split(M)
        e = T.to_euler(R, order)
        for i, a in enumerate("xyz"):
            if k["use_limit_" + a]:
                e[:, i] = np.clip(e[:, i], k["min_" + a], k["max_" + a])
        return T.join(loc, T.from_euler(e, order), s)

    def _limit_scale(self, b, k, M):
        s, out = T.size(M), M.copy()
        t = s.copy()
        for i, a in enumerate("xyz"):
            if k["use_min_" + a]:
                t[:, i] = np.maximum(t[:, i], k["min_" + a])
            if k["use_max_" + a]:
                t[:, i] = np.minimum(t[:, i], k["max_" + a])
        out[:, :3, :3] *= (t / np.maximum(s, T.EPS))[:, None]
        return out

    def _action(self, b, k, M):
        curves = self.rig.actions[k["action"]].get(b, ())
        channel, t = k["transform_channel"], self.target(k, plain=True)
        axis = AXES[channel[-1]]
        v = np.degrees(T.to_euler(t))[:, axis] if channel.startswith("ROT") else T.size(t)[:, axis] if channel.startswith("SCALE") else t[:, axis, 3]
        lo, hi = k["min"], k["max"]
        s = np.clip((v - lo) / (hi - lo), 0, 1)
        at = k["frame_start"] + s * (k["frame_end"] - k["frame_start"])
        C = {"location": np.zeros((self.n, 3)), "rotation_euler": np.zeros((self.n, 3)), "rotation_quaternion": np.tile([1., 0, 0, 0], (self.n, 1)), "scale": np.ones((self.n, 3))}
        for what, i, f in curves:
            if what in C:
                C[what][:, i] = f(at)
        return self._mixed(k, M, self._composed(self.mode(b), C.__getitem__))

    def _armature(self, b, k, M):
        if k["use_bone_envelopes"] or k["use_current_location"]:
            raise ValueError(f"{b}: a way of hanging from several bones that isn't known")
        all_, S, at = np.zeros(self.n), np.zeros((self.n, 4, 4)), self.rig.bones[b]["rest"][:3, 3]
        for i, (t, w, _) in enumerate(k["targets"]):
            d = self.driven(f'pose.bones["{b}"].constraints["{k["name"]}"].targets[{i}].weight')
            w = np.full(self.n, float(w)) if d is None else d
            if w.any():
                both = w * all_  # of a weight that isn't known yet: on the way from one bone to another it goes straight
                if k["use_deform_preserve_volume"] and both.any() and not (isinstance(both, V) and both.known() is None):
                    raise ValueError(f"{b}: hangs from several bones at once and keeps its volume")
                S, all_ = S + self.skins(t, at[None])[:, 0] * w[:, None, None], all_ + w
        S = np.where(all_[:, None, None] > 0, S / np.maximum(all_, T.EPS)[:, None, None], np.eye(4))
        S[:, 3] = np.array([0., 0, 0, 1])
        return S @ M

    def skins(self, b, points):
        """What a bone does to things at rest in the rig's space at `points` (p x 3): n x p x 4 x 4."""
        d, M = self.rig.bones[b], self.matrix(b)
        if "curved" not in d:
            return np.repeat((M @ d["back"])[:, None], len(points), 1)
        P, R = self.pieces(b), self.rest_pieces(b)
        y = points @ d["back"][1, :3] + d["back"][1, 3]
        i, f = _piece(y / d["length"], d["curved"]["segments"])
        K = M[:, None] @ P @ np.linalg.inv(R)[None] @ d["back"]
        return K[:, i] * (1 - f)[:, None, None] + K[:, i + 1] * f[:, None, None]

    # -- a solve over two bones ----------------------------------------------------------
    def _solve(self, tip):
        rig = self.rig
        chain = rig.bones[tip]["chain"]
        k = next(k for k in rig.bones[tip]["constraints"] if k["type"] == "IK" and not k["mute"])
        if len(chain) != 2 or not k["pole_subtarget"]:
            raise ValueError(f"{tip}: a solve over {len(chain)} bones")
        a, c = chain
        A = self._constrained(a, self.raise_(a, self.channels(a)))
        self._been["bone-before", a] = A
        parent = self._been.pop(("parent", c), None)
        self._been["chain", tip] = {a: A}
        C = self._constrained(c, self.raise_(c, self.channels(c)))
        self._been.pop(("parent", c), None)
        del self._been["chain", tip], parent
        L1, L2 = np.linalg.norm(A[:, :3, 1], axis=1) * rig.bones[a]["length"], np.linalg.norm(C[:, :3, 1], axis=1) * rig.bones[c]["length"]
        root, goal, pole = A[:, :3, 3], self.matrix(k["targets"][0][0])[:, :3, 3], self.matrix(k["pole_subtarget"])[:, :3, 3]
        v = goal - root
        d = np.clip(np.linalg.norm(v, axis=1), np.abs(L1 - L2) * (1 + 1e-9) + 1e-12, (L1 + L2) * (1 - 3.28e-6))  # Blender's own solve stops so far short of straight
        u, dot = T.unit(v), lambda x, y: (x * y).sum(1, keepdims=True)
        # It bends in the plane in which it was bent before, which is fixed in the first bone's own frame; the pole then turns the
        # whole about the line to the goal, until the first bone's axis at `pole_angle` leans toward the pole.
        F, G = (T.straight(X[:, :3, :3]) for X in (A, C))
        own = lambda R, x: (np.swapaxes(R, 1, 2) @ x[:, :, None])[:, :, 0]  # noqa: E731
        y, lean = np.tile([0., 1, 0], (self.n, 1)), np.tile([np.cos(k["pole_angle"]), 0, np.sin(k["pole_angle"])], (self.n, 1))
        before = own(F, C[:, :3, 3] + C[:, :3, 1] * rig.bones[c]["length"] - root)
        axis = T.unit(np.cross(y, before), T.unit(np.cross(y, lean)))
        t1 = np.arccos(np.clip((L1 ** 2 + d ** 2 - L2 ** 2) / (2 * L1 * d), -1, 1))
        t2 = np.arccos(np.clip((L1 ** 2 + L2 ** 2 - d ** 2) / (2 * L1 * L2), -1, 1))
        square = lambda x, z: np.stack([z, p := T.unit(x - z * dot(x, z)), np.cross(z, p)], 2)  # noqa: E731
        # The lean is measured about the line to where the end was before, and the bend comes after.
        was = np.arctan2(dot(np.cross(y, before), axis), dot(y, before))[:, 0]
        F = square(pole - root, u) @ np.swapaxes(square(lean, T.unit(before)), 1, 2) @ T.from_axis(axis, was - t1)
        A2 = T.join(root, F, T.size(A))
        # The second keeps its twist to the first and turns about the same axis.
        second = (T.from_axis(axis, np.pi - t2) @ y[:, :, None])[:, :, 0]
        rel = np.swapaxes(T.straight(A[:, :3, :3]), 1, 2) @ G
        now_ = rel[:, :, 1]
        ang = np.arctan2(dot(np.cross(now_, second), axis), dot(now_, second))[:, 0]
        C2 = T.join(root + F[:, :, 1] * L1[:, None], F @ T.from_axis(axis, ang) @ rel, T.size(C))
        much = self.influence(tip, k)
        return {a: A2 if (much == 1).all() else T.between(A, A2, much), c: C2 if (much == 1).all() else T.between(C, C2, much)}

    # -- curved bones --------------------------------------------------------------------
    def rest_pieces(self, b):
        key = "rest pieces"
        d = self.rig.bones[b]
        if key not in d:
            with plainly():
                d[key] = self._bent(b, True)[0]
        return d[key]

    def pieces(self, b):
        """The matrices along a curved bone, one more than it has segments, in its own space."""
        return self._once(("pieces", b), lambda: self._bent(b, False))

    def _end(self, b, what, axis=None):
        d = self.rig.bones[b]["curved"]
        rest, v = d["rest"][what], d["pose"][what]
        if axis is not None:
            rest, v = rest[axis], v[axis]
        x = self.driven(f'pose.bones["{b}"].bbone_{what}', axis or 0)
        return rest, np.full(self.n, float(v)) if x is None else x

    def _bent(self, b, rest):
        rig, d = self.rig, self.rig.bones[b]
        c, n = d["curved"], 1 if rest else self.n
        long, own, flat = np.full(n, d["length"]), None, None
        if rest:
            back = d["back"][None]
        else:
            M = self.matrix(b)
            s = T.size(M)
            flat = (np.abs(s[:, 0] - s[:, 1]) > 1e-6) | (np.abs(s[:, 1] - s[:, 2]) > 1e-6)
            own = np.where(flat[:, None], s, 1.)
            N = M.copy()
            N[:, :3, :3] /= own[:, None]
            back, long = np.linalg.inv(N), long * own[:, 1]

        def of(h):
            q = rig.bones[h]
            A = q["rest"][None] if rest else self.matrix(h)
            return A, A[:, :3, 3], A[:, :3, 3] + A[:, :3, 1] * q["length"]

        sides, rolls, eases = [], [], []
        for w, (kind, h) in enumerate((c["start"], c["end"])):
            if kind == "AUTO":
                h = d["parent"] if w == 0 and d["connected"] else next((x["name"] for x in rig.bones.values() if x["parent"] == b and x["connected"]), None) if w == 1 else None
            elif kind != "TANGENT" and h:
                raise ValueError(f"{b}: a curved bone's handle of the kind {kind}")
            up = np.array([[0., 1, 0]])
            if not h:
                sides.append(np.repeat(up, n, 0)), rolls.append(np.zeros(n))
                continue
            A, head, tail = of(h)
            mine = d["rest"][None] if rest else M
            p, q = mine[:, :3, 3], mine[:, :3, 3] + mine[:, :3, 1] * d["length"]
            both = kind == "AUTO" and "curved" in rig.bones[h]
            at = (p - (tail - head) if w == 0 else q + (tail - head)) if kind == "TANGENT" else head if w == 0 else tail
            v = (back[:, :3, :3] @ at[:, :, None])[:, :, 0] + back[:, :3, 3]
            if w == 0:
                if both:
                    v[:, 1] -= long
                v = -np.where(np.linalg.norm(v, axis=1, keepdims=True) < 1e-5 * long[:, None], -up, v)
            else:
                if not both:
                    v[:, 1] -= long
                v = np.where(np.linalg.norm(v, axis=1, keepdims=True) < 1e-5 * long[:, None], up, v)
            v = T.unit(v)
            sides.append(v)
            rolls.append(np.zeros(n) if both and w == 0 else T.roll_of(T.right_angles(back @ A)[:, :3, :3], v))
        get = (lambda what, axis=None: np.full(1, float(self._end(b, what, axis)[0]))) if rest else (lambda what, axis=None: sum(self._end(b, what, axis)))
        dot = np.clip((sides[0] * sides[1]).sum(1), -1, 1)
        half = np.arccos(dot) / 2
        sin = np.where(np.abs(dot) < 1 - 1e-5, np.sin(half), 1)
        round_ = np.where(dot > 1 - 1e-5, .25, np.where(dot < -1 + 1e-5, .5, (1 - np.cos(half)) / (2 * sin * sin)))
        circle = long * round_ / .75
        h1, h2 = sides[0] * (get("easein") * circle)[:, None], -sides[1] * (get("easeout") * circle)[:, None]
        r1, r2 = rolls[0] + get("rollin"), rolls[1] + get("rollout")
        for i, a in ((0, "x"), (2, "z")):
            h1[:, i] += get("curvein" + a)
            h2[:, i] += get("curveout" + a)
        scale = (lambda what: np.array([c["rest"][what]], float)) if rest else (lambda what: np.stack([self._end(b, what, i)[0] * self._end(b, what, i)[1] for i in range(3)], 1))
        s1, s2 = scale("scalein"), scale("scaleout")
        if c["scale_easing"] or c["end_roll"] or any(c["use_scale_start"]) or any(c["use_scale_end"]) or c["use_ease_start"] or c["use_ease_end"] or c["mapping"] != "STRAIGHT":
            raise ValueError(f"{b}: a way of bending that isn't known")
        end = np.zeros((n, 3))
        end[:, 1] = long
        C, m = np.stack([np.zeros((n, 3)), h1, end + h2, end], 1), c["segments"]
        out = _pieces(C.reshape(n, 12), s1, s2, r1, r2, np.ones((n, 3)) if own is None else own, m)
        return np.stack([_as_matrix(out[:, 12 * i:12 * i + 12]) for i in range(m + 1)], 1)


class Row(State):
    """One moment of a state of several, which works out for all of them what is asked of it."""

    def __init__(self, whole: State, k: int):
        self.rig, self.n, self.whole, self.k = whole.rig, 1, whole, k
        self.said, self._been, self._busy = {c: v[k:k + 1] for c, v in whole.said.items()}, {}, []

    def _of(self, x):
        return x[self.k:self.k + 1] if isinstance(x, np.ndarray) else tuple(map(self._of, x)) if isinstance(x, tuple) else {n: self._of(v) for n, v in x.items()} if isinstance(x, dict) else x


for _asked in ("driven", "influence", "channels", "_parent", "local", "matrix", "tail", "pieces"):
    setattr(Row, _asked, functools.partialmethod(lambda self, name, *a, **k: self._of(getattr(self.whole, name)(*a, **k)), _asked))


def _as_matrix(x):
    """Twelve numbers, column after column, as a matrix."""
    M = T.eye(len(x))
    M[:, :3] = np.stack([x[:, 3 * c:3 * c + 3] for c in range(4)], 2)
    return M


@block("Pieces", (12, 3, 3, 1, 1, 3, "option"), lambda m: 12 * (m + 1))
def _pieces(C, s1, s2, r1, r2, own, m):
    """The matrices at the ends of `m` pieces of a bone that is bent along the cubic C, evenly by its length: rolled from r1 to r2 and stretched
    from s1 to s2; `own` is the bone's own stretch, in whose space they are."""
    C, n = C.reshape(-1, 4, 3), len(C)

    def at(t):
        t = t[..., None]
        return (1 - t) ** 3 * C[:, None, 0] + 3 * (1 - t) ** 2 * t * C[:, None, 1] + 3 * (1 - t) * t * t * C[:, None, 2] + t ** 3 * C[:, None, 3]

    def slope(t):
        t = t[..., None]
        return 3 * ((1 - t) ** 2 * (C[:, None, 1] - C[:, None, 0]) + 2 * (1 - t) * t * (C[:, None, 2] - C[:, None, 1]) + t * t * (C[:, None, 3] - C[:, None, 2]))

    fine = np.tile(np.linspace(0, 1, 33), (n, 1))
    p = at(fine)
    dist = np.concatenate([np.zeros((n, 1)), np.cumsum(np.linalg.norm(np.diff(p, axis=1), axis=2), 1)], 1)
    share = np.linspace(0, 1, m + 1)
    # Each piece's length goes as the scale along the bone where it lies.
    w = s1[:, 1:2] * (1 - share) + s2[:, 1:2] * share
    w = np.concatenate([np.zeros((n, 1)), np.cumsum((w[:, 1:] + w[:, :-1]) / 2, 1)], 1)
    w = w / np.maximum(w[:, -1:], T.EPS)
    ts = np.stack([np.interp(w[i] * dist[i, -1], dist[i], fine[i]) for i in range(n)])
    ts[:, 0], ts[:, -1] = 0, 1
    pos, tan = at(ts), slope(ts)
    bend = lambda i: 6 * (C[:, i] - 2 * C[:, i + 1] + C[:, i + 2])  # noqa: E731
    for col, first, second in ((0, 3 * (C[:, 1] - C[:, 0]), bend(0)), (m, 3 * (C[:, 3] - C[:, 2]), -bend(1))):
        ratio = (first ** 2).sum(1) / np.maximum((second ** 2).sum(1), T.EPS)
        tan[:, col] = first + np.where(ratio < .01, .1 - np.sqrt(np.minimum(ratio, 1)), 0)[:, None] * second
    out = []
    for i in range(m + 1):
        f = i / m
        K = T.join(pos[:, i], T.along_y(T.unit(tan[:, i], np.array([0., 1, 0])), r1 * (1 - f) + r2 * f))
        K[:, :3, :] = K[:, :3, :] / own[:, :, None]
        K[:, :, :3] = K[:, :, :3] * own[:, None, :]
        K[:, :3, :3] = K[:, :3, :3] * (s1 * (1 - f) + s2 * f)[:, None, :]
        out.append(np.swapaxes(K[:, :3], 1, 2).reshape(n, 12))
    return np.concatenate(out, 1)


def _times(a, b):
    w, x, y, z = a.T
    W, X, Y, Z = b.T
    return np.stack([w * W - x * X - y * Y - z * Z, w * X + x * W + y * Z - z * Y, w * Y - x * Z + y * W + z * X, w * Z + x * Y - y * X + z * W], 1)


def _piece(at, segments):
    at = np.clip(at, 0, 1) * segments
    i = np.clip(np.floor(at).astype(int), 0, segments - 1)
    return i, np.clip(at - i, 0, 1)
