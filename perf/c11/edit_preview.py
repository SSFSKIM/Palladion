"""How long an author waits from saving an edit to its picture, seen from outside.

    tools/env [tools/measure] python3 perf/c11/edit_preview.py --out DIR [--scenes a,b] [--runs 7] [--no-sheet]
                                                               [--paths present,loop] [--first]
                                                               [--moved] [--folder DIR]

Each run writes one fresh colour edit to a staged copy of a scene, then runs the author's command for
the frame it shows on: `palladion preview scene.py --at T`, or `python3 scene.py --at T --sheet`, by
turns. The clock starts before the write. "picture" is when the command says the frame's PNG is
written, "whole" when it exits, contact sheet included. The daemon and the spare builder are this
script's own, warm, with an empty frame cache.

`--paths` draws with each of the daemon's renderers by turns, one daemon for each (PALLADION_FRAME_PATH);
without it the daemon chooses. `--first` stops the daemon before every run: the picture then waits for its
start, its devices and its pipelines too. Only `python3 scene.py` is asked, since a new daemon has no spare.

`--moved` puts another number of lines above the script at every edit, as an edit that adds or takes out a line does:
all that is kept by a source position misses then. `--folder` times every script DIR/*.py and DIR/*/scene.py in place of
SCENES, at two fifths of its length, by another first colour at each edit: whole shots, as agents write them.

DIR/rows.jsonl has a row a run, with the parts report.json gives; the table is medians in ms, its
last column the runs whose first picture was not the frame's own (`first_same`) and why.
"""
import argparse
import json
import os
import re
import shutil
import signal
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PALLADION = ROOT / "build/release/bin/palladion"
# Where a scene is, the time its edit shows at, and the edit: the old text, and the new for run k. No
# text comes twice, so every run sees a package the daemon has not.
SCENES = {
    "expr_surface": ("examples/expr_surface", 4, '"#3c8fd8"', '"#3c{:02x}d8"'),
    "vertex_form": ("examples/vertex_form", 5, "color=TEAL_C, stroke_width=5", 'color="#5c{:02x}ad", stroke_width=5'),
    "live_tangent": ("examples/live_tangent", 2, '"#db8635"', '"#db{:02x}35"'),
    "illustration": ("perf/c11/library/illustration", 3, '"204775"', '"20{:02x}75"'),
    "formula": ("perf/c11/library/formula", 20, "DISC_C = TEAL ", 'DISC_C = "#5c{:02x}ad" '),
    "recap": ("perf/c11/library/recap", 15, '"#7BE495"', '"#7B{:02x}95"'),
    "classroom": ("perf/c11/library/classroom", 9, "(1., .065, .025) if revised", "(1., .{:03d}, .025) if True"),  # 3D
    # Whole shots as agents write them who had only the guide (perf/c11/unseen), each at about two fifths of its length.
    "fourier": ("perf/c11/unseen/1/fourier", 20, '"#ffc24d"', '"#ff{:02x}4d"'),
    "vector_spaces": ("perf/c11/unseen/1/vector_spaces", 23, '"#fb5a4b"', '"#fb{:02x}4b"'),
    "kirchhoff": ("perf/c11/unseen/1/kirchhoff", 23, '"#15929a"', '"#15{:02x}9a"'),  # 3D
    "shapes_10k": (None, 0, "#336699", "#33{:02x}99"),
}
SHAPES = '''import palladion
from palladion.core import Path, Scene


def build():
    s = Scene(fps=30)
    for i in range(10000):
        x, y, r = (i % 125) * .11 - 6.8, (i // 125) * .095 - 3.75, .03 + (i % 97) * 1e-4
        p = Path([0, 1, 1, 4], [(-r, -r), (r, -r), (0., r)], key=f"p{i}")
        p.translation = (x, y, 0.)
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


def stage(name: str, tmp: Path) -> tuple[Path, str]:
    where, _, old, _ = SCENES[name]
    dest = tmp / name
    if where is None:
        dest.mkdir()
        (dest / "scene.py").write_text(SHAPES)
    else:
        src = ROOT / where
        shutil.copytree(src, dest, ignore=shutil.ignore_patterns("*.out", "__pycache__", "test_*"))
        found = next((d for d in (src, src.parent) if (d / "palladion.json").is_file()), None)
        if found:
            shutil.copyfile(found / "palladion.json", dest / "palladion.json")
    (dest / ".git").mkdir(exist_ok=True)  # the project root is the copy
    text = (dest / "scene.py").read_text()
    assert text.count(old) == 1, f"{name}: {old!r} occurs {text.count(old)} times"
    return dest / "scene.py", text


COLOUR = re.compile(r'\bP\.(BLUE|YELLOW|GREEN|RED|TEAL|WHITE|GOLD|ORANGE|PURPLE|PINK|GR[AE]Y)(_[A-E])?\b|"#[0-9a-fA-F]{6}"')


def of_folder(folder: Path) -> dict[str, Path]:
    return {**{p.stem: p for p in sorted(folder.glob("*.py")) if p.name[0] not in "._"},
            **{p.parent.name: p for p in sorted(folder.glob("*/scene.py"))}}


def stage_script(name: str, source: Path, tmp: Path, env: dict) -> tuple[Path, str, float]:
    """A staged copy of one script of a folder, and two fifths of its length."""
    dest = tmp / name
    if source.name == "scene.py":
        shutil.copytree(source.parent, dest, ignore=shutil.ignore_patterns("*.out", "__pycache__"))
    else:
        dest.mkdir()
        shutil.copyfile(source, dest / "scene.py")
    (dest / ".git").mkdir(exist_ok=True)
    text = (dest / "scene.py").read_text()
    assert COLOUR.search(text), f"{source}: no colour to change"
    subprocess.run([PALLADION, "preview", dest / "scene.py", "--no-sheet", "--out", dest / "o"], env=env, check=True, capture_output=True)
    build = next(j for j in json.loads((dest / "o/report.json").read_text())["jobs"] if j["job"] == "build")
    return dest / "scene.py", text, round(build["frames"] * build["rate"][1] / build["rate"][0] * .4, 1)


def run(command: list, script: Path, text: str, env: dict) -> dict:
    t0 = time.perf_counter()
    script.write_text(text)
    p = subprocess.Popen([str(c) for c in command], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    picture, said = None, []
    for line in p.stderr:
        if line.startswith("palladion: frame "):
            picture = time.perf_counter() - t0
        said.append(line)
    code = p.wait()
    whole = time.perf_counter() - t0
    if code or picture is None:
        sys.exit(f"{' '.join(map(str, command))}: exit {code}\n{''.join(said)}")
    report = json.loads((script.parent / "o/report.json").read_text())
    first = report.get("first_frame", {})  # the parts are the picture's: the frame's own, or the whole scene's
    same = first.get("same")
    return {"picture": picture, "whole": whole, "process": report["builder"]["process"],
            "script": report["builder"]["script_seconds"], "first_same": same, "first_none": first.get("none"),
            "compile": first["builder_seconds"] if same else report["builder_seconds"],
            **{j["job"]: j["seconds"] for j in report["jobs"] + (first["jobs"] if same else [])}}


def stop(env: dict) -> None:
    subprocess.run([PALLADION, "daemon", "stop"], env=env, capture_output=True)
    for _ in range(100):  # the keeper sees its daemon go, and goes
        if not list(Path(env["PALLADION_RUNTIME_DIR"]).glob("spare-*.sock")):
            break
        time.sleep(.02)


def main() -> None:
    a = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    a.add_argument("--out", type=Path, required=True)
    a.add_argument("--scenes", default=",".join(SCENES))
    a.add_argument("--runs", type=int, default=7)
    a.add_argument("--no-sheet", action="store_true")
    a.add_argument("--paths", default="")
    a.add_argument("--first", action="store_true")
    a.add_argument("--moved", action="store_true")
    a.add_argument("--folder", type=Path)
    o = a.parse_args()
    o.out.mkdir(parents=True, exist_ok=True)
    tmp, envs = Path(tempfile.mkdtemp(prefix="pld-edit-")), {}
    for path in o.paths.split(","):
        envs[path] = {**os.environ, "PALLADION_RUNTIME_DIR": tempfile.mkdtemp(prefix="plded-", dir="/tmp"),
                      "PALLADION_CACHE_DIR": str(tmp / f"cache-{path}")}
        if path:
            envs[path]["PALLADION_FRAME_PATH"] = path
    parts = ["picture", "whole", "script", "compile", "build", "frame", *([] if o.no_sheet else ["sheet"])]
    print(f"{'scene':20s}{'path':9s}{'process':9s}" + "".join(f"{p:>9s}" for p in parts))
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))  # its daemons go with it however it ends
    warm = 0 if o.first else 2  # the first runs start the daemon, the spare and its keeper
    try:
        with (o.out / "rows.jsonl").open("a") as rows:
            folder = of_folder(o.folder) if o.folder else {}
            for name in folder or o.scenes.split(","):
                if folder:
                    try:
                        script, text, at = stage_script(name, folder[name], tmp, next(iter(envs.values())))
                    except (AssertionError, subprocess.CalledProcessError) as e:  # one that does not build is no row
                        print(f"{name:20s}left out: {(getattr(e, 'stderr', '') or str(e))[-300:]!r}", flush=True)
                        continue
                    change = lambda k: COLOUR.sub(f'"#5c{k + 16:02x}ad"', text, count=1)
                else:
                    script, text = stage(name, tmp)
                    _, at, old, new = SCENES[name]
                    change = lambda k: text.replace(old, new.format(k + 16))
                above = lambda k: "#\n" * (1 + k % 5) if o.moved else ""
                flags = ["--at", at, "--out", script.parent / "o"]
                arms = {"spare": [PALLADION, "preview", script, *flags, *["--no-sheet"] * o.no_sheet],
                        "fresh": ["python3", script, *flags, *["--sheet"] * (not o.no_sheet)]}
                if o.first:
                    del arms["spare"]
                got: dict[tuple, list[dict]] = {(path, arm): [] for arm in arms for path in envs}
                k = 0
                for i in range(o.runs + warm):
                    for path, arm in got:
                        k += 1
                        if o.first:
                            stop(envs[path])
                        time.sleep(1)  # an author looks before the next edit; the next spare loads
                        row = {"scene": name, "path": path, "arm": arm, "run": i, "first": o.first, "moved": o.moved, "at": at,
                               **run(arms[arm], script, above(k) + change(k), envs[path])}
                        rows.write(json.dumps(row) + "\n")
                        rows.flush()
                        if i >= warm:
                            assert row["process"] == arm, row
                            got[path, arm].append(row)
                for (path, arm), runs in got.items():
                    print(f"{name:20s}{path or '-':9s}{arm:9s}" + "".join(f"{statistics.median(r[p] for r in runs)*1e3:9.0f}" for p in parts),
                          *{str(r["first_none"] or "replaced") for r in runs if r["first_none"] or r["first_same"] is False}, flush=True)
    finally:
        for env in envs.values():
            stop(env)
            shutil.rmtree(env["PALLADION_RUNTIME_DIR"], ignore_errors=True)
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    main()
