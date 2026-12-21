"""Compare reads at named play cuts with pld-ir, not another Python replay.

Run as a file (including against a different SDK selected via PYTHONPATH):
  python3 python/palladion/timeline/tests/pose_matrix.py --out poses.json
  ... --baseline main.json --fast  # fixed gate slice
  ... --only dot/shift/position    # show the script

One script = one package containing many read cells. A script can have both
wrong and refused reads. Never interpret a refusal as an answer or count a
failed package as a match. Results are keyed by program/cut/observation.
"""

from __future__ import annotations

import argparse
import contextlib
import io
import json
import os
import subprocess
import tempfile
import time
from collections import Counter
from dataclasses import asdict
from pathlib import Path

import numpy as np

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.ir import container
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads, using_measure_provider

if __package__:
    from .pose_cases import GROUPS, SMOKE, TYPES, cases
else:
    from pose_cases import GROUPS, SMOKE, TYPES, cases

READS = ("get_center()", "get_x()", "get_y()", "width", "height")
PATH = ("get_start()", "get_end()", "points")
PAINT = ("get_fill_color()", "get_fill_opacity()", "get_stroke_color()",
         "get_stroke_opacity()", "get_stroke_width()", "z_index")
REFUSALS = (DiagnosticError, NotImplementedError, ValueError, TypeError)
STATES = ("match", "mismatch", "refused", "build_refused")


def diagnostic(error):
    return dict(code=getattr(error, "code", type(error).__name__), reason=str(error)[:450])


def short(array):
    return array.tolist() if array.size < 10 else dict(shape=list(array.shape), start=array.flat[:6].tolist())


def compare(got, want):
    a, b = np.asarray(got), np.asarray(want)
    if a.shape == b.shape and np.allclose(a, b, rtol=1e-9, atol=1e-8):
        return dict(status="match")
    diff = dict(status="mismatch", got=short(a), package=short(b))
    if a.shape == b.shape and a.size:
        i = int(np.argmax(abs(a - b)))
        diff.update(offset=i, actual=float(a.flat[i]), expected=float(b.flat[i]))
    return diff


def key_handles(handles, prefix):
    keys = []
    for i, h in enumerate(handles):
        h.node.key = f"{prefix}{i}"
        keys.append(h.node.key)
    return keys


def snapshot(ev, keys, frame):
    """Placement reduces anchors for centres, all control points for extents.
    Paint and endpoints belong to a concrete drawing, not to a selection.
    """
    paths = [ev.points(k, frame) for k in keys]
    pts = np.concatenate(paths)
    q = pts.reshape(-1, 4, 3)[:, (0, -1), :].reshape(-1, 3)
    center = (q.max(0) + q.min(0)) / 2
    size = np.ptp(pts, axis=0)
    style = ev.style(keys[0], frame)
    z = ev.prop(keys[0], "z_index", frame)[0]
    return dict(zip(READS + PATH + PAINT,
                    (center, *center[:2], *size[:2], paths[0][0], paths[0][-1], paths[0],
                     style[:3], style[3], style[4:7], style[7], style[8], z), strict=True))


def fingerprint(ev, keys, frame):
    return np.concatenate([np.r_[ev.points(k, frame).ravel(), ev.style(k, frame), ev.prop(k, "z_index", frame)]
                           for k in keys])


def observe(value, added, cut):
    """Preserve numeric answers now. Materialize symbolic answers as translations
    so pld-ir also evaluates the author's actual expression at this cut.
    """
    a = np.array(value, dtype=object)
    slots = []
    if any(isinstance(v, P.expr.Expr) for v in a.flat):
        for i in range(0, a.size, 3):
            key = f"probe{cut}{len(added)}"
            m = P.Dot(key=key)
            m.node.translation = tuple(a.flat[i:i + 3]) + (0.,) * max(0, i + 3 - a.size)
            slots.append(key)
            added.append(m)

    def read(ev, frame):
        if not slots:
            return np.asarray(a, dtype=float)
        return np.concatenate([ev.prop(k, "translation", frame) for k in slots])[:a.size].reshape(a.shape)

    return read


def evaluated(exe, s, tmp, typeset):
    if not typeset:
        return Evaluated(exe, s, tmp)
    # Bare pld-ir cannot bind glyphs. Build only (no rendering) in the
    # run's private daemon and use the same Evaluated accessors.
    from palladion import runner

    err = io.StringIO()
    with contextlib.redirect_stderr(err):
        status = runner.run(s, ["--build", "--out", str(tmp)], script=tmp / "pose.py")
    if status != runner.EXIT_OK:
        raise ValueError(err.getvalue())
    ev = Evaluated.__new__(Evaluated)
    ev.package = tmp / "pose.pldn"
    dump = json.loads(subprocess.check_output([exe, "dump", ev.package]))
    ev.nodes = dump["composition"]["nodes"]
    ev.ids = {n["key"]: str(n["id"]) for n in ev.nodes if "key" in n}
    ev.resources = {h.hex(): data for h, data in container.read(ev.package.read_bytes()).resources}
    intervals = dump["composition"]["timing"]["intervals"]
    ev.spans = {i.get("label"): (v["start"], v["end"])
                for i, v in zip(intervals, dump["baked"]["solved"], strict=True)}
    ev.frames = [json.loads(line)["nodes"] for line in subprocess.check_output(
        [exe, "evaluate", ev.package]).splitlines()]
    return ev


def script(case, exe, tmp):
    setup, plays = case.program()
    group = case.carrier in GROUPS
    glyph = case.carrier in TYPES
    cells, pending = {}, []
    env = {}
    lines = list(setup)
    plain_reads.HOOK[0] = None
    try:
        exec("\n".join(setup), env)
        s, a = env["s"], env["a"]
        members = a.family_members_with_points()
        keys = key_handles(members, "original")
        if "target" in env:
            env["target"].node.key = "target"
        try:
            follower = P.Dot(a.live.get_center(), key="follower")
            s.add(follower)
            lines.append("s.add(P.Dot(a.live.get_center(), key='follower'))")
        except REFUSALS as e:
            cells["last/live"] = dict(status="refused", **diagnostic(e))
            follower = None
        added = []
        for i, args in enumerate(plays):
            cut = "last" if i + 1 == len(plays) else f"cut{i+1}"
            line = f"s.play({', '.join(args)})"
            lines.append(line)
            exec(line, env)
            if case.composition == "replace":
                members[0], keys[0] = env["target"], "target"
            if case.verb == "ReplacementTransform":
                keys = ["target"]
            env["leaf"] = members[0]
            reads = READS + (() if glyph or group else PATH) + PAINT
            observed = {}
            for name in reads:
                subject = "leaf" if name in PAINT and (group or glyph) else "a"
                read = f"{subject}.{name}"
                try:
                    observed[name] = observe(eval(read, env), added, cut)
                except REFUSALS as e:
                    cells[f"{cut}/{name}"] = dict(status="refused", **diagnostic(e))
            if cut == "last":
                try:
                    clone = a.copy()
                    copy_keys = key_handles(clone.family_members_with_points(), "copy")
                    added.append(clone)
                    lines.extend(["saved = a.copy()", "s.play(P.Add(saved))"])
                except REFUSALS as e:
                    cells["last/copy"] = dict(status="refused", **diagnostic(e))
                    copy_keys = None
            if added:
                s.play(P.Add(*added))
                added.clear()
            s.play(P.Wait(.5, key=cut))
            lines.append(f"s.play(P.Wait(.5, key='{cut}'))")
            pending.append((cut, keys[:], observed))
        if copy_keys:
            lines.extend(["s.play(t.animate.set_value(.85))", "s.play(P.Wait(.5, key='tracker'))",
                          "s.play(a.animate.shift(P.DOWN))", "s.wait(.5)"])
            exec("\n".join(lines[-4:]), env)
    except REFUSALS as e:
        cells["script"] = dict(status="refused", **diagnostic(e))
        return lines, cells
    try:
        ev = evaluated(exe, s, tmp, glyph or case.carrier == "row")
    except (*REFUSALS, AssertionError) as e:
        cells["package"] = dict(status="build_refused", **diagnostic(e))
        return lines, cells
    if case.verb == "Transform":
        # The source key is now hidden. A held morph is drawn by its own node.
        [ev.ids["held"]] = [str(n["id"]) for n in ev.nodes if "key" not in n
                            and ev.frames[-1][str(n["id"])]["geometry"]["kind"] == "Path"
                            and ev.frames[-1][str(n["id"])]["visible"]]
        pending[-1][1][0] = "held"
    for cut, watched, observed in pending:
        frame = ev.spans[cut][0]
        want = snapshot(ev, watched, frame)
        for name, get in observed.items():
            cells[f"{cut}/{name}"] = compare(get(ev, frame), want[name])
        if follower is not None:
            cells[f"{cut}/live"] = compare(snapshot(ev, ["follower"], frame)["get_center()"], want["get_center()"])
    if copy_keys:
        later = ev.spans["tracker"][0]
        for label, when, expected in (("last", frame, frame), ("tracker", later, later), ("original", -1, later)):
            cells[f"{label}/copy"] = compare(fingerprint(ev, copy_keys, when), fingerprint(ev, watched, expected))
    return lines, cells


def run(programs, exe, tmp, baseline=None):
    start = time.monotonic()
    reports = {}
    before = baseline["scripts"] if baseline else {}
    for case in programs:
        try:
            lines, cells = script(case, exe, tmp)
        finally:
            plain_reads.HOOK[0] = None
        old = before.get(case.name, {}).get("cells", {})
        for key, cell in cells.items():
            if cell["status"] == "refused":
                cell["plausible"] = True
                cell["why"] = "Reading or reusing a posed object to arrange the next beat."
                cell["knowable"] = key != "script"
            if old.get(key, {}).get("status") == "match" and cell["status"] == "refused":
                cell["regression"] = True
        reports[case.name] = dict(axes=asdict(case), script=lines, cells=cells)
    counts = Counter(cell["status"] for r in reports.values() for cell in r["cells"].values())
    counts["regressions"] = sum(bool(c.get("regression")) for r in reports.values() for c in r["cells"].values())
    return dict(seconds=round(time.monotonic() - start, 2), counts=counts, scripts=reports)


def failures(report):
    for name, row in report["scripts"].items():
        for key, cell in row["cells"].items():
            if cell["status"] == "mismatch" or cell.get("regression"):
                yield f"{name}/{key}", cell


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--baseline", type=Path)
    ap.add_argument("--only", default="")
    ap.add_argument("--fast", action="store_true")
    args = ap.parse_args()
    baseline = json.loads(args.baseline.read_text()) if args.baseline else None
    programs = [c for c in dict.fromkeys(SMOKE if args.fast else cases()) if args.only in c.name]
    if not programs:
        ap.error("no scripts selected")
    with tempfile.TemporaryDirectory() as folder, contextlib.ExitStack() as stack:
        root = Path(folder)
        if any(c.carrier in (*TYPES, "row") for c in programs):
            from palladion.client import Client
            from palladion.glyphs.structure import TypesetToolProvider

            os.environ["PALLADION_RUNTIME_DIR"] = str(root / "runtime")
            stack.enter_context(using_measure_provider(TypesetToolProvider()))
            stack.callback(Client().stop, wait=10)
        report = run(programs, os.environ["PALLADION_PLD_IR"], root, baseline)
    args.out.write_text(json.dumps(report, indent=2) + "\n")
    print("scripts", *STATES, "regressions", "seconds")
    print(len(programs), *(report["counts"][k] for k in (*STATES, "regressions")), report["seconds"])
    for key, cell in failures(report):
        print(key, cell)
    if args.only:
        for row in report["scripts"].values():
            print("\n".join(row["script"]))


if __name__ == "__main__":
    main()
