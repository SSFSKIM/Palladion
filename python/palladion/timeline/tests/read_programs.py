"""Small animation programs whose Python reads can be compared with the built package."""

from __future__ import annotations

import argparse
import json
import random
import subprocess
import tempfile
import traceback
import warnings
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

import palladion as P
from palladion.ir.diagnostics import DiagnosticError
from palladion.client import Client, Roots
from palladion.mobject import plain_reads, using_measure_provider
from palladion.runner.measure import DaemonMeasure
from palladion.timeline.tests.pose_matrix import evaluated
from palladion_materializer.blobstore.local import BlobStore

GROUPS = "group", "outer"
VOICE = {"provider": "elevenlabs", "model": "eleven_multilingual_v2", "voice": "v"}  # rehearsed: silence, nothing bought
WORDS = "one two three four five six seven eight nine ten".split()


def _edit(r, subjects, replacements, *, instant=True):
    what = r.choices(["shift", "move", "read", "beside", "scale", "turn", "fill", "stroke", "fade", "replace"],
                     [5, 4, 3, 1, 2, 2, 4, 3, 1, 1 if replacements else 0])[0]
    subject = r.choice(subjects)
    out = {"kind": "edit", "subject": subject, "what": what,
           "time": r.choices([0, .01, .04, .2, .37, .7], [0 if instant is False else 3, 1, 1, 5, 2, 2])[0],
           "hold": r.choices([None, True, False], [8, 2, 1])[0]}
    if what == "shift":
        out["point"] = r.choice([(0, .5, 0), (.5, 0, 0), (-.5, .5, 0)])
    elif what == "move":
        out["point"] = r.choice([(0, 1, 0), (1, 0, 0), (-1, -.5, 0)])
    elif what in ("read", "beside"):
        others = [x for x in subjects if x != subject]
        out["other"] = r.choice(others)
    elif what in ("fill", "stroke"):
        out["value"] = r.choice([.25, .6, 1.])
    elif what == "replace":
        out["subject"], out["new"] = replacements.pop(0)
    return out


def _tree(r, depth, subjects, replacements, *, nested=False):
    if depth and r.random() < .7:
        kind = r.choices(["seq", "par", "lag", "group", "succ"], [6, 3, 2, 1, 1])[0]
        inner = depth - 1
        if kind in ("lag", "group", "succ"):
            children = [_edit(r, subjects, replacements, instant=False) for _ in range(r.randrange(2, 4))]
            if kind != "succ" and r.random() < .15:
                children.insert(r.randrange(len(children) + 1), {"kind": "succ", "items": [
                    _edit(r, subjects, replacements), {"kind": "wait", "time": r.choice([.2, 1.2])}]})
        else:
            children = [_tree(r, inner, subjects, replacements, nested=kind in ("lag", "group", "succ"))
                        for _ in range(r.randrange(2, 4))]
        out = {"kind": kind, "items": children}
        if kind == "lag":
            out["lag"] = r.choice([0, .2, .5, 1, 1.5])
        if kind in ("lag", "group"):
            out["hold"] = r.choices([None, True], [4, 1])[0]
    else:
        out = _edit(r, subjects, replacements)
    if not nested and r.random() < .15:
        out["at"] = r.choice(["cue", "previous", "previous-late"])
        out["word"], out["offset"] = r.choice(WORDS[:7]), r.choice([0, .1, .2])
        out["late"] = r.choice([0, 0, .2, 2])
    if not nested and r.random() < .02:
        out["until"], out["until_offset"] = r.choice(WORDS[2:]), r.choice([0, .1])
    return out


def program(seed: int, *, every_instant=False) -> dict:
    """`every_instant`: also the instant edits the build misplaces today, so that they are found
    again once it does not: a scale or a turn, and a placement of a live item of a layout."""
    r = random.Random(seed)
    group = r.choice([None, "group", "flex"])
    outer = group is not None and r.random() < .3
    subjects = ["a", "b"] + (["group"] if group else []) + (["outer"] if outer else [])
    doc = {"seed": seed, "outer": outer, "fps": r.choice([10, 24, 30]), "live": r.choices([None, "a", "b"], [3, 1, 1])[0],
           "group": group, "plays": []}
    replacements = [("a", "new1"), ("new1", "new2")]
    for _ in range(r.randrange(1, 4)):
        doc["plays"].append([_tree(r, r.choice([0, 1, 1, 2]), subjects, replacements) for _ in range(r.choice([1, 1, 2]))])
        # A replacement target is an explicit subject of a later play.
        if r.random() < .2 and replacements:
            source, target = replacements.pop(0)
            doc["plays"].append([{"kind": "edit", "subject": source, "new": target, "what": "replace",
                                  "time": r.choice([0, .3]), "hold": None}])
            subjects = [target if x == source else x for x in subjects]
    for play in doc["plays"]:
        quick = r.random() < .2  # edits that meet on one frame
        for node in _items(play):
            if quick and node.get("time"):
                node["time"] = r.choice([0, 0, .01, .04])
            if not every_instant and (node.get("what") in ("scale", "turn") or (
                    group == "flex" and node.get("what") in ("move", "read", "beside") and node["subject"] == doc["live"])):
                node["time"] = max(node["time"], .2)
    return doc


def _make(node, objects, voice, made, own=True):
    if node["kind"] in ("seq", "par", "lag", "group", "succ"):
        children = [_make(x, objects, voice, made, own and node["kind"] in ("seq", "par")) for x in node["items"]]
        if node["kind"] == "seq":
            item = P.Sequential(*children)
        elif node["kind"] == "par":
            item = P.Parallel(*children)
        elif node["kind"] == "succ":
            item = P.Succession(*children)
        else:
            cls = P.LaggedStart if node["kind"] == "lag" else P.AnimationGroup
            args = {"lag_ratio": node["lag"]} if node["kind"] == "lag" else {}
            if node.get("hold") is not None:
                args["suspend_mobject_updating"] = node["hold"]
            item = cls(*children, **args)
    elif node["kind"] == "wait":
        item = P.Wait(node["time"])
    else:
        x, what = objects[node["subject"]], node["what"]
        args = {"run_time": node["time"]}
        if node.get("hold") is not None:
            args["suspend_mobject_updating"] = node["hold"]
        if what == "fade":
            item = P.FadeOut(x, run_time=args["run_time"])
        elif what == "replace":
            item = P.ReplacementTransform(x, objects[node["new"]], **args)
        else:
            builder = x.animate(**args)
            if what == "shift":
                item = builder.shift(node["point"])
            elif what == "move":
                item = builder.move_to(node["point"])
            elif what == "read":
                item = builder.move_to(objects[node["other"]])
            elif what == "beside":
                item = builder.next_to(objects[node["other"]], P.UP)
            elif what == "scale":
                item = builder.scale(1.2)
            elif what == "turn":
                item = builder.rotate(.3)
            elif what == "fill":
                item = builder.set_fill(P.RED, opacity=node["value"])
            elif what == "stroke":
                item = builder.set_stroke(P.BLUE, width=3, opacity=node["value"])
            else:
                raise AssertionError(what)
    at = node.get("at")
    if at == "cue":
        item.at(voice.cue(node["word"]) + node["offset"], late=node.get("late", 0))
    elif at and made:
        item.at(made[-1].end + (.1 if at == "previous-late" else 0))
    if node.get("until"):
        item.until(voice.cue(node["until"]) + node["until_offset"])
    if own:  # a member of an animation group has no times to start from
        made.append(item)
    return item


def describe(doc) -> str:
    """The program on a line, close to what an author writes."""
    def said(node):
        kind, more = node["kind"], ""
        for name in ("lag", "hold", "until"):
            if node.get(name) is not None:
                more += f" {name}={node[name]}"
        if node.get("until"):
            more += f"+{node['until_offset']}"
        if node.get("at") == "cue":
            more += f" at={node['word']}+{node['offset']} late={node['late']}"
        elif node.get("at"):
            more += f" at={node['at']}"
        if "items" in node:
            return f"{kind}({', '.join(map(said, node['items']))}{more})"
        what = {x: node[x] for x in ("point", "other", "value", "new") if x in node}
        return f"{node.get('subject', '')}.{node.get('what', kind)}[{node['time']}]{''.join(map(str, what.values()))}{more}"

    head = f"seed {doc['seed']} fps {doc['fps']} live {doc['live']} {doc['group']}{' in a group' if doc['outer'] else ''}: "
    return head + " ; ".join(", ".join(map(said, play)) for play in doc["plays"])


def _items(items):
    for item in items:
        yield item
        yield from _items(item.get("items", ()))


def _number(value):
    return tuple(map(float, np.asarray(value).reshape(-1)))


def _reads(objects):
    out = {}
    for name, x in objects.items():
        for read in ("get_center", "corner", "width", "get_fill_opacity", "get_fill_color",
                     "get_stroke_opacity", "get_stroke_color", "get_stroke_width"):
            if name in GROUPS and read not in ("get_center", "corner", "width"):
                continue
            key = name, read
            try:
                value = x.get_corner(P.UR) if read == "corner" else x.width if read == "width" else getattr(x, read)()
                out[key] = _number(value)
            except DiagnosticError as e:
                if e.code != "PLAY_READ_UNKNOWN":
                    raise
                out[key] = None
    return out


def _package_value(ev, key, read, frame, members):
    if read in ("get_center", "corner", "width"):
        if key in GROUPS:
            points = np.vstack([ev.points(x, frame) for x in members])
        else:
            points = ev.points(key, frame)
        lo, hi = points.min(0), points.max(0)
        return {"get_center": (lo + hi) / 2, "corner": (hi[0], hi[1], 0), "width": hi[0] - lo[0]}[read]
    field = read.removeprefix("get_")
    value = ev.prop(key, field, frame)
    return np.asarray(value) / P.mobject.STROKE_WIDTH_UNIT if field == "stroke_width" else value


def run(doc, exe, tmp, blobs):
    with Client(roots=Roots.for_project(Path(tmp))) as client, using_measure_provider(DaemonMeasure(client.connect)):
        return _run(doc, exe, tmp, blobs)


def _run(doc, exe, tmp, blobs):
    """Return outcome counts and exact differences for one program."""
    plain_reads.HOOK[0] = None
    counts, wrong = Counter(), []
    s = P.Scene(fps=doc["fps"])
    (Path(tmp) / ".git").mkdir(exist_ok=True)  # a narrated layout is built by a run, which wants a project
    (Path(tmp) / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "reads"}))
    s.rehearse, s.blob_store, s.lock_dir = True, BlobStore(blobs), Path(tmp) / "pose.lock"
    tracker = P.ValueTracker(.25)
    a = P.Rectangle(width=.6, height=.3, key="a").move_to((tracker.value if doc["live"] == "a" else -.7, 0, 0))
    b = P.Rectangle(width=.4, height=.5, key="b").move_to((tracker.value if doc["live"] == "b" else .7, 0, 0))
    new1 = P.Rectangle(width=.7, height=.4, key="new1").move_to((-.4, .2, 0))
    new2 = P.Rectangle(width=.5, height=.6, key="new2").move_to((.2, .3, 0))
    objects = {"a": a, "b": b}
    if doc["group"]:
        objects["group"] = P.Flex(a, b, gap=.4) if doc["group"] == "flex" else P.VGroup(a, b)
        if doc["outer"]:
            objects["outer"] = P.Group(objects["group"])
        s.add(objects["outer" if doc["outer"] else "group"], tracker)
    else:
        s.add(a, b, tracker)
    objects.update(new1=new1, new2=new2)
    answers, members = [], []
    try:
        for i, items in enumerate(doc["plays"]):
            made = []
            encoded = json.dumps(items)
            voice = s.narrate(f"voice{i}", " ".join(WORDS), **VOICE) if '"at": "cue"' in encoded or '"until":' in encoded else None
            actions = [_make(item, objects, voice, made) for item in items]
            if voice is not None:
                actions.insert(0, voice)
            s.play(*actions)
            observed = _reads(objects)
            replaced = {x["subject"] for play in doc["plays"][:i + 1] for x in _items(play) if x.get("what") == "replace"}
            for name in [name for name in observed if name[0] in replaced]:
                observed[name] = False
            if doc["group"] == "flex" and not replaced:  # a layout's box is its slots', not its items'
                observed = {name: got for name, got in observed.items() if name[0] not in GROUPS}
            follow = dict((x["subject"], x["new"]) for play in doc["plays"][:i + 1] for x in _items(play)
                          if x.get("what") == "replace")
            occupant = "a"
            while occupant in follow:
                occupant = follow[occupant]
            members.append((occupant, "b"))
            answers.append(observed)
            s.wait(1 / doc["fps"])
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            ev = evaluated(exe, s, Path(tmp), doc["group"] == "flex")
    except (DiagnosticError, NotImplementedError, ValueError) as e:
        counts["package refused"] += 1
        counts[getattr(e, "code", type(e).__name__)] += 1
        return counts, wrong, str(e)
    except AssertionError as e:
        counts["package refused"] += 1
        return counts, wrong, str(e)
    finally:
        plain_reads.HOOK[0] = None
    package = json.loads(subprocess.run([exe, "dump", str(ev.package)], capture_output=True, text=True, check=True).stdout)
    intervals = package["composition"]["timing"]["intervals"]
    root = package["composition"]["timing"]["root"]
    cuts = [i for i in intervals[root]["children"] if intervals[i]["label"] != "hold"][::2]
    solved = package["baked"]["solved"]
    for i, (cut, answer) in enumerate(zip(cuts, answers, strict=True)):
        frame = int(solved[cut]["end"])
        for (key, read), got in answer.items():
            if key not in GROUPS and key not in ev.ids:  # a target no play brought in
                continue
            if got is False:
                continue  # a source now worn by its target, or a changed collection
            if got is None:
                counts["refused"] += 1
                continue
            counts["answered"] += 1
            want = np.asarray(_package_value(ev, key, read, frame, members[i]), dtype=float).reshape(-1)
            got = np.asarray(got, dtype=float).reshape(-1)
            if got.shape != want.shape or not np.allclose(got, want, atol=2e-7):
                wrong.append((i, key, read, got.tolist(), want.tolist(), frame))
    counts["built"] += 1
    return counts, wrong, None


def search(start, count, exe, every_instant=False):
    """The outcomes of the programs of `count` seeds from `start`, and those with a wrong read."""
    counts, failures = Counter(), []
    with (tempfile.TemporaryDirectory(prefix="pld-read-programs-") as tmp,
          Client(roots=Roots.for_project(Path(tmp))) as client, using_measure_provider(DaemonMeasure(client.connect))):
        for seed in range(start, start + count):
            doc = program(seed, every_instant=every_instant)
            try:
                seen, wrong, error = _run(doc, exe, tmp, Path(tmp) / "blobs")
            except Exception as e:
                seen, wrong = Counter(unexpected=1), [(type(e).__name__, str(e), traceback.format_exc()[-300:])]
            counts.update(seen)
            if wrong:
                failures.append((doc, wrong))
    return counts, failures


def _reduce(doc, exe, tmp):
    """Remove plays and tree members while the same class of disagreement remains."""
    current = json.loads(json.dumps(doc))

    def fails(candidate):
        try:
            return bool(run(candidate, exe, tmp, Path(tmp) / "blobs")[1])
        except Exception:  # a removed member can make a group invalid
            return False

    changed = True
    while changed:
        changed = False
        candidates = []
        for i, play in enumerate(current["plays"]):
            if len(current["plays"]) > 1:
                x = json.loads(json.dumps(current))
                del x["plays"][i]
                candidates.append(x)
            stack = [(play, ())]
            while stack:
                items, path = stack.pop()
                for j, item in enumerate(items):
                    if len(items) > 1:
                        x = json.loads(json.dumps(current))
                        target = x["plays"][i]
                        for k in path:
                            target = target[k]["items"]
                        del target[j]
                        candidates.append(x)
                    if "items" in item:
                        stack.append((item["items"], (*path, j)))
        for candidate in candidates:
            if fails(candidate):
                current = candidate
                changed = True
                break
    return current


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--count", type=int, default=10000)
    parser.add_argument("--seed", type=int, default=0)
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--reduce", type=int)
    parser.add_argument("--show", type=int, default=20)
    parser.add_argument("--every-instant", action="store_true", help=program.__doc__)
    args = parser.parse_args()
    import os

    exe = os.environ["PALLADION_PLD_IR"]
    if args.reduce is not None:
        with tempfile.TemporaryDirectory(prefix="pld-read-programs-") as tmp:
            doc = _reduce(program(args.reduce, every_instant=args.every_instant), exe, tmp)
            print(describe(doc))
            print(run(doc, exe, tmp, Path(tmp) / "blobs")[1])
        raise SystemExit
    chunk = max(1, min(50, args.count // args.jobs))
    work = [(seed, min(chunk, args.seed + args.count - seed), exe, args.every_instant)
            for seed in range(args.seed, args.seed + args.count, chunk)]
    counts, failures = Counter(), []
    with ProcessPoolExecutor(max_workers=args.jobs) as pool:
        for seen, wrong in pool.map(search, *zip(*work, strict=True)):
            counts.update(seen)
            failures += wrong
    print(dict(counts), "bad", len(failures))
    for doc, wrong in failures[:args.show]:
        print(describe(doc), *wrong[:3], sep="\n    ")
    raise SystemExit(bool(failures))
