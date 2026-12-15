"""The oracle's named cases (C3 V10, oracle v1, 2026-12-13): the seventeen shapes of reads a17c742f6363aa1ef and
afeee00fb1e391826, and the five critical scenes of stage C's read a6c3eb0a8d9d4f288, each a grammar case, with what
the release must show on them (the numbers the reads stated). `python shapes.py --out <jsonl> [--v3 <json>]` plays
them under the pinned venv and checks each, and, where V3's ledger (`release_spans_runs.json` on c3/v3-release-spans)
holds the same scene, that the record's V3 projection equals the ledger's.

Each shape is acceptance of v1 on the release side. Against the SDK (the comparator, later), shapes 10 to 12 are an
admission check (concrete on the head the read reviewed, `Unknown` on the shrunk head), shape 7 and criticals 1 and
2a count a compile abort or engine rejection as a failure, and shapes 8 and 9 are checks of the harness.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import grammar  # noqa: E402


def D(*xy):
    return {"cls": "Dot", "at": list(xy) if xy else [0, 0]}


def L(cls, *objs, target=None, args=(), **kw):
    return {"k": "leaf", "cls": cls, "objs": list(objs), "target": target, "args": list(args), "kw": kw}


def A(obj, method, *args, **kw):
    return {"k": "animate", "obj": obj, "method": method, "args": list(args), "kw": kw}


def G(cls, *members, **kw):
    return {"k": "group", "cls": cls, "members": list(members), "kw": kw}


def CS(member, speedinfo, **kw):
    return {"k": "wrap", "cls": "ChangeSpeed", "member": member, "speedinfo": speedinfo, "kw": kw}


def P(*items, pin=None):
    return {"op": "play", "items": list(items), "pin": pin}


def W(t=1.0):
    return {"op": "wait", "t": t}


def case(cid, objects, timeline, add=(), watched=None, fps=10, tail=0.0, foreground=(), **extra):
    setup = [{"op": "add", "objs": list(add)}] if add else []
    if foreground:
        setup.append({"op": "add_foreground", "objs": list(foreground)})
    return {"id": cid, "version": grammar.GRAMMAR_VERSION, "seed": None, "fps": fps, "objects": objects,
            "watched": list(objects) if watched is None else list(watched), "updater": grammar.UPDATER["signature"],
            "setup": setup, "timeline": timeline, "tail": tail, **extra}


X = {"x": D()}
XY = {"x": D(), "y": D(-2, -1)}
XYZ = {"x": D(), "y": D(-2, -1), "z": D(1, 1)}


def rng(a, b):
    return list(range(a, b))


# ---- each named case: (case, V3 ledger key or None, [(what, check(record) -> bool)])
def calls(rec, n, kind):
    return rec["v3"]["calls"][n][kind]


def drawn_at(rec, k):
    v = None
    for f, s in rec["drawn"]:
        if f <= k:
            v = s
    return [] if not v else v.split(",")


def at(rle, k):
    v = None
    for f, s in rle:
        if f <= k:
            v = s
    return [] if not v else v.split(",")


def classes(names, rec_case):
    out = []
    for n in names:
        base = n.split("'")[0].split("/")[0]
        out.append(rec_case["objects"][base]["cls"] if base in rec_case["objects"] else n.split("#")[0])
    return out


def SHAPES():
    out = []
    # 1. `.animate` built before an enclosing group suspends x: V3's own construction (lagged-animate)
    out.append((case("s1-lagged-animate", XY, [P(G("LaggedStart", A("x", "shift", "RIGHT"), A("y", "shift", "UP"),
                                                   lag_ratio=0.5))], add="xy", tail=1.0),
                "lagged-animate", [("x's copies called on frames 1 to 11", lambda r: calls(r, "x", "copies") == rng(1, 12))]))
    # 2. presence at a play's clean-up
    out.append((case("s2a-fadeout-unsuspended", X, [P(L("FadeOut", "x", suspend_mobject_updating=False), L("Wait", run_time=2))],
                     add="x", tail=1.0), "read-2a-fadeout-unsuspended",
                [("x called on frames 0 to 19", lambda r: sorted(set(calls(r, "x", "pass") + calls(r, "x", "zero") + calls(r, "x", "copies"))) == rng(0, 20))]))
    out.append((case("s2b-fadeout-in-branch", X, [P(G("Succession", L("FadeOut", "x"), L("Wait", run_time=1)), L("Wait", run_time=3))],
                     add="x", tail=1.0), "read-2b-fadeout-in-branch",
                [("x itself called on frames 10 to 29", lambda r: sorted(set(calls(r, "x", "pass") + calls(r, "x", "zero"))) == rng(10, 30))]))
    # 3. a rejected play keeps its zero-step boundary
    out.append((case("s3-rotate-beside", XY, [W(1), P(L("Rotate", "y", args=["1"])), W(1)], add="xy"),
                "read-3-rotate-beside", [("x has a dt-0 call at frame 10", lambda r: 10 in calls(r, "x", "zero"))]))
    # 4. an unported morph's target
    for cls, key in (("ReplacementTransform", "read-4-replacement"), ("TransformMatchingShapes", "read-4-matching-shapes"),
                     ("FadeTransform", "read-4-fade-transform")):
        out.append((case(f"s4-{cls}", XY, [P(L(cls, "x", target="y"))], add="x", tail=1.0), key,
                    [("y's copies called on frames 1 to 9 (the read's bracket)", lambda r: set(rng(1, 10)) <= set(calls(r, "y", "copies")))]))
    # 5. a wrapper's introducer flag
    for sus, key in ((None, "read-5-changespeed-fadein"), (False, "read-5-changespeed-fadein-unsuspended")):
        kw = {} if sus is None else {"suspend_mobject_updating": False}
        out.append((case(f"s5-changespeed-fadein{'' if sus is None else '-unsuspended'}", X,
                         [P(G("AnimationGroup", CS(L("FadeIn", "x", **kw), [[0, 1], [1, 1]]), L("Wait", run_time=2)))], tail=1.0),
                    key, [("no copy calls", lambda r: calls(r, "x", "copies") == []),
                          ("the group's flag holds over [0, 20)", lambda r: r["flags"]["x"][:20] == "s" * 20)]))
    # 6. a zero-duration group, its rate the read's `lambda t: t`; and with Manim's own `linear` (clamped to [0, 1]),
    # under which the release does run the members, so their copies are called (a case of its own, not the read's)
    out.append((case("s6-zero-duration-group", X, [P(G("AnimationGroup", L("FadeIn", "x"), L("Wait", run_time=1), run_time=0,
                                                       rate_func="identity"), L("Wait", run_time=1))], tail=1.0),
                "read-6-zero-duration-group", [("no copy calls", lambda r: calls(r, "x", "copies") == [])]))
    out.append((case("s6-zero-duration-group-manim-linear", X, [P(G("AnimationGroup", L("FadeIn", "x"), L("Wait", run_time=1),
                                                                    run_time=0, rate_func="linear"), L("Wait", run_time=1))],
                     tail=1.0), None, [("copies called on frames 1 to 9", lambda r: calls(r, "x", "copies") == rng(1, 10))]))
    # 7. a time-varying group rate (the SDK side must answer Unknown and not abort; here: the release plays it)
    out.append((case("s7-time-varying-rate", X, [P(G("AnimationGroup", L("Wait", run_time=1), group="x", rate_func="clock"))],
                     add="x", tail=1.0), None, [("the release plays it", lambda r: r["status"] == "ok")]))
    # 8. harness: a fault in the recorder is a harness failure, never a refusal
    out.append((case("s8-harness-injected", X, [P(L("Indicate", "x"))], add="x", tail=1.0, inject="record"), None,
                [("an injected recorder fault fails the run as harness", lambda r: r["status"] == "harness")]))
    # 9. harness: a refused case, then a valid one, each in its own process (checked in main against the solo run)
    out.append((case("s9-refused", X, [P(L("FadeIn", "nothere"))], add="x", tail=1.0), None,
                [("the release refuses it", lambda r: r["status"] in ("refused", "harness"))]))
    out.append((case("s9-valid-after-refused", X, [P(L("Indicate", "x"))], add="x", tail=1.0), None,
                [("plays", lambda r: r["status"] == "ok")]))
    # 10. a wrapper filling a root play
    out.append((case("s10-wrapper-root", X, [P(CS(L("FadeIn", "x"), [[0, 1], [1, 1]])), W(1)]), None,
                [("flag over [0, 10)", lambda r: r["flags"]["x"][:10] == "s" * 10 and r["flags"]["x"][10:] == "." * 10),
                 ("copies on [0, 10)", lambda r: calls(r, "x", "copies") == rng(0, 10)),
                 ("original calls on [10, 20)", lambda r: sorted(set(calls(r, "x", "pass") + calls(r, "x", "zero"))) == rng(10, 20))]))
    # 11. a subclass of a timeline structure
    out.append((case("s11-my-parallel", X, [P(G("MyParallel", L("Indicate", "x"), L("Wait", run_time=1)))], add="x", tail=1.0),
                None, [("plays", lambda r: r["status"] == "ok")]))
    out.append((case("s11-my-sequential", X, [P(G("MySequential", L("Indicate", "x")))], add="x", tail=1.0),
                None, [("plays", lambda r: r["status"] == "ok")]))
    # 12. a class passing by its name string
    out.append((case("s12-alias", X, [P(L("Alias", "x"))], add="x", tail=1.0), None, [("plays", lambda r: r["status"] == "ok")]))
    # 13. an operand in __slots__
    out.append((case("s13-novel", XY, [P(L("Novel", "x", target="y"))], add="xy", tail=1.0), None,
                [("y held on [0, 10)", lambda r: r["flags"]["y"][:10] == "s" * 10 and "s" not in r["flags"]["y"][10:]),
                 ("y called only on [10, 20)", lambda r: sorted(set(calls(r, "y", "pass") + calls(r, "y", "zero"))) == rng(10, 20))]))
    # 14. a collection with no node
    VG = {"g": {"cls": "VGroup", "of": ["a", "b"]}, "a": D(), "b": D(-1, 0)}
    for nm, body, key in (("rotate", [P(L("Rotate", "g", args=["1"])), W(1)], None),
                          ("indicate", [P(L("Indicate", "g"))], "read-c5-indicate-vgroup")):
        out.append((case(f"s14-{nm}-vgroup", VG, body, add="g", tail=1.0 if nm == "indicate" else 0.0), key,
                    [("g's copies called on [0, 10)", lambda r: calls(r, "g", "copies") == rng(0, 10)),
                     ("g itself on [10, 20)", lambda r: sorted(set(calls(r, "g", "pass") + calls(r, "g", "zero"))) == rng(10, 20))]))
    # 15. a structural nested Parallel's additions
    out.append((case("s15-nested-parallel", XY, [P(L("FadeOut", "x")), P(G("Structural", L("Indicate", "x"), L("Wait", run_time=1)),
                                                                          L("Wait", run_time=1))], add="xy", tail=1.0),
                "read-c6-nested-parallel", [("x itself never called after the fade",
                                             lambda r: calls(r, "x", "pass") == [] and calls(r, "x", "zero") == [])]))
    # 16. a pinned root's introducer
    out.append((case("s16-pinned-root", XY, [P(L("FadeIn", "x"), pin={"at": 1.0})], add="y"), "read-c7-pinned-root",
                [("x not called on frames 0 to 9", lambda r: not any(c[0] == "x" for cs in r["calls"][:10] for c in cs))]))
    # 17. gaps under root pins
    out.append((case("s17a-pinned-first", XY, [P(L("Indicate", "y"), pin={"at": 1.0})], add="xy", tail=1.0),
                "read-c8-pinned-first", [("y's zero steps at {0, 20}", lambda r: calls(r, "y", "zero") == [0, 20])]))
    out.append((case("s17b-pinned-after-wait", XY, [W(1), P(L("Indicate", "y"), pin={"at": 2.0})], add="xy", tail=1.0),
                "read-c8-pinned-after-wait", [("frame 10 present in y's zero steps", lambda r: 10 in calls(r, "y", "zero"))]))
    return out


def CRITICALS():
    out = []
    # 1: x, y added, z absent; the default raised RuntimeError (a failure at efeb50ef9)
    out.append((case("c1-subframe-remover-after-parallel", XYZ,
                     [P(L("Indicate", "x"), L("Indicate", "y")), P(L("FadeOut", "z", run_time=0.05)), W(0.5)],
                     add="xy", watched=[]), None,
                [("plays; z drawn on the fade's one frame, then off",
                  lambda r: r["status"] == "ok" and "z" in drawn_at(r, 10) and "z" not in drawn_at(r, 11))]))
    # 2a: z absent; the default gave an engine PROPERTY_CONFLICT (a failure)
    out.append((case("c2a-subframe-then-fade-of-absent", {"z": D(1, 1)},
                     [P(L("FadeOut", "z", run_time=0.05)), P(L("FadeOut", "z")), W(0.5)], watched=[]), None,
                [("plays; z drawn on frame 0 and through the second fade, then off",
                  lambda r: r["status"] == "ok" and "z" in drawn_at(r, 0) and "z" in drawn_at(r, 1)
                  and "z" not in drawn_at(r, r["frames"] - 1))]))
    # 2b: x added; the default draws z at frame 12, the release's list is empty
    out.append((case("c2b-replacement-then-subframe-remover", {"x": D(), "z": D(1, 1)},
                     [P(L("ReplacementTransform", "x", target="z")), P(L("FadeOut", "z", run_time=0.05)), W(0.5)],
                     add="x", watched=[]), None,
                [("the release draws nothing at frame 12 (its list holds only the Wait's empty Mobject)",
                  lambda r: drawn_at(r, 12) == [] and all(n.startswith("Mobject#") for n in at(r["listed"], 12)))]))
    # 3a: the release paints x, y, z during the play and after
    out.append((case("c3a-unequal-introducers", XYZ,
                     [P(L("FadeIn", "x"), L("FadeIn", "y", run_time=0.5), L("FadeIn", "z"))], watched=[], tail=1.0), None,
                [("paints x, y, z during the play (frame 7) and after (frame 15)",
                  lambda r: drawn_at(r, 7) == ["x", "y", "z"] and drawn_at(r, 15) == ["x", "y", "z"])]))
    # 3b: y, z added; the release paints y, z, x
    out.append((case("c3b-introducer-beside-remover", XYZ,
                     [P(L("FadeIn", "x", run_time=0.5), L("FadeOut", "y", "z"))], add="yz", watched=[], tail=1.0), None,
                [("paints y, z, x during the play (frame 2)", lambda r: drawn_at(r, 2) == ["y", "z", "x"])]))
    # 4: square a added; FadeTransform(a, b, key="k") beside FadeIn(c): Square, Circle, Triangle at frame 5
    out.append((case("c4-fadetransform-key-beside-introducer",
                     {"a": {"cls": "Square", "at": [-1, 0]}, "b": {"cls": "Circle", "at": [1, 0]},
                      "c": {"cls": "Triangle", "at": [0, 1]}},
                     [P(dict(L("FadeTransform", "a", target="b"), key="k"), L("FadeIn", "c"))], add="a", watched=[], tail=1.0),
                None, [("draws Square, Circle, Triangle at frame 5", lambda r: classes(drawn_at(r, 5), _C4) == ["Square", "Circle", "Triangle"])]))
    # 5: foreground x, y; add w; ReplacementTransform(x, z) then Indicate(y): frame 15 renders w, z, x, y
    out.append((case("c5-foreground-reappend", {"x": D(), "y": D(-2, -1), "z": D(1, 1), "w": D(0, -2)},
                     [P(L("ReplacementTransform", "x", target="z")), P(L("Indicate", "y"))],
                     add="", foreground="xy", watched=[], tail=0.0, pre_add_after_foreground=["w"]), None,
                [("mobjects [w, z, y], foreground [x, y], drawn w, z, x, y at frame 15",
                  lambda r: at(r["listed"], 15) == ["w", "z", "y"] and at(r["fg"], 15) == ["x", "y"]
                  and drawn_at(r, 15) == ["w", "z", "x", "y"])]))
    # the grammar item beside them: a chain of 13 ReplacementTransforms draws one object at a time
    chain = {f"r{i}": {"cls": "Square" if i % 2 == 0 else "Circle", "at": [0, 0]} for i in range(14)}
    out.append((case("chain-13-replacements", chain, [P(L("ReplacementTransform", f"r{i}", target=f"r{i+1}"))
                                                      for i in range(13)], add=["r0"], watched=[], tail=0.5), None,
                [("one object drawn at every frame", lambda r: all(len(s.split(",")) == 1 for _f, s in r["drawn"]))]))
    return out


_C4 = None


def all_cases():
    global _C4
    out = SHAPES() + CRITICALS()
    for c, _k, _ch in out:
        if c["id"].startswith("c5-"):  # add(w) after add_foreground_mobjects(x, y)
            c["setup"].append({"op": "add", "objs": c.pop("pre_add_after_foreground")})
        if c["id"].startswith("c4-"):
            _C4 = c
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--v3")
    ap.add_argument("--workers", type=int, default=8)
    a = ap.parse_args()
    import release
    named = all_cases()
    recs = release.run_many([c for c, _k, _ch in named], a.workers)
    solo = release.run_many([c for c, _k, _ch in named if c["id"] == "s9-valid-after-refused"], 1)[0]
    v3 = json.load(open(a.v3)) if a.v3 else {}
    bad = 0
    with open(a.out, "w") as f:
        for (c, key, checks), r in zip(named, recs):
            f.write(json.dumps({"case": c, "record": r}, separators=(",", ":")) + "\n")
            res = []
            for what, chk in checks:
                try:
                    ok = bool(chk(r))
                except Exception as e:  # noqa: BLE001
                    ok, what = False, f"{what} (check raised {type(e).__name__}: {e})"
                res.append((ok, what))
            if key and key in v3 and r["status"] == "ok":
                want, got = v3[key], r["v3"]
                same = want["frames"] == got["frames"] and all(
                    want["flags"][n] == got["flags"][n] and
                    all(want["calls"][n][kd] == got["calls"][n][kd] for kd in ("pass", "zero", "copies")) and
                    [s[:2] for s in want["spans"][n]] == [s[:2] for s in got["spans"][n]]
                    for n in want["flags"] if n in got["flags"])
                res.append((same, f"V3 projection equals the ledger's {key}"))
            if c["id"] == "s9-valid-after-refused":
                strip = lambda d: {k: v for k, v in d.items() if k != "seconds"}  # noqa: E731
                res.append((strip(solo) == strip(r), "same record as its solo run"))
            for ok, what in res:
                bad += not ok
                print(f"{'PASS' if ok else 'FAIL'}  {c['id']:44s} {what}")
            print(f"      {c['id']:44s} status={r['status']} frames={r.get('frames')} seconds={r.get('seconds')}"
                  + (f" error={r.get('error')}" if r.get("error") else ""))
    print("failures:", bad)


if __name__ == "__main__":
    main()
