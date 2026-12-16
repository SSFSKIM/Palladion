"""Run-mirror ceilings, not SDK builds (the P1 release records).

Pass the directory containing P1's raw admit.jsonl, copies.json, classes.json
and run6-core.jsonl. Read one scene at a time; use the cover's actual routing
even for classes masked by clause 2 in the committed summary.
"""

from pathlib import Path
import json
import sys


def mirror(data):
    root = Path(__file__).resolve().parents[1] / "2026-12-15-p1-c3-v10-visibility"
    src = (root / "redraw/cover.py").read_text()
    module = {"__file__": str(root / "p1/cover.py")}
    # Reuse the mirror verbatim, without its input loop and search. OUTDIR is
    # created by its preamble, so give it the already existing current directory.
    sys.argv = ["cover.py", *[str(data / s) for s in
                             ("admit.jsonl", "run6-core.jsonl", "copies.json", "classes.json")], "."]
    exec(src[:src.index("for line in open(ADMIT)")] + src[src.index("cp = json.load"):src.index("def summarize(")],
         module)
    return module


def main(data):
    m = mirror(data)
    fired = m["fired"]
    a = {"bake:hold", "bake:two-writers", "BAKE_LIVE_OBJECT_WRITE"}
    b = a | {"bake:live-copy"}
    c = b | {"BAKE_ANIMATED_READ"}
    d = c | {"BAKE_MAKES_MOBJECT", "admission:clause-2"}
    other = {"MANIM_IDIOM:always-redraw", "TIME_VARYING_READ:construct"}
    groups = {"hold + writers": a, "+ copies": b, "+ animated reads": c, "+ makes and clause 2": d,
              "without animated reads": d - {"BAKE_ANIMATED_READ"}, "without makes": d - {"BAKE_MAKES_MOBJECT"},
              "all seven + construct reads and always_redraw": d | other,
              "those nine without animated reads": (d | other) - {"BAKE_ANIMATED_READ"},
              "those nine without makes": (d | other) - {"BAKE_MAKES_MOBJECT"}}
    totals = {name: [0, 0] for name in groups}
    for line in open(data / "admit.jsonl"):
        scene = json.loads(line)
        if scene.get("t") != "admit":
            continue
        key = tuple(scene[z] for z in ("video", "unit", "scene"))
        if key not in m["core_set"]:
            continue
        facts = fired(scene, "default")
        m["fired"] = lambda d, clock: facts
        for name, off in groups.items():
            if m["outcome"](scene, "default", off)[0] == "builds":
                totals[name][0] += int(key in m["kept"])
                totals[name][1] += 1
    print("Default clock, P1 run mirror: distinct scenes [files], not SDK builds")
    for name, (scenes, files) in totals.items():
        print(f"{name}: {scenes} [{files}]")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
