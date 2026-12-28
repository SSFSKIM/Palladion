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
from palladion import expr as X
from palladion.expr.containers import expressions, mapped
from palladion.ir.diagnostics import DiagnosticError
from palladion.client import Client, Roots
from palladion.mobject import plain_reads, using_measure_provider
from palladion.mobject.values import fold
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


def program(seed: int) -> dict:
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
                node["time"] = r.choice([0, 0, .01, .04, .5 / doc["fps"]])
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


# Reads that take a coordinate, a parameter or a share of a length, of axes, a plot, a number line and an arc.
ARGUMENTS = {
    "c2p": lambda v, ax, plot, line, arc: ax.c2p(1, v),
    "p2c": lambda v, ax, plot, line, arc: ax.p2c((v, .5, 0)),
    "polar_to_point": lambda v, ax, plot, line, arc: ax.polar_to_point(v, .3),
    "i2gp": lambda v, ax, plot, line, arc: ax.i2gp(v, plot),
    "slope_of_tangent": lambda v, ax, plot, line, arc: ax.slope_of_tangent(v, plot),
    "get_vertical_line": lambda v, ax, plot, line, arc: ax.get_vertical_line(ax.i2gp(v, plot))._pts,
    "n2p": lambda v, ax, plot, line, arc: line.n2p(v + 1),
    "p2n": lambda v, ax, plot, line, arc: line.p2n((v, 0, 0)),
    "point_from_proportion": lambda v, ax, plot, line, arc: arc.point_from_proportion(v / 2)}
# Those that give a point of the plane, the line or the arc: which, and the point where it was made, for what is
# passed, the plot's factor and the ends of the axes' range.
FOLLOWED = {
    "c2p": ("plane", lambda v, k, lo, hi: (_across(1, lo, hi), v / 4 - .5)),
    "i2gp": ("plane", lambda v, k, lo, hi: (_across(v, lo, hi), k * v * v / 16 - .5)),
    "n2p": ("line", lambda v, k, lo, hi: (_across(v + 1, lo, hi), 0)),
    "point_from_proportion": ("arc", lambda v, k, lo, hi: (np.cos(min(v, 2)) / 2, np.sin(min(v, 2)) / 2))}
RANGES = (0, 4), (1, 3), (-1, 7)


def _across(v, lo, hi):
    return 2 * (v - lo) / (hi - lo) - 1


def _arguments(x, own, objects, at=1.5) -> list:
    """The reads that do not follow the tracker `x` passed to them, or that give another point at `at`
    than the read of that number does while the objects' `own` trackers stay where the plays left them
    (`{node: value}`)."""
    now = {x.node: at, **own}

    def held(e):
        if e.op != X.Op.Read or getattr(e.owner, "node", None) is None:
            return None
        if e.owner.node in now:
            return now[e.owner.node]
        base = e.owner.node.base("value")  # what the range works out from its own tracker
        return X.replace_leaves((base[e.owner.component],), held)[0]

    wrong = []
    for name, read in ARGUMENTS.items():
        got, want = read(x.value, *objects), read(at, *objects)
        follows = expressions([got, want], [])  # a slope of a curve that bends is no number, whatever it is read at
        passed = any(e.op == X.Op.Read and e.owner.node is x.node for f in expressions(got, []) for e in X.leaves(f))
        there = dict(zip(map(id, follows), map(fold, X.replace_leaves(follows, held)), strict=True))
        got, want = mapped(got, there), np.asarray(mapped(want, there), dtype=float)
        if not passed or expressions(got, []) or not np.allclose(np.asarray(got, dtype=float), want, atol=1e-9):
            wrong.append((name, got, want))
    return wrong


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
    x = P.ValueTracker(.25)  # what the reads below are given, and the dots made of them
    # What the axes, the plot and the line follow, changed by the plays below as they are moved.
    # Axes whose range moves are not scaled: where their ticks go is not known to Python then, and the read refused.
    place = random.Random(doc["seed"])
    zooms = place.random() < .6
    k, view, held = P.ValueTracker(1.), P.LiveRange(*RANGES), {"x": .25, "k": 1., "stop": 0}
    ax = P.Axes(x_range=view if zooms else RANGES[0], y_range=(0, 4), x_length=2, y_length=1)
    plot, line = ax.plot(lambda v: k.value * v * v / 4, x_range=(0, 4)), P.NumberLine(x_range=view if zooms else RANGES[0], length=2)
    plane, arc = P.VGroup(ax, plot).shift(3 * P.DOWN), P.Arc(radius=.5, angle=2)
    s.add(x, k, plane, line, arc)
    dots = []
    # Where each stands: (scale, shift) from where it was made. A dot made of a read stands there from then on.
    parts, stands = {"plane": plane, "line": line, "arc": arc}, {"plane": (1., 3. * P.DOWN), "line": (1., P.ORIGIN), "arc": (1., P.ORIGIN)}

    def moves():
        """The plays' own changes of these: each moved or scaled, alone or in a group with the dots made of
        it, while what they follow changes too."""
        out = []
        for name, mob in parts.items():
            mine = [d for d in dots if d[2] == name and place.random() < .5]
            by, scale = place.choice([.5, -.25]) * P.RIGHT, None if zooms else place.choice([None, .8])
            whole = (P.VGroup(mob, *(d[0] for d in mine)) if mine else mob).animate(run_time=.1)
            out.append(whole.shift(by) if scale is None else whole.scale(scale, about_point=P.ORIGIN))
            for at in (stands, *(d[3] for d in mine)):
                was, there = at[name]
                at[name] = (was, there + by) if scale is None else (scale * was, scale * there)
        for name, value in (("x", place.choice([.5, 1., 2., 3.])), ("k", place.choice([.5, 1., 2.])), ("stop", place.randrange(3))):
            if place.random() < .5 and (zooms or name != "stop"):
                held[name] = value
                out.append(view.to(value, run_time=.1) if name == "stop" else
                           (x if name == "x" else k).animate(run_time=.1).set_value(value))
        return out

    def drawn(name, stand):
        """Where the dot of the read `name` is, now that the plays so far are over."""
        part, point = FOLLOWED[name]
        scale, by = stand[part]
        return scale * np.array([*point(held["x"], held["k"], *RANGES[held["stop"]]), 0.]) + by
    answers, members = [], []
    try:
        for i, items in enumerate(doc["plays"]):
            made = []
            encoded = json.dumps(items)
            voice = s.narrate(f"voice{i}", " ".join(WORDS), **VOICE) if '"at": "cue"' in encoded or '"until":' in encoded else None
            actions = [_make(item, objects, voice, made) for item in items]
            if voice is not None:
                actions.insert(0, voice)
            s.play(*actions, *moves())
            wrong += _arguments(x, {k.node: held["k"], view._progress.node: held["stop"]}, (ax, plot, line, arc))
            new = [(P.Dot(ARGUMENTS[name](x.value, ax, plot, line, arc), key=f"{name}{i}"), name, part, {part: stands[part]})
                   for name, (part, _) in FOLLOWED.items()]
            dots += new
            observed = _reads(objects)
            replaced = {x["subject"] for play in doc["plays"][:i + 1] for x in _items(play) if x.get("what") == "replace"}
            if doc["group"] == "flex" and not replaced:  # a layout's box is its slots', not its items'
                observed = {name: got for name, got in observed.items() if name[0] not in GROUPS}
            follow = dict((x["subject"], x["new"]) for play in doc["plays"][:i + 1] for x in _items(play)
                          if x.get("what") == "replace")
            now = {}  # the name of what went -> what stands for it; two in one play need not follow one another
            if any(sum(x.get("what") == "replace" for x in _items(play)) > 1 for play in doc["plays"][:i + 1]):
                observed = {name: got for name, got in observed.items() if name[0] not in follow and name[0] not in GROUPS}
            for name in follow:
                now[name] = follow[name]
                while now[name] in follow:
                    now[name] = follow[now[name]]
            # what took a place and then left the screen gives the name back, which is not followed here
            faded = {x["subject"] for play in doc["plays"][:i + 1] for x in _items(play) if x.get("what") == "fade"}
            faded |= {now.get(name, name) for name in (now if faded & {*GROUPS} else faded)}
            observed = {name: got for name, got in observed.items() if name[0] not in now or now[name[0]] not in faded}
            members.append((now.get("a", "a"), "b", now))
            answers.append(observed)
            s.play(P.Add(*(d[0] for d in new)), P.Wait(1 / doc["fps"]))
        s.play(*moves())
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
    for dot, name, _, stand in dots:
        counts["followed"] += 1
        points, want = ev.points(dot.key, -1), drawn(name, stand)
        if not np.allclose((points.min(0) + points.max(0)) / 2, want, atol=1e-6):
            wrong.append((dot.key, points.tolist(), want.tolist()))
    for i, (cut, answer) in enumerate(zip(cuts[:len(answers)], answers, strict=True)):
        frame = int(solved[cut]["end"])
        for (key, read), got in answer.items():
            if key not in GROUPS and members[i][2].get(key, key) not in ev.ids:  # a target no play brought in
                continue
            if got is None:
                counts["refused"] += 1
                continue
            counts["answered"] += 1
            want = np.asarray(_package_value(ev, members[i][2].get(key, key), read, frame, members[i][:2]), dtype=float).reshape(-1)
            got = np.asarray(got, dtype=float).reshape(-1)
            if got.shape != want.shape or not np.allclose(got, want, atol=2e-7):
                wrong.append((i, key, read, got.tolist(), want.tolist(), frame))
    counts["built"] += 1
    return counts, wrong, None


def search(start, count, exe):
    """The outcomes of the programs of `count` seeds from `start`, and those with a wrong read."""
    counts, failures = Counter(), []
    with (tempfile.TemporaryDirectory(prefix="pld-read-programs-") as tmp,
          Client(roots=Roots.for_project(Path(tmp))) as client, using_measure_provider(DaemonMeasure(client.connect))):
        for seed in range(start, start + count):
            doc = program(seed)
            try:
                seen, wrong, error = _run(doc, exe, tmp, Path(tmp) / "blobs")
            except Exception as e:
                seen, wrong = Counter(unexpected=1), [(type(e).__name__, str(e), traceback.format_exc()[-300:])]
            counts.update(seen)
            if wrong:
                failures.append((doc, wrong))
    return counts, failures


def _reduce(doc, exe, tmp):
    """Remove plays and tree members while the same read of the same object stays wrong."""
    current = json.loads(json.dumps(doc))
    first = run(doc, exe, tmp, Path(tmp) / "blobs")[1][0][1:3]

    def fails(candidate):
        try:
            return any(w[1:3] == first for w in run(candidate, exe, tmp, Path(tmp) / "blobs")[1])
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
    args = parser.parse_args()
    import os

    exe = os.environ["PALLADION_PLD_IR"]
    if args.reduce is not None:
        with tempfile.TemporaryDirectory(prefix="pld-read-programs-") as tmp:
            doc = _reduce(program(args.reduce), exe, tmp)
            print(describe(doc))
            print(run(doc, exe, tmp, Path(tmp) / "blobs")[1])
        raise SystemExit
    chunk = max(1, min(50, args.count // args.jobs))
    work = [(seed, min(chunk, args.seed + args.count - seed), exe)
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
