"""Where the time of one edit goes, from the save to the picture (private probe, edit-preview).

    tools/env tools/measure python3 perf/c11/edit_stages.py --out DIR [--scenes a,b] [--edits colour,text]
        [--runs 7] [--cold N] [--no-frame]

Each run applies one fresh edit to a staged copy of a scene, then runs the author's command
(`python3 scene.py --sheet`) against this probe's own warm daemon and its own empty frame
cache. The build under it must carry the trace (`palladion/ir/edit_trace.h`), which appends
spans of both processes to one file on one clock. With EDIT_FRAME the runner also asks for the
frame being worked on before the sheet, so one run yields both clocks: the first correct
picture's PNG, and the complete sheet's. `--cold N` instead restarts the daemon before every
run (N runs a scene): the first edit after a pause long enough for the daemon to have exited.

Rows go to DIR/rows.jsonl, one a run; DIR/table.md holds medians in ms.
"""
import argparse
import json
import os
import shutil
import signal
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/"python"))
from palladion.edit_trace import now  # noqa: E402

DOT = "Dot(radius=.1, color=\"#ffffff\", key=\"added\")"
# A scene: where it is, the frame its edits show on, and each edit as (old text, new text for run k).
# k counts from 1 and never repeats within a scene, so every run sees a package the daemon has not.
SCENES = {
    "live_tangent": ("examples/live_tangent", 60, {
        "colour": ('"#db8635"', lambda k: f'"#db{k:02x}35"'),
        "position": ("4., 2.2)", lambda k: f"4., {2.2 + k/200})"),
        "text": ("Slope at a point", lambda k: f"Slope at point {k}"),
        "timing": ("Wait(.6)", lambda k: f"Wait({.6 + k/30})"),
        "object": ("    s.timeline = Sequential(",
                   lambda k: f"    s.add({DOT}.move_to((-6., {k/50}, 0.)))\n    s.timeline = Sequential("),
    }),
    "vertex_form": ("examples/vertex_form", 300, {
        "colour": ("color=TEAL_C, stroke_width=5", lambda k: f'color="#5c{k:02x}ad", stroke_width=5'),
        "position": ("(4.3, 3.2, 0.0)", lambda k: f"(4.3, {3.2 + k/200}, 0.0)"),
        "text": ("Shift, lift, stretch", lambda k: f"Shift, lift, stretch {k}"),
        "timing": ("Wait(0.6, key", lambda k: f"Wait({0.6 + k/60}, key"),
        "object": ("scene.timeline = Sequential(",
                   lambda k: f"scene.add({DOT}.move_to((-6., {k/50}, 0.)))\nscene.timeline = Sequential("),
    }),
    "recap": ("perf/c11/library/recap", 900, {
        "colour": ('"#7BE495"', lambda k: f'"#7B{k:02x}95"'),
        "position": ("[0, 3.25, 0]", lambda k: f"[0, {3.25 + k/200}, 0]"),
        "text": ("taking the branch through that point", lambda k: f"taking branch {k} through that point"),
        "timing": ("clock.play(1.4)", lambda k: f"clock.play({1.4 + k/30})"),
        "object": ("    scene.timeline = Sequential(*items)",
                   lambda k: f"    from palladion import Dot\n    scene.add({DOT}.move_to((-6., {k/50}, 0.)))\n"
                             "    scene.timeline = Sequential(*items)"),
    }),
    "formula": ("perf/c11/library/formula", 1200, {
        "colour": ("DISC_C = TEAL ", lambda k: f'DISC_C = "#5c{k:02x}ad" '),
        "position": ("UP * 3.15", lambda k: f"UP * {3.15 + k/200}"),
        "text": ('Tex("region flush against the axis"', lambda k: f'Tex("region {k} flush against the axis"'),
        "timing": ("Create(box, **rt(1.4))", lambda k: f"Create(box, **rt({1.4 + k/30}))"),
        "object": ("    self.cue(0)\n", lambda k: f"    self.add({DOT}.move_to((-6., {k/50}, 0.)))\n    self.cue(0)\n"),
    }),
    "illustration": ("perf/c11/library/illustration", 180, {
        "colour": ('"204775"', lambda k: f'"20{k:02x}75"'),
        "position": ("APPROACH_LIFT = 35", lambda k: f"APPROACH_LIFT = {35 + k}"),
        "timing": ("settle = scene.beat(.75", lambda k: f"settle = scene.beat({.75 + k/60}"),
        "object": ("    return scene\n", lambda k: f"    scene.add(place(leaf(SUN, {k}, 0, 0, 1), key='added'))\n    return scene\n"),
    }),
    "expr_surface": ("examples/expr_surface", 240, {
        "colour": ('"#3c8fd8"', lambda k: f'"#3c{k:02x}d8"'),
        "expression": ("3.0 * rounded", lambda k: f"{3 + k/100} * rounded"),
        "text": ("A surface that is a function of time", lambda k: f"Surface {k} is a function of time"),
        "timing": ("equation, note, run_time=0.8", lambda k: f"equation, note, run_time={0.8 + k/60}"),
    }),
    "static_10k": (None, 0, {
        "colour": ("#336699", lambda k: f"#33{k:02x}99"),
        "position": ("NUDGE = 0", lambda k: f"NUDGE = {k/200}"),
    }),
}
STATIC = '''import palladion
from palladion.core import Path, Scene

NUDGE = 0


def build():
    s = Scene(fps=30)
    for i in range(10000):
        x, y, r = (i % 125) * .11 - 6.8, (i // 125) * .095 - 3.75, .03 + (i % 97) * 1e-4
        p = Path([0, 1, 1, 4], [(-r, -r), (r, -r), (0., r)], key=f"p{i}")
        p.translation = (x + (NUDGE if i == 5000 else 0), y, 0.)
        p.fill_color = (.2, .4 + (i % 5) * .1, .6)
        p.fill_opacity = 1
        s.add(p)
    marker = Path([0, 1, 1, 4], [(-.3, -.3), (.3, -.3), (0., .3)], key="marker")
    marker.fill_color = tuple(int("#336699"[j:j+2], 16)/255 for j in (1, 3, 5))
    marker.fill_opacity = 1
    s.add(marker)
    s.timeline = s.beat(2.)
    return s


if __name__ == "__main__":
    palladion.run(build())
'''


def stage(name, tmp):
    where, frame, edits = SCENES[name]
    dest = tmp/name
    if where is None:
        dest.mkdir()
        (dest/"scene.py").write_text(STATIC)
    else:
        src = ROOT/where
        shutil.copytree(src, dest, ignore=shutil.ignore_patterns("*.out", "__pycache__", "native", "test_*"))
        for p in (src, src.parent):
            if (p/"palladion.json").is_file():
                shutil.copyfile(p/"palladion.json", dest/"palladion.json")
                break
    (dest/".git").mkdir(exist_ok=True)  # the project root is the copy
    text = (dest/"scene.py").read_text()
    for kind, (old, _) in edits.items():
        assert text.count(old) == 1, f"{name}/{kind}: {old!r} occurs {text.count(old)} times"
    return dest, text, frame, edits


def spans(trace):
    rows = [json.loads(line) for line in trace.read_text().splitlines()]
    trace.unlink()
    return rows


def reduce(rows, t0, t1):
    """One run's stages in ns: spans add by name; the clocks are offsets from the save."""
    out = {}
    for r in rows:
        if r["b"] > r["a"]:
            out[r["s"]] = out.get(r["s"], 0) + r["b"] - r["a"]
    at = {r["s"]: r["a"] for r in rows if r["b"] == r["a"]}
    end = {r["s"]: max(x["b"] for x in rows if x["s"] == r["s"]) for r in rows}
    out["start"] = at["p.import.begin"] - t0               # process, interpreter, the script's compile and first imports
    out["import"] = at["p.import.end"] - at["p.import.begin"]
    out["construct"] = at["p.run.begin"] - at["p.import.end"]  # the script's body, its measurements included
    out["exit"] = t1 - at["p.run.end"]
    if "p.first_picture" in at:
        out["T.first_picture"] = at["p.first_picture"] - t0
    out["T.package"] = end["p.call.build"] - t0
    if "p.call.sheet" in end:
        out["T.sheet"] = end["p.call.sheet"] - t0
    out["T.exit"] = t1 - t0
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--scenes", default=",".join(SCENES))
    ap.add_argument("--edits", default="")
    ap.add_argument("--runs", type=int, default=7)
    ap.add_argument("--cold", type=int, default=0)
    ap.add_argument("--no-frame", action="store_true")
    ap.add_argument("--build-only", action="store_true")
    ap.add_argument("--flags", default="")
    a = ap.parse_args()
    out = Path(a.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    palladion = ROOT/"build/release/bin/palladion"
    table = {}
    with tempfile.TemporaryDirectory(prefix="pldstage-", dir="/tmp") as t:
        tmp = Path(t)
        (tmp/"rt").mkdir(mode=0o700)
        trace = tmp/"trace.jsonl"
        env = {**os.environ, "PALLADION_RUNTIME_DIR": str(tmp/"rt"), "PALLADION_CACHE_DIR": str(tmp/"cache"),
               "PALLADION_DAEMON_IDLE_EXIT": "0", "PALLADION_EDIT_TRACE": str(trace)}

        def stop():
            subprocess.run([str(palladion), "daemon", "stop", "--wait", "30"], env=env, capture_output=True)

        signal.signal(signal.SIGTERM, lambda *_: sys.exit(143))
        try:
            with open(out/"rows.jsonl", "a") as f:
                for name in a.scenes.split(","):
                    dest, text, frame, edits = stage(name, tmp)
                    kinds = [k for k in edits if not a.edits or k in a.edits.split(",")]
                    if a.cold:
                        plan = [(kinds[0], k + 1) for k in range(a.cold)]
                    else:  # a warm-up, then the kinds in turn, the order reversed every other round
                        plan = [(None, 0)] + [(kind, r*len(edits) + i + 1) for r in range(a.runs) for i, kind in
                                              list(enumerate(kinds))[::1 if r % 2 == 0 else -1]]
                    for kind, k in plan:
                        script = text if kind is None else text.replace(edits[kind][0], edits[kind][1](k))
                        if a.cold:
                            stop()
                        e = env if a.no_frame or a.build_only else {**env, "EDIT_FRAME": str(frame)}
                        want = "--build" if a.build_only else "--sheet"
                        t0 = now()
                        (dest/"scene.py").write_text(script)
                        p = subprocess.run([sys.executable, str(dest/"scene.py"), want, *a.flags.split(), "--out",
                                            str(dest/"out")], env=e, cwd=dest, capture_output=True, text=True)
                        t1 = now()
                        if p.returncode:
                            sys.exit(f"{name}/{kind}: exit {p.returncode}\n{p.stderr[-3000:]}")
                        report = json.loads((dest/"out/report.json").read_text())
                        jobs = {j["job"]: j for j in report["jobs"]}
                        row = dict(scene=name, edit=kind or "warm-up", k=k, cold=bool(a.cold), load=os.getloadavg()[0],
                                   hash=jobs["build"]["package_hash"], frames=jobs["build"]["frames"],
                                   rendered=jobs.get("sheet", {}).get("rendered"),
                                   package=(dest/"out/scene.pldn").stat().st_size,
                                   stages=dict(jobs["build"]["stages"]), ns=reduce(spans(trace), t0, t1))
                        f.write(json.dumps(row) + "\n")
                        f.flush()
                        if kind:
                            table.setdefault((name, kind), []).append(row)
                    report_table(table, out/"table.md")  # after every scene: a cut-off run keeps what it has
                    print(name, "done", os.getloadavg()[0], flush=True)
        finally:
            stop()
    print((out/"table.md").read_text())


def report_table(table, path):
    names = sorted({n for rows in table.values() for r in rows for n in r["ns"]})
    heads = [f"{s}/{e}" for s, e in table]
    lines = ["| ms | " + " | ".join(heads) + " |", "|---|" + "---:|"*len(heads)]
    for n in names:
        cells = []
        for rows in table.values():
            v = [r["ns"][n] for r in rows if n in r["ns"]]
            cells.append(f"{statistics.median(v)/1e6:.1f}" if v else "")
        lines.append(f"| {n} | " + " | ".join(cells) + " |")
    lines.append("| cells rendered | " + " | ".join(str(rows[0]["rendered"]) for rows in table.values()) + " |")
    lines.append("| load | " + " | ".join(f"{max(r['load'] for r in rows):.1f}" for rows in table.values()) + " |")
    path.write_text("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
