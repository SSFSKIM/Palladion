"""Bound the fixed-play slice: shape match plus P1 run verdicts, not SDK builds.

Run with paths to the raw P1 data and the reference root. Never import or
execute an author's program. P1 held records are dynamic but omit method
names, unheld plays and fade options. Recover those from the play arguments
in construct and its statically reachable local helpers. An unresolved
argument is a separate bucket; a shape can be in an unexecuted branch.
"""
import ast
from collections import Counter
import json
import os
from pathlib import Path
import sys

from ceilings import mirror


def readers():
    # Reuse V10's local definition/import reader, not its reference scan.
    d = Path(__file__).resolve().parents[1] / "2026-12-15-p1-c3-v10-visibility"
    src = (d / "redraw/redraw.py").read_text()
    ns = {"ast": ast, "os": os}
    exec(src[src.index("def parse(path)"):src.index("def enclosing_fns(")], ns)
    return ns


def play_shape(arg):
    methods = []
    while isinstance(arg, ast.Call) and isinstance(arg.func, ast.Attribute):
        method, receiver = arg.func.attr, arg.func.value
        if method == "animate":
            return ".animate." + ".".join(reversed(methods))
        methods.append(method)
        if isinstance(receiver, ast.Attribute) and receiver.attr == "animate":
            return ".animate." + ".".join(reversed(methods))
        arg = receiver
    if isinstance(arg, ast.Call) and isinstance(arg.func, ast.Name) and not methods:
        name = arg.func.id
        if name in ("FadeIn", "FadeOut"):
            if any(k.arg in ("shift", "scale", "target_position", "lag_ratio", None) for k in arg.keywords):
                return "fade with options"
            return "fade"
        return name
    return "unresolved"


def shapes(r, root, key):
    video, unit, scene = key
    src = root / video / "source"
    m = r["mod_for"](str(src / unit), str(src))
    chain = r["class_chain"](m, scene)
    todo = [r["method"](chain, "construct")]
    found, seen = set(), set()
    if not todo[0]:
        return {"unresolved"}
    while todo:
        mm, fn = todo.pop()
        if id(fn) in seen:
            continue
        seen.add(id(fn))
        for n in ast.walk(fn):
            if not isinstance(n, ast.Call):
                continue
            f, helper = n.func, None
            if isinstance(f, ast.Attribute) and f.attr == "play":
                if len(n.args) != 1:
                    found.add("parallel")
                found.update(play_shape(a) for a in n.args)
            elif isinstance(f, ast.Attribute) and isinstance(f.value, ast.Name) and f.value.id == "self":
                helper = r["method"](chain, f.attr)
            elif isinstance(f, ast.Name):
                helper = r["resolve_name"](mm, f.id)
            if helper and isinstance(helper[1], (ast.FunctionDef, ast.AsyncFunctionDef)):
                todo.append(helper)
    return found


def main(data, root):
    m, r = mirror(data), readers()
    seven = {"bake:hold", "bake:two-writers", "BAKE_LIVE_OBJECT_WRITE", "bake:live-copy",
             "BAKE_ANIMATED_READ", "BAKE_MAKES_MOBJECT", "admission:clause-2"}
    nine = seven | {"MANIM_IDIOM:always-redraw", "TIME_VARYING_READ:construct"}
    fired = m["fired"]
    rows = []
    for line in open(data / "admit.jsonl"):
        d = json.loads(line)
        if d.get("t") != "admit":
            continue
        key = tuple(d[z] for z in ("video", "unit", "scene"))
        if key not in m["core_set"]:
            continue
        facts = fired(d, "default")
        m["fired"] = lambda d, clock: facts
        if m["outcome"](d, "default", nine)[0] != "builds":
            continue
        now = m["outcome"](d, "default", seven)[0] == "builds"
        ups = [u for u in d["updaters"].values() if u["added_by"] == "author"]
        live = {c for c in facts[1][2] if c in {"bake:hold", "bake:live-copy", "bake:two-writers",
                                              "BAKE_LIVE_OBJECT_WRITE"}} if facts[1] else set()
        dynamic = {h["class"] for u in ups for h in u["holds"] if h["attached"] and h["suspends"]}
        dynamic.update(u["two_writers_bake"][2] for u in ups if u.get("two_writers_bake"))
        scratch = {u["makes"][1] for u in ups if u.get("makes")}
        shape = shapes(r, root, key)
        extra = shape - {"Wait", "fade", ".animate.shift"}
        if not shape and dynamic:
            extra.add("unresolved")
        rows.append((now, key in m["kept"], key[-1], live, dynamic, scratch, extra))
        r["_mods"].clear()
    print("Default clock; shape match plus P1 run verdicts. Distinct scenes [files].")
    for label, group in (("seven", [x for x in rows if x[0]]), ("nine", rows)):
        def count(pred):
            got = [x for x in group if pred(x)]
            return f"{sum(x[1] for x in got)} [{len(got)}]"
        print(label, count(lambda x: True))
        print("  no interleaving stop in P1", count(lambda x: not x[3]))
        print("  shape accepted, all plays", count(lambda x: not x[6]))
        print("  no interleaving stop OR shape accepted", count(lambda x: not x[3] or not x[6]))
        print("  dynamic hold/writer classes", Counter(k for x in group if x[1] for k in x[4]))
        print("  scratch", Counter(k for x in group if x[1] for k in x[5]))
        print("  extra play forms (nonexclusive)", Counter(k for x in group if x[1] for k in x[6]))
        print("  extras on scenes needing interleaving", Counter(k for x in group if x[1] and x[3] for k in x[6]))
    for now, kept, name, live, dyn, scratch, extra in rows:
        if now and kept:
            print(name, sorted(live), sorted(dyn), sorted(scratch), sorted(extra))


if __name__ == "__main__":
    main(Path(sys.argv[1]), Path(sys.argv[2]))
