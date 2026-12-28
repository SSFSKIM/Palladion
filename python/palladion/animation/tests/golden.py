"""An animation's golden against evaluation of the built package (C3 V5's acceptance).

A golden of `tests/parity/generators/_v5.py` is one Manim animation played on composed
subjects, recorded frame by frame. `compare` runs the same program on Palladion's
classes, puts the animation on a timeline between two one-frame waits, builds the
package with `pld-ir build`, evaluates it frame by frame in double precision
(`pld-ir evaluate`) and compares what the engine would draw of each recorded member:

- its control points in the scene: the node's evaluated geometry (its path resource, or
  the path evaluated for the frame: a trimmed one) under its world transform, laid out
  as Manim lays out a path (four points per cubic curve), within `TOL`;
- its paint: fill and stroke colour and opacity (the node's times its inherited
  opacity) and the stroke's width, in Manim's units, within `TOL`; a colour is compared
  where Manim's opacity is not 0, a stroke's width where its stroke shows;
- its presence: off or on screen before the play, at each frame during it and after it;
- the animation's run time, rate function and lag ratio, which are Manim's as executed.

Frame 0 is before the play, frame 1 + k Manim's `interpolate(k / frames)`, and frame
1 + frames the state Manim's `finish()` leaves (each later by the frames of the
animations a test plays before, `compare`'s `before`).
"""

from __future__ import annotations

import base64
import contextlib
import importlib.util
import json
import subprocess
from pathlib import Path

import numpy as np

import palladion
from palladion import rate as R
from palladion.animation import Add
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.mobject import STROKE_WIDTH_UNIT
from palladion.theme.colors import Color
from palladion.timeline import Parallel, Scene, Sequential, Wait

PARITY = Path(__file__).resolve().parents[4] / "tests" / "parity"
_spec = importlib.util.spec_from_file_location("parity_programs", PARITY / "programs.py")
PROGRAMS = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(PROGRAMS)

TOL = 1e-9
# PathVerb (cpp/ir/schema/common.fbs) by name, as `pld-ir evaluate` prints a verb; a resource holds its number.
VERBS = MOVE, LINE, QUAD, CUBIC, CLOSE = "MoveTo", "LineTo", "QuadTo", "CubicTo", "Close"


def paint_key(node_frame: dict) -> tuple:
    """A node's place among its siblings in an evaluated frame (`Evaluated.frames`): the
    engine's order, `z_index` and then `paint_rank` (presence's rank, C3 AD17 stage B'),
    ties in node order."""
    props = node_frame["properties"]
    return tuple(float.fromhex(props.get(p, ["0x0p+0"])[0]) for p in ("z_index", "paint_rank"))


def load(stem: str) -> list:
    doc = json.loads((PARITY / "goldens" / f"{stem}.json").read_text())
    assert doc["manim"] == "0.20.1" and doc["generator"] == f"tests/parity/generators/{stem}.py"
    return doc["cases"]


def decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


class Owned(palladion.mobject.Owner):
    """A rigid owner of the members given (a core group node holds their nodes): edits
    of it before the timeline place its node, and the members are drawn in its
    coordinates. Manim's counterpart in a golden is a `VGroup` of the same members
    (`_v5.py`), whose edits move their points: the same picture, so a member under an
    owner placed, scaled and turned is compared with Manim's own points."""

    def __init__(self, *members, key: str | None = None):
        from palladion.core import Group

        super().__init__(Group(key=key, type_name="Owned"), *members)


def _subpaths(segments, at=(0.0, 0.0, 0.0)):
    """Straight subpaths apart, their node placed at `at` (the generator's `subpaths`
    moves Manim's points by it)."""
    path = palladion.VMobject()
    for a, b in segments:
        path.start_new_path(a)
        path.add_line_to(b)
    path.node.translation = tuple(float(c) for c in at)
    return path


def _placed(mob, at):
    """`mob` held by a rigid owner whose node is placed at `at` (the generator's `placed`
    moves Manim's points by it)."""
    from palladion.core import Group as CoreGroup
    from palladion.mobject import Owner

    owner = Owner(CoreGroup(), mob)
    owner.node.translation = tuple(float(c) for c in at)
    return owner


class Planner:
    """A stand-in for the compile's planning query, for a test that asks an animation's
    `_plan(compiler)` itself (the compile asks it of every animation it plays): it
    answers `may_change_during(node, item)` with `answer`, whatever is asked, and shows nothing."""

    def __init__(self, answer: bool):
        self.answer = answer

    def may_change_during(self, node, item) -> bool:
        return self.answer

    def on_screen(self, what) -> list:
        return []


def _follower(tracker):
    """A dot whose position follows `tracker` (the generator's `follower` sets it from an
    updater every frame)."""
    return palladion.Dot().move_to((tracker.value, 1.0, 0.0))


# Constructors a generator passes to Manim's side as `extra`, by the same name.
EXTRA = {"Subpaths": _subpaths, "Placed": _placed, "Follower": _follower}


class Namespace:
    """Palladion's vocabulary, `EXTRA`, `rate_<name>()` giving a rate function and
    `class_<Name>()` a class by reference, `numpy_<name>()` numpy's function `name` (an
    `int_func`), `Owned`, a rigid owner of its members, and the names a test adds
    (`extra`, as its generator gives the runner)."""

    def __init__(self, **extra):
        self.extra = extra

    def __getattr__(self, name):
        if name in self.extra:
            return self.extra[name]
        if name == "Owned":
            return Owned
        if name in EXTRA:
            return EXTRA[name]
        if name.startswith("rate_") and hasattr(R, name[5:]):
            f = getattr(R, name[5:])
            return lambda: f
        if name.startswith("numpy_"):
            f = getattr(np, name[6:])
            return lambda: f
        if name.startswith("class_"):
            cls = getattr(palladion, name[6:])
            return lambda: cls
        return getattr(palladion, name)


def manim_layout(verbs, points) -> np.ndarray:
    """A path's verbs and 2D points as Manim holds a path: four points per cubic curve,
    a line and a quadratic raised to the cubic that draws the same curve."""
    pts = np.asarray(points, dtype=float).reshape(-1, 2)
    out, at, cursor, start = [], 0, None, None
    for verb in verbs:
        if verb == MOVE:
            cursor = start = pts[at]
            at += 1
        elif verb == LINE:
            p = pts[at]
            out += [cursor, cursor + (p - cursor) / 3, cursor + 2 * (p - cursor) / 3, p]
            cursor, at = p, at + 1
        elif verb == QUAD:
            c, p = pts[at], pts[at + 1]
            out += [cursor, cursor + 2 * (c - cursor) / 3, p + 2 * (c - p) / 3, p]
            cursor, at = p, at + 2
        elif verb == CUBIC:
            out += [cursor, pts[at], pts[at + 1], pts[at + 2]]
            cursor, at = pts[at + 2], at + 3
        elif verb == CLOSE:
            cursor = start
        else:
            raise ValueError(f"a path verb this reader does not know: {verb}")
    assert at == len(pts), "a path's verbs and points do not match"
    return np.array(out).reshape(-1, 2)


def _hex(values) -> np.ndarray:
    return np.array([float.fromhex(v) for v in values])


@contextlib.contextmanager
def indexing():
    """The index of each node in the wire a scene writes meanwhile, by `id(node)`."""
    from palladion.core import scene as core

    index: dict = {}

    def keep(_, wire, node_index) -> None:
        index.update(node_index)

    core.WRITTEN_CHECKS.append(keep)
    try:
        yield index
    finally:
        core.WRITTEN_CHECKS.remove(keep)


def written(scene: Scene) -> tuple[bytes, dict]:
    """The scene's wire, and the index in it of each node, by `id(node)`."""
    with indexing() as index:
        return scene.to_wire(), index


def _aligned(anim) -> list:
    shape = vars(getattr(anim, "_morph", anim)).get("_shape")
    return [] if shape is None else shape.pairs


def drawers(anim) -> list:
    """The node that draws each aligned pair of a change of shape, in Manim's order, once its scene was written."""
    return [p.node for p in _aligned(anim)]


def pairs(anim) -> list:
    """The two ends of each aligned pair, in Manim's order, once its scene was written: each the handle it is taken
    from and whether it is a faded copy of it (Manim's repeated member, or one that comes or goes)."""
    return [(p.source.handle, p.source.faded, p.target.handle, p.target.faded) for p in _aligned(anim)]


class Evaluated:
    """A scene built to a package and evaluated at each of its frames, in doubles. A node is named by its key, or is
    a core node itself."""

    def __init__(self, pld_ir: str, scene: Scene, tmp: Path, name: str = "scene"):
        wire, self.package = tmp / f"{name}.wire", tmp / f"{name}.pldn"
        written_wire, self.index = written(scene)
        wire.write_bytes(written_wire)
        built = subprocess.run([pld_ir, "build", str(wire), "-o", str(self.package)], capture_output=True, text=True)
        assert built.returncode == 0, built.stderr
        dump = json.loads(subprocess.run([pld_ir, "dump", str(self.package)], capture_output=True, text=True,
                                         check=True).stdout)
        self.ids = {n["key"]: str(n["id"]) for n in dump["composition"]["nodes"] if "key" in n}
        self.nodes = dump["composition"]["nodes"]
        labels = [iv.get("label", "") for iv in dump["composition"].get("timing", {}).get("intervals", ())]
        self.spans = {lab: (s["start"], s["end"]) for lab, s in zip(labels, dump["baked"].get("solved", ()), strict=True)}
        self.resources = {h.hex(): data for h, data in container.read(self.package.read_bytes()).resources}
        out = subprocess.run([pld_ir, "evaluate", str(self.package)], capture_output=True, text=True)
        assert out.returncode == 0, out.stderr
        self.frames = [json.loads(line)["nodes"] for line in out.stdout.splitlines()]

    def node(self, key, frame: int) -> dict:
        return self.frames[frame][self.ids[key] if isinstance(key, str) else str(self.nodes[self.index[id(key)]]["id"])]

    def visible(self, key: str, frame: int) -> bool:
        return bool(self.node(key, frame)["visible"])

    def drawn(self, frame: int) -> list:
        """The keys of the scene's top-level nodes on screen at `frame`, in paint order (trackers aside)."""
        at = self.frames[frame]
        top = [n for n in self.nodes if n["parent"] == 0 and n["kind"]["type"] != "Tracker" and at[str(n["id"])]["visible"]]
        top.sort(key=lambda n: paint_key(at[str(n["id"])]))
        return [n.get("key") for n in top]

    def points(self, key: str, frame: int) -> np.ndarray:
        """The node's control points in the scene at `frame`, in Manim's layout, n x 3."""
        return self.points_of(self.node(key, frame))

    def points_of(self, n: dict) -> np.ndarray:
        """`points` of a node as a frame has it."""
        g = n["geometry"]
        if g["kind"] == "PathResource":
            data = fb.PathData.GetRootAs(self.resources[g["resource"]], 0)
            local = manim_layout([VERBS[v] for v in data.VerbsAsNumpy()], data.PointsAsNumpy())
        else:
            assert g["kind"] == "Path" and g["complete"], g["kind"]
            local = manim_layout(g["verbs"], _hex(g["points"]))
        w = _hex(n["world"]).reshape(4, 4).T  # column-major
        return local @ w[:3, :2].T + w[:3, 3]

    def prop(self, key: str, name: str, frame: int) -> list[float]:
        """A property's components as evaluated, by its schema name."""
        return [float.fromhex(v) for v in self.node(key, frame)["properties"][name]]

    def style(self, key: str, frame: int) -> np.ndarray:
        """Fill RGBA, stroke RGBA and the stroke's width in Manim's units, as drawn."""
        return self.style_of(self.node(key, frame))

    @staticmethod
    def style_of(n: dict) -> np.ndarray:
        """`style` of a node as a frame has it."""
        p = {k: _hex(v) for k, v in n["properties"].items()}
        opacity = float.fromhex(n["opacity"])
        return np.array([*p["fill_color"], p["fill_opacity"][0] * opacity, *p["stroke_color"],
                         p["stroke_opacity"][0] * opacity, p["stroke_width"][0] / STROKE_WIDTH_UNIT])


def resolve(objs: dict, name: str):
    """The object a watched name names, as the generator's runner resolves it (`_v5.py`):
    a program's name, then attributes and indices (`f.animations.0.mobject`)."""
    first, *rest = name.split(".")
    obj = objs[first]
    for part in rest:
        obj = obj[int(part)] if part.isdigit() else getattr(obj, part)
    return obj


def during(case: dict, frame: int) -> list:
    """Whether each watched member is on screen at `frame` of the play, as Manim's scene
    holds it after drawing that frame (the golden's transitions, `_v5.py`)."""
    return [v for k, v in case["present"]["during"] if k <= frame][-1]


def dash_slots(m) -> int:
    """How many of Manim's drawn members a drawn member stands for: a dashed shape's
    dashes (Manim's dashed shape has no points and holds each dash as a member), else 1."""
    from palladion.geometry.dashed import _Dashed

    return len(m.get_dash_proportions()) if isinstance(m, _Dashed) and m.node.dash is not None else 1


def drawn_curves(points: np.ndarray, sliver: float) -> np.ndarray:
    """A path's cubic curves (four points each) less those whose points all lie within
    `sliver` of their first: what a butt-capped stroke of the path draws, curve by curve.
    Manim's dash not yet drawn is one degenerate curve, and the engine draws none there."""
    curves = np.asarray(points, dtype=float).reshape(-1, 4, 3)
    extent = np.abs(curves - curves[:, :1]).max(axis=(1, 2)) if len(curves) else np.zeros(0)
    return curves[extent >= sliver]


def _sampled(curves: np.ndarray, n: int = 65) -> np.ndarray:
    """Each curve as `n - 1` chords, (curves · (n - 1)) x 2 x 3."""
    if not len(curves):
        return np.zeros((0, 2, 3))
    t = np.linspace(0.0, 1.0, n)[:, None]
    b = np.stack([(1 - t) ** 3, 3 * (1 - t) ** 2 * t, 3 * (1 - t) * t ** 2, t ** 3], axis=1)  # n x 4 x 1
    pts = np.einsum("nk,ckd->cnd", b[..., 0], curves)  # curves x n x 3
    return np.stack([pts[:, :-1], pts[:, 1:]], axis=2).reshape(-1, 2, 3)


def _farthest(a: np.ndarray, chords: np.ndarray) -> float:
    """The largest distance from a point of `a` (m x 3) to the nearest of `chords`."""
    if not len(a):
        return 0.0
    if not len(chords):
        return float("inf")
    p0, d = chords[:, 0], chords[:, 1] - chords[:, 0]
    dd = np.maximum((d * d).sum(-1), 1e-300)
    rel = a[:, None, :] - p0[None]
    t = np.clip((rel * d[None]).sum(-1) / dd[None], 0.0, 1.0)
    dist = np.linalg.norm(rel - t[..., None] * d[None], axis=-1)
    return float(dist.min(axis=1).max())


def drawn_apart(got: np.ndarray, want: np.ndarray, tol: float) -> float:
    """How far apart two drawings of curves are, for dashes whose ends differ by up to `tol`
    (V4's named difference): the largest distance from a point of a curve of either that
    spans more than `2 · tol` to the other's curves (a sliver shorter than that may be
    drawn on one side only, where the two place a dash's end on either side of the trim)."""
    def kept(c):
        return c[np.abs(c - c[:, :1]).max(axis=(1, 2)) >= 2 * tol] if len(c) else c

    return max(_farthest(_sampled(kept(got)).reshape(-1, 3), _sampled(want)),
               _farthest(_sampled(kept(want)).reshape(-1, 3), _sampled(got)))


def manim_spans(member) -> list:
    """A dashed shape's dash spans as Manim cut them when it was made (V4's
    `manim_dash_cut`), else as its points place them now."""
    cut = getattr(member, "manim_dash_cut", None)
    made = cut() if cut is not None else None
    return member.get_dash_proportions() if made is None else made


def point_at(member, e: float, world: np.ndarray | None = None) -> np.ndarray:
    """The point of path `member` at proportion `e` of its curves, in the scene: through
    `world` (a node's evaluated 4 x 4) where given, else the handle's own placement."""
    from palladion.mobject import manim_math as mm

    pts = np.asarray(member._pts, dtype=float)
    i, t = mm.integer_interpolate(0, len(pts) // 4, e)
    local = mm.bezier(pts[4 * i:4 * i + 4])(t)
    if world is None:
        return np.asarray(member._world(np.array([local])), dtype=float)[0]
    return world[:3, :3] @ local + world[:3, 3]


def check_trim_ends(case, member, first: int, ends, at=point_at) -> int:
    """That the trim ends `ends` (one per frame of the play, `frames + 1`) of a dashed
    shape show the dashes Manim recorded, from its member `first` on: at each frame the
    dashes Manim has drawn are a run from the first, at most one part drawn; where one is,
    the path's point at the trim end (`at(member, e, k)`) is that dash's last recorded
    point within 1e-9; else the trim end lies in the void after the last whole dash. The
    whole dash is the one recorded at the end of a Create, at the start of an Uncreate.
    Returns how many frames had a dash part drawn."""
    spans, frames = manim_spans(member), case["frames"]
    n = len(spans)
    whole_at = frames if case["steps"][-1][2] == "Create" else 0
    dashes = [decode(p) if isinstance(p, dict) else [decode(q) for q in p] for p in case["points"][first:first + n]]
    partial = 0
    for k in range(frames + 1):
        e = float(ends[k])
        drawn = []
        for d in dashes:
            now, whole = d[k], d[whole_at]
            if np.ptp(now, axis=0).max() < 1e-12:
                drawn.append("none")
            elif now.shape == whole.shape and np.allclose(now, whole, rtol=0, atol=1e-12):
                drawn.append("whole")
            else:
                drawn.append("part")
        assert drawn.count("part") <= 1, f"{case['name']}, frame {k}: {drawn}"
        if "part" in drawn:
            j = drawn.index("part")
            assert drawn[:j] == ["whole"] * j and set(drawn[j + 1:]) <= {"none"}, f"frame {k}: {drawn}"
            np.testing.assert_allclose(at(member, e, k), dashes[j][k][-1], rtol=0, atol=1e-9,
                                       err_msg=f"{case['name']}, frame {k}: the trim end {e!r}")
            partial += 1
        else:
            whole = drawn.count("whole")
            assert drawn == ["whole"] * whole + ["none"] * (n - whole), f"frame {k}: {drawn}"
            lo = spans[whole - 1][1] if whole else 0.0
            hi = spans[whole][0] if whole < n else 1.0
            assert lo - 1e-12 <= e <= hi + 1e-12, f"{case['name']}, frame {k}: trim end {e} outside [{lo}, {hi}]"
    return partial


def _compare_dashed(case, ev, member, first, count, o, style, tol, dash_tol) -> None:
    """A dashed shape's node against Manim's `count` dashes from member `first`: at each
    frame the curves the node draws (its dashes as the trim leaves them) equal the dashes'
    curves in order, each less its degenerate curves, within `tol`; or, given a wider
    `dash_tol` (V4's named difference of dashes laid by equal lengths), the two drawings
    lie within it of each other (`drawn_apart`). Its paint is each dash's, its presence
    theirs. Its evaluated trim end shows Manim's dashes exactly (`check_trim_ends`), within
    1e-9 whatever `dash_tol`. Frame `o + k` of the evaluation is Manim's frame `k`."""
    if not count:  # no dash: Manim has no member to compare with
        return
    key, frames = member.node.key, case["frames"]
    present = case["present"]
    idx = range(first, first + count)
    what = f"{case['name']}: dashes {first}..{first + count - 1}"
    for when, frame in (("before", o - 1), ("after", o + frames)):
        flags = {present[when][i] for i in idx}
        assert len(flags) == 1, f"{what}: Manim's dashes differ on screen {when} the play"
        want = flags.pop()
        assert ev.visible(key, frame) == want, f"{what}: on screen {when} the play"
    stored = [case["points"][i] for i in idx]
    per_dash = [decode(p) if isinstance(p, dict) else [decode(q) for q in p] for p in stored]
    for k in range(frames + 1):
        at = f"{what}, frame {k}"
        if k < frames:
            flags = {during(case, k)[i] for i in idx}
            assert len(flags) == 1 and ev.visible(key, o + k) == flags.pop(), f"{at}: on screen"
        elif not present["after"][first]:
            continue
        want = [drawn_curves(d[k], 1e-9) for d in per_dash]
        want = np.concatenate(want) if want else np.zeros((0, 4, 3))
        got = drawn_curves(ev.points(key, o + k), 1e-9)
        if dash_tol > tol:
            apart = drawn_apart(got, want, dash_tol)
            assert apart <= dash_tol, f"{at}: the drawings are {apart:.3g} apart"
        else:
            assert got.shape == want.shape, f"{at}: {len(got)} curves drawn, Manim's {len(want)}"
            np.testing.assert_allclose(got, want, rtol=0, atol=tol, err_msg=at)
        g = ev.style(key, o + k)
        for i in idx:
            m = style[k, i]
            np.testing.assert_allclose(g[[3, 7]], m[[3, 7]], rtol=0, atol=tol, err_msg=f"{at}: opacity")
            if m[3] > 0:
                np.testing.assert_allclose(g[:3], m[:3], rtol=0, atol=tol, err_msg=f"{at}: fill colour")
            if m[7] > 0 and m[8] > 0:
                np.testing.assert_allclose(g[4:7], m[4:7], rtol=0, atol=tol, err_msg=f"{at}: stroke colour")
            if m[7] > 0:
                np.testing.assert_allclose(g[8], m[8], rtol=0, atol=tol, err_msg=f"{at}: stroke width")
    ends = [ev.prop(key, "trim_end", o + k)[0] for k in range(frames + 1)]

    def at(m, e, k):
        return point_at(m, e, _hex(ev.node(key, o + k)["world"]).reshape(4, 4).T)

    check_trim_ends(case, member, first, ends, at)


def filled(case: dict) -> list:
    """The case's program with a fill in every shape it makes without one, for `compare`'s `steps`: what
    shows a shape at an opacity gives it no fill here, where Manim's `set_opacity` does (`style.py`)."""
    return [[*s[:3], {"fill_opacity": 1.0, **(s[3] if len(s) > 3 else {})}]
            if s[0] == "new" and s[2] in ("Circle", "Square", "Triangle", "Line") else s for s in case["steps"]]


def compare(case: dict, pld_ir: str, tmp: Path, *, tol: float = TOL, extra: dict | None = None,
            steps: list | None = None, drawn_during: dict | None = None, keys: dict | None = None,
            dash_tol: float | None = None, before=None) -> tuple:
    """Compares `case` (the module's docstring) and returns the evaluation and the keys
    of the recorded members' nodes, for what a test asserts beyond the golden. `extra`
    adds names to the program's namespace (those its generator gave Manim's); `steps`
    replaces the program on this side, for a Manim program whose rewrite here is another
    (an idiom's), naming the same objects and playing one animation.

    `drawn_during` maps a watched name to the watched one that draws it while the play runs: a
    replacement's source to its target, which stands in the source's place from the first frame on
    (Manim draws the source until the play is over). While the play runs the source's points, paint
    and presence are read off the target's nodes, member by member, and its own are off screen.
    `keys` gives the program's animations named there their `key=`.

    A dashed shape stands for Manim's dashes, its members there (`dash_slots`), and is
    compared with them together (`_compare_dashed`), within `dash_tol` (`tol` if not
    given).

    `before(objs)` gives animations played one after another before the recorded one (Manim's
    program makes their end state in its steps instead): "before the play" is then the
    frame before it starts."""
    objs = PROGRAMS.run(case["steps"] if steps is None else steps, Namespace(**(extra or {})), Color,
                        lambda step, v: None)
    names = [case["play"]] if isinstance(case["play"], str) else case["play"]
    anim = objs[names[0]]  # several played together are a Parallel (Manim's `play(a, b)`)
    for name, key in (keys or {}).items():
        objs[name].key = key
    fps, frames = case["fps"], case["frames"]
    assert anim.run_time == case["run_time"], f"run time {anim.run_time}, Manim's {case['run_time']}"
    assert anim.rate_func.__name__ == case["rate_func"], f"rate {anim.rate_func.__name__}, Manim's {case['rate_func']}"
    assert anim.lag_ratio == case["lag_ratio"], f"lag ratio {anim.lag_ratio}, Manim's {case['lag_ratio']}"
    members = {name: resolve(objs, name).family_members_with_points() for name in case["watch"]}
    units, slots = [], []
    for name, count in zip(case["watch"], case["members"], strict=True):
        took = [dash_slots(m) for m in members[name]]
        assert sum(took) == count, f"{name}: {sum(took)} drawn members, Manim's {count}"
        units.extend(members[name])
        slots.extend(took)
    drawn_by = {id(m): by for name, other in (drawn_during or {}).items()  # a member -> what draws it during the play
                for m, by in zip(members[name], members[other], strict=True)}
    stands_in = set(map(id, drawn_by.values()))
    for i, u in enumerate(units):
        if u.node.key is None:
            u.node.key = f"watched{i}"
    scene = Scene(fps=fps)
    scene.add(*[objs[n] for n in case["add"]])
    anim.key = "play"
    played = anim if len(names) == 1 else Parallel(*[objs[n] for n in names])
    again = [Add(*[objs[n] for n in case["add_after"]])] if case.get("add_after") else []
    prelude = list(before(objs)) if before is not None else []
    scene.timeline = Sequential(Wait(1 / fps), *prelude, played, *again, Wait(1 / fps))
    ev = Evaluated(pld_ir, scene, tmp)
    o = ev.spans["play"][0]  # the play's first frame: 1, after a wait of one
    assert ev.spans["play"] == (o, o + frames) and (o == 1 or prelude), ev.spans
    style = decode(case["style"])
    present = case["present"]
    # Prelude moves can prepare an off-screen subject. Only the
    # introduction (e.g. Create) brings it on screen.
    first = 0
    for u, took in zip(units, slots, strict=True):  # Manim's members from `first` on are `u`'s
        if getattr(u.node, "dash", None) is not None:
            _compare_dashed(case, ev, u, first, took, o, style, tol, tol if dash_tol is None else dash_tol)
        first += took
    first = 0
    for u, took in zip(units, slots, strict=True):
        i, first = first, first + took
        if getattr(u.node, "dash", None) is not None:
            continue
        own, by, what = u.node.key, drawn_by.get(id(u), u).node.key, f"{case['name']}: member {i}"
        assert ev.visible(own, o - 1) == present["before"][i], \
            f"{what}: on screen before the play"
        assert ev.visible(own, o + frames) == present["after"][i], f"{what}: on screen after the play"
        stored = case["points"][i]
        expected = decode(stored) if isinstance(stored, dict) else [decode(p) for p in stored]
        for k in range(frames + 1):
            at = f"{what}, frame {k}"
            key = own if k == frames else by
            if k < frames:
                if id(u) in stands_in:
                    assert not during(case, k)[i], f"{at}: Manim draws it beside what it replaces"
                    continue  # compared as what it stands in for
                assert ev.visible(key, o + k) == during(case, k)[i], f"{at}: on screen"
                if key != own:
                    assert not ev.visible(own, o + k), f"{at}: its own node on screen beside {key}"
            elif not present["after"][i]:
                continue  # removed: nothing is drawn of it
            got = ev.points(key, o + k)
            assert got.shape == expected[k].shape, f"{at}: {len(got)} points, Manim's {len(expected[k])}"
            np.testing.assert_allclose(got, expected[k], rtol=0, atol=tol, err_msg=at)
            g, m = ev.style(key, o + k), style[k, i]
            np.testing.assert_allclose(g[[3, 7]], m[[3, 7]], rtol=0, atol=tol, err_msg=f"{at}: opacity")
            if m[3] > 0:
                np.testing.assert_allclose(g[:3], m[:3], rtol=0, atol=tol, err_msg=f"{at}: fill colour")
            if m[7] > 0 and m[8] > 0:
                np.testing.assert_allclose(g[4:7], m[4:7], rtol=0, atol=tol, err_msg=f"{at}: stroke colour")
            if m[7] > 0:
                np.testing.assert_allclose(g[8], m[8], rtol=0, atol=tol, err_msg=f"{at}: stroke width")
    return ev, [u.node.key for u in units]


def look(ev, frame) -> list:
    """What `frame` shows from the back to the front: each shape's box, and its paint."""
    at, kids, out = ev.frames[frame], {}, []
    for k, n in enumerate(ev.nodes):
        kids.setdefault(n["parent"], []).append((k, n))

    def walk(parent):
        shown = [(k, n, at[str(n["id"])]) for k, n in kids.get(parent, ()) if at.get(str(n["id"]), {}).get("visible")]
        for k, n, e in sorted(shown, key=lambda x: paint_key(x[2])):
            if e.get("geometry", {}).get("kind") in ("Path", "PathResource") and len(points := ev.points_of(e)):
                p, alpha = {key: _hex(v) for key, v in e["properties"].items()}, float.fromhex(e["opacity"])
                paint = (*p["fill_color"], p["fill_opacity"][0] * alpha, *p["stroke_color"], p["stroke_opacity"][0] * alpha,
                         p["stroke_width"][0])
                out.append(((*points[:, :2].min(0), *points[:, :2].max(0)), paint))
            walk(k)

    walk(0)
    return out
