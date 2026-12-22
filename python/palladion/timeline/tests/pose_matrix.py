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


def fingerprint(ev, keys, frame, *, visible=None):
    return np.concatenate([np.r_[ev.points(k, frame).ravel(), ev.style(k, frame), ev.prop(k, "z_index", frame),
                                 ev.visible(k, frame) if visible is None else visible] for k in keys])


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

    return read, bool(slots)


def evaluated(exe, s, tmp, typeset):
    if not typeset:
        return Evaluated(exe, s, tmp)
    # Bare pld-ir cannot bind glyphs. Build only (no rendering) in the
    # run's private daemon and use the same Evaluated accessors.
    from palladion import runner

    err = io.StringIO()
    with contextlib.redirect_stderr(err):
        status = runner.run(s, ["--build", *(["--rehearse"] if s.rehearse else []), "--out", str(tmp)], script=tmp / "pose.py")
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


def tree_script(setup, plays):
    items = []
    for i, args in enumerate(plays):
        cut = "last" if i == len(plays) - 1 else f"cut{i + 1}"
        items.append(args[0] if len(args) == 1 else f"P.Parallel({', '.join(args)})")
        items.append(f"P.Wait(.5, key='{cut}')")
    return [*setup, f"s.timeline = P.Sequential({', '.join(items)})"]


def tree_checks(case, pending, ev, exe, tmp):
    """An independently authored explicit tree; plain tree reads are of the base,
    so compare the two packages, not Python after assigning s.timeline.
    """
    lines = tree_script(*case.program())
    env = {}
    plain_reads.HOOK[0] = None
    try:
        exec("\n".join(lines), env)
        keys = key_handles(env["a"].family_members_with_points(), "original")
        if case.composition in ("replace", "live_owner"):
            env["target"].node.key = keys[0] = "target"
    except REFUSALS as e:
        return {"tree/script": dict(status="refused", **diagnostic(e))}
    try:
        tree = evaluated(exe, env["s"], tmp, case.carrier in (*TYPES, "row"))
    except (*REFUSALS, AssertionError) as e:
        return {"tree/package": dict(status="build_refused", **diagnostic(e))}
    return {f"{cut}/tree": compare(fingerprint(ev, watched, ev.spans[cut][0]),
                                    fingerprint(tree, keys, tree.spans[cut][0]))
            for cut, watched, _ in pending}


def boundary_program(case):
    """Program, (read, expected) pairs, and whether to test a later edit.
    Expected values are the package's pose, except for identity and undrawn
    paint, which have no wire representation and are pinned by the script.
    """
    verb = case.verb
    setup = ["import palladion as P", "s = P.Scene(fps=4)", "t = P.ValueTracker(.25)"]
    center = ("a.get_center()", "center")
    if verb in ("dependent", "implicit", "later", "selection", "foreign_updater"):
        setup.extend(["u = P.ValueTracker(2 * t.value)", "a = P.Dot((t.value, u.value, 0.), key='a')"]
                     if verb == "dependent" else ["a = P.Dot((t.value, 0., 0.), key='a')"])
        if verb == "foreign_updater":
            setup += ["probe = P.Dot()", "probe.add_updater(lambda m: t.set_value(.75))"]
            if case.composition == "replacement":
                setup += ["old = P.Dot()", "s.add(a, t, old)", "s.play(P.ReplacementTransform(old, probe))"]
            else:
                setup.append("s.add(a, t, probe)")
            setup.append("s.wait(1.)")
            return setup, [center], False
        setup.append({"dependent": "s.add(a, t, u)", "selection": "s.add(a, t)"}.get(verb, "s.add(a)"))
        if verb == "later":
            setup += ["s.wait(.5)", "s.play(P.Add(t))"]
        setup.append("s.wait(.5)" if verb == "implicit" else "s.play(t.animate.set_value(.45))")
        return setup, [("P.VGroup(a).get_center()", "center") if verb == "selection" else center], True
    if verb in ("join", "follow"):
        cls = "P.Flex" if case.carrier == "flex" else "P.Grid"
        options = "gap=1" if case.carrier == "flex" else "columns=2, column_gap=1"
        setup += ["a = P.Dot(key='a')"]
        if verb == "join":
            setup += [f"row = {cls}(P.Square(2), {options})", "s.add(row)", "s.play(row.animate.add(a))"]
        else:
            setup += ["path = P.Line(P.LEFT, P.RIGHT)", f"row = {cls}(P.Square(2), path, {options})",
                      "s.add(row, a)", "s.play(P.MoveAlongPath(a, path))"]
        return setup, [center], False
    if verb in ("alias", "edit_selection"):
        setup += ["old = P.Dot()", "a = P.Dot(P.DOWN, key='a')",
                  "row = P.MobjectTable([[old, P.Dot()]])" if verb == "alias" else "row = P.VGroup(old)",
                  "s.add(row)", "s.play(P.ReplacementTransform(old, a))", "s.play(a.animate.shift(3 * P.UP))"]
        if verb == "alias":
            setup += ["saved = row.copy()"]
            return setup, [("saved.get_entries()[0] is saved.get_entries_without_labels()[0]", True),
                           ("saved.get_entries_without_labels()[0].get_center()", "center")], False
        setup += ["outer = P.VGroup(row)", "outer.get_center()", "outer.set_fill(opacity=.45, family=False)"]
        return setup, [("outer.get_fill_opacity()", .45), ("outer.copy().get_fill_opacity()", .45)], False
    setup += ["a = P.Dot(key='a')", "s.add(a)", "s.play(a.animate.set_background_stroke(color=P.RED, opacity=.4))"]
    if verb != "background":
        setup.append("s.play(a.animate.fade(.5))" if verb == "fade" else "s.play(a.animate.set_opacity(.7))")
    opacity = {"background": .4, "fade": .2, "set_opacity": .7}[verb]
    return setup, [("a.get_stroke_opacity(background=True)", opacity),
                   ("a.copy().get_stroke_color(background=True)", P.RED)], False


def boundary_script(case, exe, tmp):
    from palladion.animation import bake

    lines, reads, move = boundary_program(case)
    observed, cells, added, env = {}, {}, [], {}
    try:
        exec("\n".join(lines), env)
        lines.append("# last")
        for name, expected in reads:
            try:
                observed[name] = (*observe(eval(name, env), added, "last"), expected)
            except (*REFUSALS, AttributeError) as e:
                cells["last/" + name] = dict(status="refused", **diagnostic(e))
        scene = env["s"]
        if added:
            scene.play(P.Add(*added))
        scene.play(P.Wait(.5, key="last"))
        if move:
            scene.play(env["t"].animate.set_value(.85))
            scene.wait(.5)
            lines += ["s.play(t.animate.set_value(.85))", "s.wait(.5)"]
        if case.verb == "foreign_updater":
            with bake.forced(scene):
                bake.provide(scene, bake.record(scene))
                ev = evaluated(exe, scene, tmp, False)
        else:
            ev = evaluated(exe, scene, tmp, case.carrier in ("flex", "grid"))
    except (*REFUSALS, AssertionError) as e:
        return lines, {"package": dict(status="build_refused", **diagnostic(e))}
    frame = ev.spans["last"][0]
    for name, (get, symbolic, expected) in observed.items():
        want = snapshot(ev, ["a"], frame)["get_center()"] if isinstance(expected, str) else expected
        answer = compare(get(ev, -1 if move else frame), want)
        cells["last/" + name] = dict(answer, symbolic=symbolic)
    return lines, cells


def script(case, exe, tmp):
    if case.binding == "boundary":
        if case.carrier in ("flex", "grid"):
            from palladion.client import Client
            from palladion.runner.measure import DaemonMeasure

            with Client() as client, using_measure_provider(DaemonMeasure(client.connect)):
                return boundary_script(case, exe, tmp)
        return boundary_script(case, exe, tmp)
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
            # Replacement introduces a new identity; unlike Transform, it
            # does not rebind arbitrary live references to the old one.
            follow = "target" if case.verb == "ReplacementTransform" or case.composition == "replace" else "a"
            lines.append(f"s.add(P.Dot({follow}.live.get_center(), key='follower'))")
            exec(lines[-1], env)
            follower = follow
        except REFUSALS as e:
            cells["last/live"] = dict(status="refused", **diagnostic(e))
            follower = None
        added = []
        for i, args in enumerate(plays):
            cut = "last" if i + 1 == len(plays) else f"cut{i+1}"
            line = f"s.play({', '.join(args)})"
            lines.append(line)
            exec(line, env)
            if case.composition in ("replace", "live_owner"):
                members[0], keys[0] = env["target"], "target"
            if case.verb == "ReplacementTransform":
                keys = ["target"]
            if group or glyph:
                first = "target" if case.composition in ("replace", "live_owner") else "a.family_members_with_points()[0]"
                lines.append("leaf = " + first)
                env["leaf"] = members[0]
            lines.append(f"# {cut}")
            reads = READS + (() if glyph or group else PATH) + PAINT
            observed = {}
            if group:
                reads += ("leaf.get_center()", "mate.get_center()")
            for name in reads:
                subject = "leaf" if name in PAINT and (group or glyph) else "a"
                read = name if "." in name else f"{subject}.{name}"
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
        if copy_keys or follower:
            original = "target" if case.verb == "ReplacementTransform" else "a"
            lines.extend(["s.play(t.animate.set_value(.85))", "s.play(P.Wait(.5, key='tracker'))",
                          f"s.play({original}.animate.shift(P.DOWN))", "s.wait(.5)"])
            exec("\n".join(lines[-4:]), env)
    except REFUSALS as e:
        return lines, {"script": dict(status="refused", **diagnostic(e))}
    try:
        ev = evaluated(exe, s, tmp, glyph or case.carrier == "row")
    except (*REFUSALS, AssertionError) as e:
        return lines, {"package": dict(status="build_refused", **diagnostic(e))}
    if case.verb == "Transform":
        # The source key is now hidden. A held morph is drawn by its own node.
        [ev.ids["held"]] = [str(n["id"]) for n in ev.nodes if "key" not in n
                            and ev.frames[-1][str(n["id"])]["geometry"]["kind"] == "Path"
                            and ev.frames[-1][str(n["id"])]["visible"]]
        pending[-1][1][0] = "held"
    for cut, watched, observed in pending:
        frame = ev.spans[cut][0]
        want = snapshot(ev, watched, frame)
        if group:
            for name, k in zip(("leaf", "mate"), watched[:2], strict=True):
                want[name + ".get_center()"] = snapshot(ev, [k], frame)["get_center()"]
        for name, (get, symbolic) in observed.items():
            answer = cells[f"{cut}/{name}"] = compare(get(ev, frame), want[name])
            if symbolic:
                answer["symbolic"] = True
                # A match at the cut needn't be a valid snapshot. Track the
                # difference separately: some bindings are meant to follow.
                if cut == "last" and (copy_keys or follower):
                    changed = get(ev, ev.spans["tracker"][0])
                    answer["changes_with_tracker"] = compare(changed, get(ev, frame))["status"] == "mismatch"
        if follower is not None:
            center = want["leaf.get_center()"] if group and follower == "target" else want["get_center()"]
            cells[f"{cut}/live"] = compare(snapshot(ev, ["follower"], frame)["get_center()"], center)
    if copy_keys or follower:
        later = ev.spans["tracker"][0]
    if copy_keys:
        # Count the copy once. A copy that coincides at first but follows a
        # later tracker edit was NOT a correct answer on the baseline.
        phases = {}
        for label, when, expected in (("now", frame, frame), ("tracker", later, later), ("original", -1, later)):
            phases[label] = compare(fingerprint(ev, copy_keys, when), fingerprint(ev, watched, expected, visible=True))
        wrong = any(v["status"] == "mismatch" for v in phases.values())
        cells["last/copy"] = dict(status="mismatch" if wrong else "match", phases=phases)
    if follower is not None:
        subject = watched[:1] if follower == "target" else watched
        for label, when in (("tracker", later), ("original", -1)):
            cells[f"{label}/live"] = compare(snapshot(ev, ["follower"], when)["get_center()"],
                                              snapshot(ev, subject, when)["get_center()"])
    if case.composition != "single":
        cells.update(tree_checks(case, pending, ev, exe, tmp))
    return lines, cells


def assessment(case, key, cell):
    """Editorial labels, not frequencies from an author corpus. Knowable means
    at this line, not that the SDK can cheaply prove the answer. None = no
    accepted program whose read can be judged.
    """
    if case.composition in ("replace", "live_owner"):
        why = "An edited row moves together; the label or next layout needs the new occupant."
    elif case.verb in ("Transform", "ReplacementTransform"):
        why = "Layout or reuse after a morph is ordinary choreography."
    elif case.composition in ("same", "channels", "repaint"):
        why = "Authors synchronize movement and paint, or two independent paint channels."
    elif case.composition in ("after_position", "after_fill"):
        why = "A captured parameter followed by another edit is ordinary sequential choreography."
    elif case.argument == "tracker" or case.binding != "none":
        why = "Reusing tracker-driven geometry or styling is natural for charts and annotations."
    elif key.endswith("copy"):
        why = "Duplicating a finished drawing for the next beat preserves the original."
    else:
        why = "Layout, measurement and style matching after a play are routine."
    plausible = True
    if key.endswith("points") and case.carrier == "plot":
        plausible, why = False, "Inspecting raw plot control points is a specialist probe, not ordinary layout."
    if key.endswith("z_index") and case.binding != "stroke":
        plausible, why = False, "Reading the default stack index without a stacking edit is a control."
    if case.verb == "foreign_updater":
        knowable, basis = False, "An unanalysed stepped updater can write the control."
    elif case.verb == "join":
        knowable, basis = False, "The build places a new item in its animated slot."
    elif key.endswith(("script", "package")):
        knowable, basis = None, "No settled package cut: the script or build itself was rejected."
    else:
        knowable = True
        basis = ("Fixed durations and literal initial tracker; no runtime input, external clock, bake or "
                 "later write at this cut. A live binding can remain symbolic.")
    cell.update(plausible=plausible, why=why, knowable=knowable, basis=basis)


def run(programs, exe, tmp, baseline=None):
    """One refused program/build is one result, not N hypothetical failed reads.
    Otherwise count each distinct read, including the entire copy as one.
    """
    start = time.monotonic()
    reports = {}
    for case in programs:
        old = baseline["scripts"][case.name]["cells"] if baseline else {}
        try:
            lines, cells = script(case, exe, tmp)
        finally:
            plain_reads.HOOK[0] = None
        for key, cell in cells.items():
            if cell["status"] in ("refused", "build_refused"):
                assessment(case, key, cell)
                if key.endswith(("script", "package")):
                    # A whole program can now be blocked, not just a getter.
                    cell["regression"] = any(
                        v["status"] == "match" and (not key.startswith("tree/") or k.endswith("/tree"))
                        for k, v in old.items())
                elif old.get(key, {}).get("status") == "match":
                    cell["regression"] = True
                    prior = old[key]
                    if prior.get("symbolic"):
                        cell["baseline_symbolic"] = True
                        if "changes_with_tracker" in prior:
                            cell["baseline_changes_with_tracker"] = prior["changes_with_tracker"]
        states = {v["status"] for v in cells.values()}
        status = next(k for k in ("mismatch", "build_refused", "refused", "match") if k in states)
        reports[case.name] = dict(axes=asdict(case), script=lines, cells=cells, status=status)
        if case.binding != "boundary" and case.composition != "single":
            reports[case.name]["tree"] = tree_script(*case.program())
    counts = Counter(cell["status"] for r in reports.values() for cell in r["cells"].values())
    counts["regressions"] = sum(bool(c.get("regression")) for r in reports.values() for c in r["cells"].values())
    scripts = Counter(r["status"] for r in reports.values())
    scripts["regressions"] = sum(any(c.get("regression") for c in r["cells"].values()) for r in reports.values())
    return dict(seconds=round(time.monotonic() - start, 2), counts=counts, script_counts=scripts, scripts=reports)


def reproducer(row, keys):
    """Author-side program. Put a failed getter at the cut where it was made;
    copies and followers are already in the script. The CLI re-runs the oracle.
    """
    lines = list(row["script"])
    for key in keys:
        if "/" not in key:
            continue
        cut, name = key.split("/")
        mark = f"# {cut}"
        if mark not in lines or name in ("tree", "live"):
            continue
        if name == "copy":
            if "saved = a.copy()" in lines:
                continue
            name = "copy()"
        subject = "leaf" if name in PAINT and any(line.startswith("leaf =") for line in lines) else "a"
        expr = name if "." in name else f"{subject}.{name}"
        # A newly refused earlier read must not prevent a later mismatch
        # in this same program from reproducing.
        lines.insert(lines.index(mark) + 1, f"try: print({expr})\nexcept Exception as error: print(error)")
    if any("tree" in k for k in keys):
        lines.extend(["# Explicit counterpart", *row["tree"]])
    return "\n".join(lines)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--baseline", type=Path, help="report from the same generator against the earlier SDK")
    ap.add_argument("--only", default="", help="program name or substring")
    ap.add_argument("--fast", action="store_true")
    ap.add_argument("--quiet", action="store_true", help="summary only; all programs are still in the JSON")
    ap.add_argument("--check", action="store_true", help="return nonzero on mismatch or a new refusal")
    args = ap.parse_args()
    baseline = json.loads(args.baseline.read_text()) if args.baseline else None
    programs = [c for c in dict.fromkeys(SMOKE if args.fast else cases()) if args.only in c.name]
    if not programs:
        ap.error("no scripts selected")
    with tempfile.TemporaryDirectory() as folder, contextlib.ExitStack() as stack:
        root = Path(folder)
        if any(c.carrier in (*TYPES, "row", "flex", "grid") for c in programs):
            from palladion.client import Client
            from palladion.glyphs.structure import TypesetToolProvider

            os.environ["PALLADION_RUNTIME_DIR"] = str(root / "runtime")
            stack.enter_context(using_measure_provider(TypesetToolProvider()))
            stack.callback(Client().stop, wait=10)
        report = run(programs, os.environ["PALLADION_PLD_IR"], root, baseline)
    args.out.write_text(json.dumps(report, indent=2) + "\n")
    print("unit", *STATES, "regressions", f"({report['seconds']} s)")
    for unit, counts in (("scripts", report["script_counts"]), ("cells", report["counts"])):
        print(unit, *(counts[k] for k in STATES), counts["regressions"] if baseline else "-")
    if not args.quiet:
        for name, row in report["scripts"].items():
            failed = {k: v for k, v in row["cells"].items() if v["status"] == "mismatch" or v.get("regression")}
            if failed or args.only:
                if not failed:
                    failed = {k: v for k, v in row["cells"].items() if v["status"] != "match"}
                print(name)
                for key, cell in failed.items():
                    print(key, cell)
                print(reproducer(row, failed))
    if args.check and (report["counts"]["mismatch"] or report["counts"]["regressions"]):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
