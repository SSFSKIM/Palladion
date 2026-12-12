"""The census record (C3 AD17 stage A, ratchet independence (b)): `census.json` from the
corpus census (`corpus.py`'s JSON), the plugin's counts (`counts.jsonl`), the engine reading
(`read.py`'s JSON) and the pinned-Manim runs (`manim_hand.py`'s output).

A boundary of a suite scene is classed by source (the tests that compile the recorded cases,
whose census is `corpus.py`'s; the hand-written tests; the native-shaped scenes) and by
how the model's verdict there relates to what each arm's package draws:
- `verdict differs from today's`: the model's arm draws the verdict, today's draws otherwise;
- `verdict as today's`: the verdict is what today's code draws, the arm's package or the
  reading (a play's end and the next one's start share a frame) is not;
- `neither`: the arm's package draws neither the verdict nor today's;
- `unnamed`: a drawn node the reading has no key for (a morph, a part, an unkeyed shape).
The generated natives' boundaries are not classed: their comparison side was the model's
own run in authored order, not pinned Manim (a native whose branches overlap in time has no
Manim form), so no figure of theirs is a comparison with Manim; their stops are counted. A
hand-written `verdict differs` boundary is classed further by its play: a group's or a new
VGroup's entry of its own (`entry`, Manim runs H1, H2), a replacement's clean-up (`clean-up`,
H3), or carried from an earlier boundary of the scene (a Wait).
Usage: summary.py CORPUS.json COUNTS.jsonl READ.json MANIM.txt OUT.json"""
import collections
import json
import sys
from pathlib import Path

CORPUS_TESTS = {"test_owners.py", "test_listpresence.py", "test_listdiff.py", "test_base_outcomes.py"}
GROUPS = ("AnimationGroup", "LaggedStart", "Succession", "SpringTo", "Indicate", "Blink", "DimGroup")
CLEANUPS = ("ReplacementTransform", "FadeTransform", "TransformMatchingShapes", "TransformFromCopy")


CAUSES = [  # a stop's cause, by the start of `listpresence`'s wording (the first that matches)
    ("two edits with no proven order", "order not proven"),
    ("on one frame the model takes a begin before an end", "one frame: a set-up before a clean-up"),
    ("the model stops: ", "the model stops (Manim raises, or a play it does not port)"),
    ("the timeline's plays run", "frame-loop limit"),
    ("an owner whose members the author edited", "an owner's members edited where Manim kept them"),
    ("a Succession holds a Succession", "a Succession holding a Succession"),
]


def cause(stop) -> str:
    if stop is None:
        return "decided"
    for start, name in CAUSES:
        if stop.startswith(start):
            return name
    if "is not a class the model plays" in stop:
        return "not on the table: " + stop.split(" is not a class")[0]
    if "is played here as the model's" in stop:
        return "on the table, played as another model class: " + stop.split(" is played here")[0]
    for part in ("is a class written outside the SDK", "replaces its source where Manim's keeps it", "declares its own", "makes a layout call", "poses a member", "has presence of its own",
                 "is not an animation", "introduces what is not its subject", "takes off other than",
                 "declares "):
        if part in stop:
            return "unported: " + part
    return "other: " + stop[:60]


def source(test: str) -> str:
    if "test_native[" in test:
        return "natives"
    return "corpus tests" if test.split("::")[0].split("/")[-1] in CORPUS_TESTS else "hand-written"


def relation(d: dict) -> str:
    v, t, m = d["model_drawn"], d["tree"], d["model"]

    def keyed(xs):
        return all(isinstance(x, str) and "#" not in x and ".morph" not in x and ".target" not in x for x in xs)

    if None in v or not keyed(t) or not keyed(m):
        return "unnamed"
    return "verdict as today's" if v == t else "verdict differs from today's" if v == m else "neither"


def why_neither(d: dict, row: dict) -> str:
    """What a `neither` boundary is, as the reading shows it, else `unexplained`:
    - a frame the next step shares: the latest step on the frame (the highest in the
      model's order) is another, whose verdict the arm draws on the frame and on the next;
    - the verdict naming a node that draws nothing (the camera), the arm drawing the rest;
    - the verdict in list order where the scene's authored z_index sorts the draw: sorted
      stably by the authored z_index, the verdict is what the arm draws."""
    v = [x for x in d["model_drawn"] if x != "camera"]
    if v != d["model_drawn"] and v == d["model"]:
        return "the verdict names a node that draws nothing"
    on = [s for s in row.get("steps", []) if s["frame"] == d["frame"]]
    latest = max(on, key=lambda s: s["step"]) if on else None
    if latest is not None and latest["step"] != d["step"] and latest["drawn"] == d["model"] and \
            d.get("model_next") == latest["drawn"]:
        return "a frame the next step shares, drawn as that step's verdict there and after"
    z = row.get("authored_z", {})
    if None not in v and v != d["model"] and all(x in z for x in v) and len(set(z[x] for x in v)) > 1 and \
            sorted(v, key=lambda x: z[x]) == d["model"]:
        return "the verdict in list order, the draw sorted by authored z_index"
    return "unexplained"


def main(corpus, counts, read, manim, out):
    corpus = json.loads(Path(corpus).read_text())
    counts = [json.loads(x) for x in Path(counts).read_text().splitlines()]
    read = json.loads(Path(read).read_text())
    suite = [c for c in counts if "test_native[" not in c["test"]]
    natives = [c for c in counts if "test_native[" in c["test"]]

    def stops(cs):
        return dict(collections.Counter(cause(c.get("stop")) for c in cs).most_common())

    def shapes(cs):
        return dict(collections.Counter("+".join(c.get("native") or []) or "none" for c in cs).most_common())

    real_native = [c for c in suite if c.get("native") and "test_listpresence.py" not in c["test"]]

    neither = collections.Counter()  # `neither` boundaries by what the reading shows of them
    unexplained: list = []
    bounds = collections.Counter()
    scenes = collections.defaultdict(set)
    hand = collections.Counter()
    hand_tests = collections.defaultdict(set)
    for h, r in read.items():
        src = source(r["test"])
        if src == "natives":
            continue
        if "build" in r:
            bounds[(src, "not built")] += 1
            continue
        for d in r["diffs"]:
            rel = relation(d)
            bounds[(src, f"{d['kind']}: {rel}")] += 1
            scenes[(src, f"{d['kind']}: {rel}")].add(h)
            if rel == "neither":
                why = why_neither(d, r)
                neither[f"{src} | {why}"] += 1
                if why == "unexplained":
                    unexplained.append({"test": r["test"], "frame": d["frame"], "step": d["step"],
                                        "verdict": d["model_drawn"], "arm": d["model"], "today": d["tree"]})
            if src == "hand-written" and rel == "verdict differs from today's":
                cls = ("clean-up" if any(c in d["classes"] for c in CLEANUPS) else
                       "entry" if any(c in x for c in GROUPS for x in d["classes"]) else "carried")
                hand[cls] += 1
                hand_tests[cls].add(r["test"].split("::")[-1][:90])
    rec = {
        "corpus": corpus,
        "suite": {"compiles": len(suite), "native_shapes": shapes(suite), "stops": stops(suite)},
        "suite_native_shaped": {"compiles": len(real_native), "stops": stops(real_native),
                                "note": "narration, anchors or cues; the tests written for the stops left out"},
        "supported_examples": stops([c for c in suite if "test_supported_bytes" in c["test"]]),
        "natives": {"compiles": len(natives), "stops": stops(natives)},
        "engine_reading": {
            "pairs": len(read), "not_built": sum(1 for r in read.values() if "build" in r),
            "boundaries": {f"{s} | {k}": [v, len(scenes[(s, k)])] for (s, k), v in sorted(bounds.items())},
            "neither_by_reading": dict(neither.most_common()),
            "neither_unexplained": unexplained,
            "hand_written_verdict_differs": {k: {"boundaries": v, "tests": sorted(hand_tests[k])}
                                             for k, v in hand.most_common()},
        },
        "manim_runs": [x for x in Path(manim).read_text().splitlines() if x.strip()],
    }
    Path(out).write_text(json.dumps(rec, indent=1) + "\n")


if __name__ == "__main__":
    main(*sys.argv[1:6])
