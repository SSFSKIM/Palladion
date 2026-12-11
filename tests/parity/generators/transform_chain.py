"""Golden: what a `Transform` leaves for the plays after it, through the pinned release's own
scene loop (C3 V10, for V5's `Transform` cut). Runs under the pinned release's venv:

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/transform_chain.py [--check]

The runner is `_scene_loop.py` at 10 fps; every play is read at each frame's end and once
after it returns, so the reads V5 asked for (after each play, and at frame 5 of each later
play) are among them. Each watched handle's read is
`family_members_with_points()` in order, each member's points (anchors and handles), fill
and stroke RGBA and stroke width (`style`, the first of each). Shapes are a Circle (8
curves), a Square (4) and a Triangle (3) at distinct places, so the first link pads its
target. Where a play's animation is built from what the plays before it left (`g[0]`,
`.animate`), its program continues just before it, as a script builds it.

Each case's `expect` is stated before it was recorded where the release's behaviour can be
predicted (a Transform ends on its target's box; a remover leaves the scene; a reversed rate
ends where it began); where it is read off the release, the case says so and its predicate
is the reading.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from _golden import write  # noqa: E402
from _scene_loop import record  # noqa: E402

FPS = 10
LINE = "V5's Transform cut: the state a Transform leaves for later plays"


def reversed_rate(t):
    return 1 - t


def ChangeSpeedOnce(anim):
    """`ChangeSpeed(anim, {0: 1}, rate_func=there_and_back)` (a dict of numbers has no program form)."""
    return manim.ChangeSpeed(anim, {0: 1}, rate_func=manim.rate_functions.there_and_back)


EXTRA = {"rate_reversed": lambda: reversed_rate, "ChangeSpeedOnce": ChangeSpeedOnce}


def shape(name, cls, at, **kw):
    return [["new", name, cls, kw] if kw else ["new", name, cls], ["do", name, "move_to", [{"point": list(at)}]]]


BASE = (shape("a", "Circle", (-3.0, 0.0, 0.0), radius=0.5) + shape("b", "Square", (0.0, 1.0, 0.0), side_length=1.0)
        + shape("c", "Triangle", (3.0, -1.0, 0.0)) + shape("d", "Square", (-3.0, -2.0, 0.0), side_length=0.5))
BOX0 = {"a": np.array([-3.5, -0.5, -2.5, 0.5])}


def close(a, b, tol=1e-6):
    a, b = np.asarray(a, dtype=float), np.asarray(b, dtype=float)
    return a.shape == b.shape and bool(np.all(np.abs(a - b) <= tol))


def ok(**conds):
    bad = [k for k, v in conds.items() if not v]
    return True if not bad else "fails: " + ", ".join(bad)


def ends_as(r, p, name, target):
    """After play p, `name`'s box is `target`'s."""
    return close(r.box(p, name), r.box(p, target))


CASES = []


def case(name, steps, plays, watch, expect, add=("a",), read_off=False):
    CASES.append({"name": name + (" (read off the release)" if read_off else ""), "line": LINE, "steps": steps,
                  "plays": plays, "watch": list(watch), "add": list(add), "expect": expect, "extra": EXTRA,
                  "fps": FPS})


T = lambda n, src, tgt, **kw: ["new", n, "Transform", f"${src}", f"${tgt}", kw] if kw else ["new", n, "Transform", f"${src}", f"${tgt}"]  # noqa: E731

# 1. a chain of two
case("1. Transform(a, b), then Transform(a, c)", BASE + [T("t1", "a", "b"), T("t2", "a", "c")], [["t1"], ["t2"]],
     ("a", "b", "c"), lambda r: ok(first=ends_as(r, 0, "a", "b"), second=ends_as(r, 1, "a", "c")))

# 2. a chain of three, as plays and as one Succession
BASE3 = BASE + shape("e", "Circle", (0.0, -2.5, 0.0), radius=0.25)
case("2a. a chain of three as plays: Transform(a, b), Transform(a, c), Transform(a, e)",
     BASE3 + [T("t1", "a", "b"), T("t2", "a", "c"), T("t3", "a", "e")], [["t1"], ["t2"], ["t3"]], ("a", "b", "c", "e"),
     lambda r: ok(first=ends_as(r, 0, "a", "b"), second=ends_as(r, 1, "a", "c"), third=ends_as(r, 2, "a", "e")))
case("2b. the same chain as Succession members of one play",
     BASE3 + [T("t1", "a", "b"), T("t2", "a", "c"), T("t3", "a", "e"), ["new", "s", "Succession", "$t1", "$t2", "$t3"]],
     [["s"]], ("a", "b", "c", "e"), lambda r: ok(third=ends_as(r, 0, "a", "e")))

# 3. a family that grows, and one that shrinks
GROW = (BASE + shape("s1", "Square", (-3.0, 2.0, 0.0), side_length=0.5) + shape("s2", "Square", (-2.0, 2.0, 0.0), side_length=0.5)
        + shape("t1", "Circle", (1.0, 2.0, 0.0), radius=0.25) + shape("t2", "Circle", (2.0, 2.0, 0.0), radius=0.25)
        + shape("t3", "Circle", (3.0, 2.0, 0.0), radius=0.25))
case("3a. Transform(VGroup(s1, s2), VGroup(t1, t2, t3)), then Transform(that source, c): the family grows",
     GROW + [["new", "src", "VGroup", "$s1", "$s2"], ["new", "tgt", "VGroup", "$t1", "$t2", "$t3"],
             T("x1", "src", "tgt"), T("x2", "src", "c")], [["x1"], ["x2"]], ("src", "tgt", "c"),
     lambda r: ok(grew=r.members(0, "src")[-1] == 3, first=ends_as(r, 0, "src", "tgt"), second=ends_as(r, 1, "src", "c")),
     add=("src",))
case("3b. the reverse, three into two, then into c: the target is padded",
     GROW + [["new", "src", "VGroup", "$t1", "$t2", "$t3"], ["new", "tgt", "VGroup", "$s1", "$s2"],
             T("x1", "src", "tgt"), T("x2", "src", "c")], [["x1"], ["x2"]], ("src", "tgt", "c"),
     lambda r: ok(kept=r.members(0, "src")[-1] == 3, first=ends_as(r, 0, "src", "tgt"), second=ends_as(r, 1, "src", "c")),
     add=("src",))

# 4. a source in one plain group, and in two
case("4a. g = VGroup(a, d); Transform(a, b), then FadeOut(g)",
     BASE + [["new", "g", "VGroup", "$a", "$d"], T("t1", "a", "b"), ["new", "f", "FadeOut", "$g"]], [["t1"], ["f"]],
     ("a", "b", "d", "g"), lambda r: ok(first=ends_as(r, 0, "a", "b"), gone=not r.present(1, "a")[-1] and not r.present(1, "d")[-1]),
     add=("g",))
case("4b. a in g1 and g2; Transform(a, b), then FadeOut(g1), then FadeOut(g2)",
     BASE + [["new", "g1", "VGroup", "$a", "$d"], ["new", "g2", "VGroup", "$a"], T("t1", "a", "b"),
             ["new", "f1", "FadeOut", "$g1"], ["new", "f2", "FadeOut", "$g2"]], [["t1"], ["f1"], ["f2"]],
     ("a", "b", "d", "g1", "g2"), lambda r: ok(first=ends_as(r, 0, "a", "b"), gone=not r.present(2, "a")[-1]),
     add=("g1", "g2"))

# 5. a group holding one member of the source, and a ReplacementTransform through it
case("5. Transform(VGroup(a, d), b), then ReplacementTransform(g[0], e) with g[0] read after the first play",
     BASE3 + [["new", "g", "VGroup", "$a", "$d"], T("t1", "g", "b")],
     [["t1"], {"steps": [["let", "g0", "g", "__getitem__", [0]], ["new", "r", "ReplacementTransform", "$g0", "$e"]],
               "play": ["r"]}],
     ("g", "a", "d", "b", "e"), lambda r: ok(first=ends_as(r, 0, "g", "b"), into=r.present(1, "e")[-1]),
     add=("g",), read_off=True)

# 6. a remover, then a second link
case("6. Transform(a, b, remover=True), then Transform(a, c)",
     BASE + [T("t1", "a", "b", remover=True), T("t2", "a", "c")], [["t1"], ["t2"]], ("a", "b", "c"),
     lambda r: ok(removed=not r.present(0, "a")[-1], back=r.present(1, "a")[-1], second=ends_as(r, 1, "a", "c")))

# 7. a reversed rate
case("7. Transform(a, b, rate_func=lambda t: 1 - t), then Transform(a, c)",
     BASE + [["new", "rev", "rate_reversed"], T("t1", "a", "b", rate_func="$rev"), T("t2", "a", "c")],
     [["t1"], ["t2"]], ("a", "b", "c"),
     lambda r: ok(start=close(r.box(0, "a"), BOX0["a"]), second=ends_as(r, 1, "a", "c")))

# 8. what follows a Transform: on the subject, and on its owner
AFTER = {"FadeOut": lambda o: [["new", "n", "FadeOut", f"${o}"]],
         "animate.shift(UP)": lambda o: [["let", "nb", o, "animate", []], ["let", "n", "nb", "shift", {"list": [{"point": [0.0, 1.0, 0.0]}]}]],
         "Indicate": lambda o: [["new", "n", "Indicate", f"${o}"]]}
for what, build in AFTER.items():
    for owner in ("a", "g"):
        steps = BASE + ([["new", "g", "VGroup", "$a", "$d"]] if owner == "g" else []) + [T("t1", "a", "b")]
        watch = ("a", "b") + (("g", "d") if owner == "g" else ())
        if what == "FadeOut":
            exp = (lambda o: lambda r: ok(first=ends_as(r, 0, "a", "b"), gone=not r.present(1, "a")[-1]))(owner)
        elif what == "Indicate":
            exp = lambda r: ok(first=ends_as(r, 0, "a", "b"), back=ends_as(r, 1, "a", "b"))
        else:
            exp = lambda r: ok(first=ends_as(r, 0, "a", "b"), up=close(r.box(1, "a"), r.box(0, "a") + [0, 1, 0, 1]))
        case(f"8. Transform(a, b), then {what} of {'a' if owner == 'a' else 'g = VGroup(a, d)'}", steps,
             [["t1"], {"steps": build(owner), "play": ["n"]}], watch, exp, add=(owner,))

# 9. Write after the family grew
case("9. Transform(a, VGroup(t1, t2, t3)), then Write(a): every frame of the Write, and its run time",
     GROW + [["new", "tgt", "VGroup", "$t1", "$t2", "$t3"], T("t1x", "a", "tgt")],
     [["t1x"], {"steps": [["new", "w", "Write", "$a"]], "play": ["w"]}], ("a", "tgt"),
     lambda r: ok(first=ends_as(r, 0, "a", "tgt"), written=ends_as(r, 1, "a", "tgt")), read_off=True)

# 10. the loop idiom (`for c in targets: self.play(Transform(a, c))`): a loop and a helper have no program form,
# and what the release plays is its three plays, recorded here as such
case("10. the loop idiom over three targets: the loop's three plays, Transform(a, b), (a, c), (a, e)",
     BASE3 + [T("t1", "a", "b"), T("t2", "a", "c"), T("t3", "a", "e")], [["t1"], ["t2"], ["t3"]], ("a", "b", "c", "e"),
     lambda r: ok(first=ends_as(r, 0, "a", "b"), second=ends_as(r, 1, "a", "c"), third=ends_as(r, 2, "a", "e")))

# 11. a speed change, and a Succession beside a longer member
case("11a. ChangeSpeed(Transform(a, b), {0: 1}, rate_func=there_and_back), then Transform(a, c)",
     BASE + [T("t1", "a", "b"), ["new", "cs", "ChangeSpeedOnce", "$t1"], T("t2", "a", "c")], [["cs"], ["t2"]],
     ("a", "b", "c"), lambda r: ok(start=close(r.box(0, "a"), BOX0["a"], 1e-3), second=ends_as(r, 1, "a", "c")))
case("11b. Transform(a, b), then AnimationGroup(Succession(FadeOut(a), Wait(1)), Indicate(d, run_time=3))",
     BASE + [T("t1", "a", "b"), ["new", "fo", "FadeOut", "$a"], ["new", "w", "Wait", 1],
             ["new", "sc", "Succession", "$fo", "$w"], ["new", "ind", "Indicate", "$d", {"run_time": 3}],
             ["new", "ag", "AnimationGroup", "$sc", "$ind"]], [["t1"], ["ag"]], ("a", "b", "d"),
     lambda r: ok(first=ends_as(r, 0, "a", "b"), gone=not r.present(1, "a")[-1], long=r.frames(1) == 30),
     add=("a", "d"), read_off=True)
# the case of a target that moves during its play is refused by the SDK and has no golden


if __name__ == "__main__":
    records = [record(**c) for c in CASES]
    if "--check" in sys.argv:
        print(f"{len(records)} cases agree with their predicates")
    else:
        out = write("transform_chain", records, __file__)
        print(f"{out.name}: {len(records)} cases, {out.stat().st_size} bytes")
