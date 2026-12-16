"""mkhand.py OUT.jsonl: O12's hand-reduced oracle cases, one per suspected shape (grammar oracle-v1.3 case form)."""
import json, sys
POOL = {"x": {"cls": "Dot", "at": [0, 0]}, "g": {"cls": "VGroup", "of": ["g0", "g1"]}, "g0": {"cls": "Dot", "at": [1, 1]},
        "g1": {"cls": "Dot", "at": [1, -1]}, "y": {"cls": "Dot", "at": [-2, -1]}, "w": {"cls": "Dot", "at": [0, -2]},
        "a": {"cls": "Square", "at": [-3, 1]}, "b": {"cls": "Circle", "at": [3, 1]}, "c": {"cls": "Triangle", "at": [0, 2]},
        "z": {"cls": "Dot", "at": [2, 2]}}
def leaf(cls, o, rt, target=None, args=(), **kw):
    return {"k": "leaf", "cls": cls, "objs": [o] if o else [], "target": target, "args": list(args), "kw": {"run_time": rt, **kw}}
def anim(o, method, args, rt):
    return {"k": "animate", "obj": o, "method": method, "args": args, "kw": {"run_time": rt}}
def play(*items):
    return {"op": "play", "items": list(items), "pin": None}
def case(cid, fps, setup, timeline):
    return {"id": cid, "version": "oracle-v1.3", "seed": 0, "fps": fps, "watched": [], "updater": "(m, dt)",
            "objects": POOL, "setup": [{"op": "add", "objs": setup}], "timeline": timeline, "tail": 1.0}
RT = "ReplacementTransform"
C = [
    # A: a morph's source reused after it was replaced (as the next morph's target; re-added)
    case("hA-target", 10, ["a", "b", "z"], [play(leaf(RT, "a", 1.0, "b")), play(leaf(RT, "z", 1.0, "a"))]),
    case("hA-source", 10, ["a", "b", "c"], [play(leaf(RT, "a", 1.0, "b")), play(leaf(RT, "a", 1.0, "c"))]),
    case("hA-readd", 30, ["a", "z"], [play(leaf(RT, "a", 1.0, "z")), {"op": "add", "objs": ["a"]}, play(leaf("Wait", None, 0.5))]),
    # B: a morph shorter than half a frame
    case("hB-10fps", 10, ["c", "z"], [play(leaf(RT, "c", 0.05, "z")), play(leaf("Wait", None, 1.0))]),
    case("hB-60fps", 60, ["b", "c"], [play(leaf(RT, "b", 0.0083, "c")), play(leaf("Wait", None, 1.0))]),
    # E: a morph ending before its play, its target already shown
    case("hE-rt", 10, ["a", "y"], [play(leaf(RT, "a", 1.0, "y"), leaf("Wait", None, 2.0))]),
    case("hE-fadetransform", 10, ["z", "b"], [play(leaf("FadeTransform", "z", 1.0, "b"), leaf("Wait", None, 2.0))]),
    # F: an object off screen, animated by a non-introducer (bare, and under ChangeSpeed)
    case("hF-bare", 10, ["a"], [play(leaf("Rotate", "x", 0.35, None, ["1.0"]), leaf("Wait", None, 1.3))]),
    case("hF-changespeed", 10, ["a"], [play({"k": "wrap", "cls": "ChangeSpeed", "member": leaf("Rotate", "x", 0.35, None, ["1.0"]),
                                             "speedinfo": [[0, 1], [1, 1]], "kw": {}}, leaf("Wait", None, 1.3))]),
    case("hF-written-later", 10, ["a"], [play(leaf("Rotate", "x", 0.35, None, ["1.0"]), leaf("Wait", None, 1.3)), play(leaf("Write", "x", 0.5))]),
    case("hF-written-later-cs", 10, ["a"], [play({"k": "wrap", "cls": "ChangeSpeed", "member": leaf("Rotate", "x", 0.35, None, ["1.0"]),
                                                 "speedinfo": [[0, 1], [1, 1]], "kw": {}}, leaf("Wait", None, 1.3)), play(leaf("Write", "x", 0.5))]),
    # S: one object written by two animations of one play
    case("hS-animate-fadeout", 30, ["g"], [play(anim("g", "scale", ["1.5"], 0.77), leaf("FadeOut", "g", 1.3))]),
    case("hS-write-fadein", 10, ["z"], [play(leaf("Write", "z", 1.0), leaf("FadeIn", "z", 1.0))]),
    # D: a group animation over objects already shown
    case("hD-laggedstartmap", 60, ["g", "y"], [play({"k": "map", "cls": "LaggedStartMap", "leaf": "Indicate", "over": "g", "kw": {"run_time": 1.3}})]),
    case("hD-animationgroup", 10, ["a", "b", "c"], [play({"k": "group", "cls": "AnimationGroup", "members": [leaf("Indicate", "a", 1.0), leaf("Indicate", "b", 1.0)], "kw": {}})]),
    # T: run_time x fps not whole
    case("hT-shift", 30, ["a"], [play(anim("a", "shift", ["RIGHT"], 0.35))]),
    case("hT-write", 10, ["x"], [play(leaf("Write", "c", 0.35))]),
]
with open(sys.argv[1], "w") as f:
    for c in C:
        f.write(json.dumps(c) + "\n")
