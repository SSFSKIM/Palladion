"""Golden: the rows behind `REPLACED_SOURCE_REUSED`'s boundary (C3 V5), through the pinned
release's own scenes. Runs under the pinned release's venv, from the checkout's root:

    env -i HOME="$HOME" PATH=/usr/bin:/bin PYTHONHASHSEED=0 <the pinned venv's python> -P -s \
        tests/parity/generators/replaced_source_rows.py [--check]

(`-I` would drop `PYTHONHASHSEED`, which `TransformMatchingShapes`' keys are hashed under.)

Each case is played at 30 frames a second, as Manim plays it: a recorded case of the
scene-list corpus by its name (`scenelist_gen/generate.py`'s `play_case`), or a scene of its
own written here. Of every play it keeps the frames the renderer writes at the play's first
read, its middle and its last, and the scene after the last play: each a picture of what
the camera draws, in its paint order (`extract_mobject_family_members(use_z_index=True)`),
every member with points whose paint shows, its points, its style (fill RGBA, stroke RGBA,
stroke width) and its class. The tests compare the build's frames with them, the order
included.

The corpus cases are the eight Manim draws as main does though the identity rule cannot
admit all of them (own0281, own0297, own0330, own0408, own0453, own0510, own0710, own0748),
own0774 (a member of the source on the scene in its own right), and gen0076 (a member of
the source morphed again). The scenes of its own are listed in `SCENES`, each with what
it shows; where a case has a predicate it is stated before it was recorded, and the
remedy's pair is refused unless it draws the case as written, order and all. Among them,
the position grid (`GRID`) varies which member of the source differs from its pair (first,
middle, last), which handle of a later item reaches it and in what order, which end of a
pair a clip moves, and which members are listed on their own.
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
GEN = ROOT / "python" / "palladion" / "timeline" / "tests" / "scenelist_gen"
sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(GEN))

import generate as G  # noqa: E402
import manim as M  # noqa: E402
import numpy as np  # noqa: E402
from manim.utils.family import extract_mobject_family_members  # noqa: E402

from _golden import f64, write  # noqa: E402

M.config.frame_rate = 30  # the corpus scenes are 30 frames a second; generate.py leaves Manim's default
CORPUS = ["own0281", "own0297", "own0330", "own0408", "own0453", "own0510", "own0710", "own0748", "own0774",
          "gen0076"]
PLAYS: list = []


def _style(m) -> list:
    fill = np.asarray(m.fill_rgbas, dtype=float).reshape(-1, 4)[0] if hasattr(m, "fill_rgbas") else np.zeros(4)
    stroke = np.asarray(m.stroke_rgbas, dtype=float).reshape(-1, 4)[0] if hasattr(m, "stroke_rgbas") else np.zeros(4)
    return [*fill, *stroke, float(getattr(m, "stroke_width", 0.0))]


def picture(scene) -> list:
    out = []
    for m in extract_mobject_family_members(scene.mobjects, use_z_index=True, only_those_with_points=True):
        s = _style(m)
        if s[3] > 0 or (s[7] > 0 and s[8] > 0):
            out.append((np.asarray(m.points, dtype=float).reshape(-1, 3), s, type(m).__name__))
    return out


_play, _update, _begin = M.Scene.play, M.Scene.update_to_time, M.Scene.begin_animations


def _hooked_play(self, *a, **k):
    renderer = self.renderer
    if not getattr(renderer, "_counted", False):
        add = renderer.add_frame

        def counted(frame, num_frames=1):
            if not renderer.skip_animations and PLAYS:
                PLAYS[-1]["written"] += num_frames
            return add(frame, num_frames=num_frames)
        renderer.add_frame, renderer._counted = counted, True
    PLAYS.append({"written": 0, "pictures": [], "start": None})
    try:
        return _play(self, *a, **k)
    finally:
        PLAYS[-1]["after"] = picture(self)


def _hooked_begin(self):
    _begin(self)
    PLAYS[-1]["start"] = picture(self)


def _hooked_update(self, t):
    _update(self, t)
    PLAYS[-1]["pictures"].append(picture(self))


M.Scene.play, M.Scene.update_to_time, M.Scene.begin_animations = _hooked_play, _hooked_update, _hooked_begin


# -- the scenes of its own ------------------------------------------------------------------------
def u2_listed(sc, alike: bool):
    """A member of the source listed on its own (`add(g, x0)`), then the source replaced and a
    wait: Manim's clean-up swaps the group alone, so x0 stays drawn, in its pair's shape."""
    x0, x1 = M.Square(), M.Triangle().shift(M.RIGHT * 2)
    g = M.VGroup(x0, x1)
    t = M.VGroup(M.Square() if alike else M.Circle(), M.Triangle().shift(M.RIGHT * 2))
    sc.add(g, x0)
    sc.play(M.ReplacementTransform(g, t))
    sc.wait(1)


def foreground(sc):
    """The source on the foreground list too: the replace consumes its first slot only."""
    a, b = M.Square(), M.Circle()
    sc.add(a)
    sc.add_foreground_mobject(a)
    sc.play(M.ReplacementTransform(a, b))
    sc.wait(1)


def follower(sc):
    """A dot kept next to the source by an updater, the source replaced by a larger circle."""
    a, b, dot = M.Square(), M.Circle(radius=2), M.Dot()
    dot.add_updater(lambda d: d.next_to(a, M.UP))
    sc.add(a, dot)
    sc.play(M.ReplacementTransform(a, b))
    sc.wait(1)


def captured(sc):
    """A value read from the source after the play, then a move to it."""
    a, b, dot = M.Square(), M.Circle(radius=2), M.Dot()
    sc.add(a, dot)
    sc.play(M.ReplacementTransform(a, b))
    sc.play(dot.animate.move_to(a.get_top()))


def captured_copy(sc):
    """The same value read from a copy of the source made before the plays."""
    a, b, dot = M.Square(), M.Circle(radius=2), M.Dot()
    kept = a.copy()
    sc.add(a, dot)
    sc.play(M.ReplacementTransform(a, b))
    sc.play(dot.animate.move_to(kept.get_top()))


def there_and_back(sc, fewer: bool):
    """A morph whose rate ends at 0, then the source faded out: a circle into a square leaves
    the circle as it was (the square has fewer points); a square into a circle leaves the
    square subdivided."""
    a, b = (M.Circle(), M.Square()) if fewer else (M.Square(), M.Circle())
    sc.add(a)
    sc.play(M.ReplacementTransform(a, b, rate_func=M.rate_functions.there_and_back))
    sc.play(M.FadeOut(a))


def push(sc):
    """C1: the source replaced by a group of a copy of itself (Manim pushes the source's points
    into a new member), then its stroke set on itself alone."""
    a = M.Square()
    sc.add(a)
    sc.play(M.ReplacementTransform(a, M.VGroup(a.copy())))
    sc.play(a.animate.set_stroke(color=M.RED, family=False))


def tfc_then_tms(sc):
    """C2: TransformFromCopy leaves its target subdivided; a replacement into it passes that on
    to a source drawn alike, whose points TransformMatchingShapes keys on."""
    x, t, s = M.Circle(), M.Square(), M.Square()
    u = M.VGroup(M.Square(), M.Triangle().shift(M.RIGHT * 2))
    sc.add(x, s)
    sc.play(M.TransformFromCopy(x, t))
    sc.play(M.ReplacementTransform(s, t))
    sc.play(M.TransformMatchingShapes(s, u))


def paint(sc):
    a, b = M.Square(color=M.RED), M.Square(color=M.BLUE)
    sc.add(a)
    sc.play(M.ReplacementTransform(a, b))
    sc.play(M.FadeOut(a))


def pad(sc):
    g = M.VGroup(M.Square(), M.Circle().shift(M.RIGHT * 2))
    sc.add(g)
    sc.play(M.ReplacementTransform(g, M.VGroup(M.Square())))
    sc.play(M.FadeIn(g))


def push_alike(sc):
    """C-push, admitted: a square replaced by a group of itself (Manim pushes its points into a
    new member, which takes them back), then read through its family's points only (a dot kept
    next to it, a move to its centre, width, corner and critical point) and faded out."""
    x, dot, mark = M.Square(), M.Dot(), M.Dot(color=M.RED).shift(M.LEFT * 4)
    dot.add_updater(lambda d: d.next_to(x, M.UP))
    sc.add(x, dot, mark)
    sc.play(M.ReplacementTransform(x, M.VGroup(x)))
    sc.play(mark.animate.move_to(x.get_center() + x.width * M.RIGHT + x.height * M.UP))
    sc.play(mark.animate.move_to(x.get_corner(M.UR) + x.get_critical_point(M.LEFT)))
    sc.play(M.FadeOut(x))


def push_alike_group(sc):
    """C-push, admitted: the group the source was replaced by, which holds it, faded out."""
    x = M.Square()
    g = M.VGroup(x)
    sc.add(x)
    sc.play(M.ReplacementTransform(x, g))
    sc.play(M.FadeOut(g))


def push_alike_member(sc):
    """C-push from the group side, admitted: a group of one square replaced by that square (the
    target's copy is pushed), then the square faded out."""
    y = M.Square()
    h = M.VGroup(y)
    sc.add(h)
    sc.play(M.ReplacementTransform(h, y))
    sc.play(M.FadeOut(y))


def push_get_start(sc):
    """C-push, refused: after the push the source has no points of its own, so reading its start
    raises in Manim (this build would read the square's)."""
    x, dot = M.Square(), M.Dot()
    sc.add(x, dot)
    sc.play(M.ReplacementTransform(x, M.VGroup(x)))
    sc.play(dot.animate.move_to(x.get_start()))


def order(sc, remedy: bool):
    """Overlapping paints: a red square replaced by a blue circle, a green square over both,
    then the source indicated (Manim adds it back last, over the green); with the remedy, a
    copy of the circle made before the plays stands for the source."""
    s = M.Square(fill_opacity=1, color=M.RED)
    t = M.Circle(fill_opacity=1, color=M.BLUE)
    green = M.Square(fill_opacity=1, color=M.GREEN).shift(M.RIGHT * 0.8)
    later = t.copy() if remedy else s
    sc.add(s, green)
    sc.play(M.ReplacementTransform(s, t))
    sc.play(M.Indicate(later))


# -- the position grid (C3's read of the boundary) -------------------------------------------------
def _three():
    return [M.Square().shift(M.RIGHT * (3 * i - 3)) for i in range(3)]


def clip_grid(sc, k: int, end: str, use: str):
    """Three squares replaced by copies of themselves, member `k` of the source (`end`
    "source"), of the target ("target", on screen for its move) or of both moved up first;
    then the source (`use` "all") or its middle member ("middle") faded out."""
    xs = _three()
    ys = [x.copy() for x in xs]
    g, t = M.VGroup(*xs), M.VGroup(*ys)
    moved = {"source": [xs[k]], "target": [ys[k]], "both": [xs[k], ys[k]]}[end]
    sc.add(g, *([t] if end != "source" else []))
    sc.play(*(m.animate.shift(M.UP) for m in moved))
    sc.play(M.ReplacementTransform(g, t))
    sc.play(M.FadeOut(g if use == "all" else xs[1]))


def _unlike_at(k: int):
    """Three squares and their copies, but member `k`'s pair a circle."""
    xs = _three()
    ys = [x.copy() for x in xs]
    ys[k] = M.Circle().shift(M.RIGHT * (3 * k - 3))
    return xs, ys


def operand_grid(sc, k: int, first: str):
    """Then one member of the source replaced by another: the unlike one as its source
    (`first` "unlike") or as its target ("alike"), or two alike members ("neither")."""
    xs, ys = _unlike_at(k)
    o, p = (k + 1) % 3, (k + 2) % 3
    later = {"unlike": (xs[k], xs[o]), "alike": (xs[o], xs[k]), "neither": (xs[o], xs[p])}[first]
    g = M.VGroup(*xs)
    sc.add(g)
    sc.play(M.ReplacementTransform(g, M.VGroup(*ys)))
    sc.play(M.ReplacementTransform(*later))


def listed_grid(sc, k: int, listed: tuple):
    """With the members `listed` on the lists on their own as well (`add(g, *listed)`), then a wait."""
    xs, ys = _unlike_at(k)
    g = M.VGroup(*xs)
    sc.add(g, *(xs[i] for i in listed))
    sc.play(M.ReplacementTransform(g, M.VGroup(*ys)))
    sc.wait(1)


def reviewed(sc, which: str):
    """The read's three scenes: a source moved before its replacement by a copy made as it was
    (C1); a member of a replaced group replaced by another member, whose pair is a circle (C2);
    two members listed on their own, the second's pair a circle (C3)."""
    if which == "C1":
        a = M.Square()
        b = a.copy()
        sc.add(a)
        sc.play(a.animate.shift(3 * M.RIGHT))
        sc.play(M.ReplacementTransform(a, b))
        sc.play(M.FadeOut(a))
    elif which == "C2":
        a, b = M.Square(), M.Triangle().shift(M.RIGHT * 3)
        g = M.VGroup(a, b)
        sc.add(g)
        sc.play(M.ReplacementTransform(g, M.VGroup(a.copy(), M.Circle().shift(M.RIGHT * 3))))
        sc.play(M.ReplacementTransform(a, b))
    else:
        x0, x1 = M.Square(), M.Triangle().shift(M.RIGHT * 3)
        g = M.VGroup(x0, x1)
        sc.add(g, x0, x1)
        sc.play(M.ReplacementTransform(g, M.VGroup(x0.copy(), M.Circle().shift(M.RIGHT * 3))))
        sc.wait(1)


def lagged(sc, lag: float):
    """Two circles replaced by squares under a rate that ends at 0, p**2 (1 - p)**2, lagged or not:
    with a lag of 0.5 the first pair's sub-alpha at the finish is 1.5, so it ends at 0.5625."""
    g = M.VGroup(M.Circle(), M.Circle().shift(M.RIGHT * 3))
    sc.add(g)
    sc.play(M.ReplacementTransform(g, M.VGroup(M.Square(), M.Square().shift(M.RIGHT * 3)), lag_ratio=lag,
                                   rate_func=lambda p: p * p * (1 - p) * (1 - p)))
    sc.play(M.FadeOut(g))


def push_faded_up(sc):
    """A push onto an equal member, then the source faded out moving up."""
    a = M.Square()
    b = a.copy()
    sc.add(a)
    sc.play(M.ReplacementTransform(a, M.VGroup(b)))
    sc.play(M.FadeOut(a, shift=M.UP))


GRID = {
    **{f"clip on {end} {k}, {use} faded": (lambda sc, k=k, end=end, use=use: clip_grid(sc, k, end, use))
       for end in ("source", "target", "both") for k in range(3) for use in ("all", "middle")
       if use == "all" or end == "source"},
    **{f"operand {first}, unlike {k}": (lambda sc, k=k, first=first: operand_grid(sc, k, first))
       for first in ("unlike", "alike", "neither") for k in range(3)},
    **{f"listed {''.join(map(str, listed))}, unlike {k}": (lambda sc, k=k, listed=listed: listed_grid(sc, k, listed))
       for listed in ((0, 1, 2), (2, 1, 0), (1,)) for k in range(3) if len(listed) == 3 or k < 2},
    **{f"read's {w}": (lambda sc, w=w: reviewed(sc, w)) for w in ("C1", "C2", "C3")},
    "lagged 0.5, rate ending at 0": lambda sc: lagged(sc, 0.5),
    "unlagged, rate ending at 0": lambda sc: lagged(sc, 0.0),
    "push alike, faded moving up": push_faded_up,
}


SCENES = {
    "u2 not alike": lambda sc: u2_listed(sc, False),
    "u2 alike": lambda sc: u2_listed(sc, True),
    "foreground": foreground,
    "follower": follower,
    "captured": captured,
    "captured copy": captured_copy,
    "there and back, fewer points": lambda sc: there_and_back(sc, True),
    "there and back, more points": lambda sc: there_and_back(sc, False),
    "push": push,
    "tfc then tms": tfc_then_tms,
    "paint": paint,
    "pad": pad,
    "push alike": push_alike,
    "push alike, its group faded": push_alike_group,
    "push alike from the group, a member faded": push_alike_member,
    "push, then its start read": push_get_start,
    "order as written": lambda sc: order(sc, False),
    "order with the remedy": lambda sc: order(sc, True),
    **GRID,
}


def _frames() -> tuple[list, list]:
    """Per play: frames written, and the kept pictures `(read, picture)`."""
    plays, kept = [], []
    for i, p in enumerate(PLAYS):
        pics = p["pictures"] or [p["start"]] * p["written"]
        pics = pics[:p["written"]] if p["written"] else pics
        n = len(pics)
        plays.append(n)
        for k in sorted({0, n // 2, n - 1}) if n else ():
            kept.append((i, k, pics[k]))
    if PLAYS:
        kept.append((len(PLAYS) - 1, plays[-1], PLAYS[-1]["after"]))  # the scene after the last play
    return plays, kept


def _case(name: str, plays: list, kept: list) -> dict:
    return {"name": name, "plays": plays, "kept": [
        {"play": i, "read": k, "members": [{"points": f64(p), "style": f64(s), "class": c} for p, s, c in pic]}
        for i, k, pic in kept]}


def record_corpus(name: str, cases: dict) -> dict:
    PLAYS.clear()
    G.play_case(json.loads(json.dumps(cases[name])), copies="all")
    return _case(name, *_frames())


def record_scene(name: str) -> dict:
    PLAYS.clear()

    class S(M.Scene):
        def construct(self):
            SCENES[name](self)
    try:
        S().render()
    except Exception as e:  # noqa: BLE001  a scene Manim refuses: its frames up to the refusal, and why
        return {**_case(name, *_frames()), "error": f"{type(e).__name__}: {e}"}
    return _case(name, *_frames())


def same(a: dict, b: dict) -> bool:
    """Whether two recorded cases keep the same pictures, members in order."""
    if a["plays"] != b["plays"] or len(a["kept"]) != len(b["kept"]):
        return False
    for x, y in zip(a["kept"], b["kept"], strict=True):
        if len(x["members"]) != len(y["members"]):
            return False
        for m, n in zip(x["members"], y["members"], strict=True):
            for f in ("points", "style"):
                if m[f]["shape"] != n[f]["shape"] or m[f]["f64le"] != n[f]["f64le"]:
                    return False
    return True


if __name__ == "__main__":
    import os

    if os.environ.get("PYTHONHASHSEED") != "0":
        sys.exit("run under PYTHONHASHSEED=0 (the module's docstring)")
    M.config.dry_run = True
    M.config.pixel_width, M.config.pixel_height = 64, 36
    M.config.progress_bar = "none"
    M.config.verbosity = "ERROR"
    corpus = {c["name"]: c for f in ("scenelist.json", "owners_manim.json")
              for c in json.loads((GEN / f).read_text())["cases"]}
    records = [record_corpus(n, corpus) for n in CORPUS] + [record_scene(n) for n in SCENES]
    by = {r["name"]: r for r in records}
    if not same(by["order as written"], by["order with the remedy"]):
        sys.exit("the remedy does not draw what the case as written draws in Manim, in its order")
    if "--check" in sys.argv:
        print(f"{len(records)} cases; the remedy draws the case as written, in its order")
    else:
        out = write("replaced_source_rows", records, __file__)
        print(f"{out.name}: {len(records)} cases, {out.stat().st_size} bytes")
