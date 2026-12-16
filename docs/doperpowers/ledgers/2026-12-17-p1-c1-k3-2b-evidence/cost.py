#!/usr/bin/env python3
"""The cost rows of the 2b note ("Cache keys and cost"): end-to-end builds of scenes of 1, 10
and 100 `Tex` paragraphs, distinct and repeated, cold and warm, against the same scenes with
each paragraph a `MathTex` of `\\text{...}` (the math request a `Tex` was before 2b); and the
measure alone, per new string, of the daemon's kind-4 structure against the math one.

    python3 cost.py FROZEN OUT_JSON [--repeat R]

Run from a checkout with a release build (its root the working directory), inside tools/env. The strings are the frozen set's
one-part `center` cases that typeset in both forms, in file order. A scene is the paragraphs
stacked (`VGroup(...).arrange(DOWN)`, so each is measured at its declaration, as a layout
needs) with one `Wait`, built with `scene.py --build`. Cold: a runtime directory and cache
directory of its own (a new daemon, an empty measure cache). Warm: the same command again on
that daemon and cache. Each row is the median of R runs (3), in seconds, with the load
average before and after."""
import json
import os
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path.cwd()  # the checkout
SCENE = '''import json, sys
sys.path.insert(0, {python!r})
import palladion
from palladion import MathTex, Tex, VGroup, Scene, Wait, Sequential
strings = json.loads({strings!r})
make = (lambda s: Tex(s)) if {tex!r} else (lambda s: MathTex(r"\\text{{" + s + "}}"))
s = Scene(fps=30)
s.add(VGroup(*[make(x) for x in strings]).arrange(palladion.DOWN))
s.timeline = Sequential(Wait(0.1))
palladion.run(s)
'''


def load() -> str:
    return " ".join(f"{v:.2f}" for v in os.getloadavg())


def build(script: Path, out: Path, env: dict) -> float:
    t0 = time.perf_counter()
    p = subprocess.run([sys.executable, str(script), "--build", "--out", str(out)], env=env, capture_output=True,
                       text=True)
    if p.returncode != 0:
        raise SystemExit(f"{script.name}: exited {p.returncode}\n{p.stderr[-3000:]}")
    return time.perf_counter() - t0


def stop(env: dict) -> None:
    subprocess.run([str(ROOT / "build/release/bin/palladion"), "daemon", "stop"], env=env, capture_output=True)


def scene_rows(strings: list[str], repeat: int, scratch: Path) -> list[dict]:
    rows = []
    for tex in (True, False):
        for n in (1, 10, 100):
            for variety in ("distinct", "repeated"):
                chosen = strings[:n] if variety == "distinct" else [strings[0]] * n
                script = scratch / f"s_{'tex' if tex else 'math'}_{n}_{variety}.py"
                script.write_text(SCENE.format(python=str(ROOT / "python"), strings=json.dumps(chosen), tex=tex))
                cold, warm = [], []
                for r in range(repeat):
                    run = Path(tempfile.mkdtemp(prefix="c", dir="/tmp"))
                    (run / "rt").mkdir(mode=0o700)
                    env = {**os.environ, "PALLADION_RUNTIME_DIR": str(run / "rt"),
                           "PALLADION_CACHE_DIR": str(run / "cache")}
                    try:
                        cold.append(build(script, run / "o1", env))
                        warm.append(build(script, run / "o2", env))
                    finally:
                        stop(env)
                        shutil.rmtree(run, ignore_errors=True)
                row = {"class": "Tex" if tex else "MathTex \\text", "n": n, "strings": variety,
                       "cold_s": round(statistics.median(cold), 3), "warm_s": round(statistics.median(warm), 3),
                       "runs": repeat}
                print(json.dumps(row), flush=True)
                rows.append(row)
    return rows


def measure_rows(strings: list[str], scratch: Path) -> list[dict]:
    """Per new string, the daemon's structured measure of kind 4 against math's, cold (an
    empty cache), through the client, one batch each of the distinct strings."""
    sys.path.insert(0, str(ROOT / "python"))
    from palladion.client import Client, Math, Roots, measure_item
    from palladion.tex import Tex

    out = []
    for kind in ("tex", "math"):
        run = Path(tempfile.mkdtemp(prefix="m", dir="/tmp"))
        (run / "rt").mkdir(mode=0o700)
        os.environ["PALLADION_RUNTIME_DIR"] = str(run / "rt")
        root = run / "project"
        root.mkdir()
        try:
            c = Client(roots=Roots(project=root, cache=run / "cache")).connect()
            c.measure([Math("x")])  # the daemon up and warm before timing
            # a paragraph's request as the SDK makes it (its markers from the one resolution)
            reqs = [measure_item(Tex(s)._request(), structure=True) if kind == "tex"
                    else Math(r"\text{" + s + "}", structure=True)
                    for s in strings]
            t0 = time.perf_counter()
            got = c.measure(reqs)
            dt = time.perf_counter() - t0
            assert all(g.ok for g in got), kind
            t0 = time.perf_counter()
            c.measure(reqs)
            warm = time.perf_counter() - t0
            out.append({"kind": kind, "strings": len(reqs), "cold_ms_per_string": round(dt / len(reqs) * 1e3, 3),
                        "warm_ms_per_string": round(warm / len(reqs) * 1e3, 3)})
            print(json.dumps(out[-1]), flush=True)
            c.close()
        finally:
            Client().stop(wait=10)
            shutil.rmtree(run, ignore_errors=True)
    return out


def main(argv) -> int:
    repeat = int(argv[argv.index("--repeat") + 1]) if "--repeat" in argv else 3
    cases = [json.loads(line) for line in open(argv[1])]
    strings = [c["source"] for c in cases if c["environment"] == "center" and len(c["parts"]) == 1
               and not c["isolate"] and "\\ce" not in c["source"] and "\\begin" not in c["source"]
               and "\\parbox" not in c["source"]][:100]
    assert len(strings) == 100, len(strings)
    scratch = Path(tempfile.mkdtemp(prefix="k3cost-", dir="/tmp"))
    before = load()
    try:
        rows = scene_rows(strings, repeat, scratch)
        meas = measure_rows(strings, scratch)
    finally:
        shutil.rmtree(scratch, ignore_errors=True)
    Path(argv[2]).write_text(json.dumps({"load_before": before,
                                         "load_after": load(), "scenes": rows, "measure": meas}, indent=1) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
