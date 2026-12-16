"""The oracle's shrinker (C3 V10, oracle step 2, 2026-12-13): delta debugging over a failing case's tree, keeping
its (row, message) signature (`run.signature` of the comparator's row: the key, and a failure's message), the one
pick.py chose it for. Each round plays every one-step reduction of the current case on both sides (`release.py`
under the pinned venv, `adapter.py` on the head) and takes the first, in the order below, whose row keeps the
signature; it stops when no reduction does. Reductions: drop a step of the
timeline; drop an item of a play; put a group's or a wrapper's member in its place; drop a group's member; drop a
pin; drop an option or a flag; the frame rate to 10 (V3's 2d: kept only where the kind holds); drop an object
from the setup; drop the foreground; the closing wait to 0. A reduction that would give a pin different times on
the two sides (`grammar.pin_problems`) is not tried.

On palladion-cpu, started through the gate script:
    python3 shrink.py --rows pick.jsonl --cases c.jsonl --head <tree>/python --adapter list --out shrunk.jsonl \
        --manim <venv python> --sdk-python "<tools/env> python3" --pld-ir <exe> [--keys differs,failure] [--max 20]
"""

from __future__ import annotations

import argparse
import copy
import json
import shlex
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import grammar  # noqa: E402
import run  # noqa: E402


def _children(n):
    if n["k"] == "group":
        return [("members", i) for i in range(len(n["members"]))]
    if n["k"] == "wrap":
        return [("member", None)]
    return []


def _get(n, step):
    f, i = step
    return n[f] if i is None else n[f][i]


def _set(n, step, v):
    f, i = step
    if i is None:
        n[f] = v
    else:
        n[f][i] = v


def _nodes(case):
    """(locator, node) for every node: a locator is (step index, item index, child steps...)."""
    out = []

    def walk(n, loc):
        out.append((loc, n))
        for c in _children(n):
            walk(_get(n, c), loc + (c,))
    for si, st in enumerate(case["timeline"]):
        for ii, n in enumerate(st.get("items", ())):
            walk(n, (si, ii))
    return out


def _at(case, loc):
    n = case["timeline"][loc[0]]["items"][loc[1]]
    for c in loc[2:]:
        n = _get(n, c)
    return n


def _replace(case, loc, v):
    c = copy.deepcopy(case)
    if len(loc) == 2:
        c["timeline"][loc[0]]["items"][loc[1]] = v
    else:
        _set(_at(c, loc[:-1]), loc[-1], v)
    return c


def reductions(case):
    out = []
    tl = case["timeline"]
    plays = [i for i, s in enumerate(tl) if s["op"] == "play"]
    for i in range(len(tl)):
        if tl[i]["op"] != "play" or len(plays) > 1:
            c = copy.deepcopy(case)
            del c["timeline"][i]
            out.append(c)
    for i in plays:
        for j in range(len(tl[i]["items"])) if len(tl[i]["items"]) > 1 else ():
            c = copy.deepcopy(case)
            del c["timeline"][i]["items"][j]
            out.append(c)
    nodes = _nodes(case)
    for loc, n in nodes:
        for ch in _children(n):
            out.append(_replace(case, loc, copy.deepcopy(_get(n, ch))))
    for loc, n in nodes:
        if n["k"] == "group" and len(n["members"]) > 1:
            for j in range(len(n["members"])):
                m = copy.deepcopy(n)
                del m["members"][j]
                out.append(_replace(case, loc, m))
    for loc, n in nodes:
        if n.get("pin"):
            m = copy.deepcopy(n)
            del m["pin"]
            out.append(_replace(case, loc, m))
    for i in plays:
        if tl[i].get("pin"):
            c = copy.deepcopy(case)
            c["timeline"][i]["pin"] = None
            out.append(c)
    for loc, n in nodes:
        for k in list(n.get("kw", {})):
            m = copy.deepcopy(n)
            del m["kw"][k]
            out.append(_replace(case, loc, m))
        if n.get("flags"):
            m = copy.deepcopy(n)
            del m["flags"]
            out.append(_replace(case, loc, m))
    if case["fps"] != 10:
        c = copy.deepcopy(case)
        c["fps"] = 10
        out.append(c)
    for si, st in enumerate(case.get("setup", [])):
        if st["op"] == "add_foreground":
            c = copy.deepcopy(case)
            del c["setup"][si]
            out.append(c)
        for o in st["objs"]:
            c = copy.deepcopy(case)
            c["setup"][si]["objs"] = [x for x in st["objs"] if x != o]
            out.append(c)
    if case.get("tail"):
        c = copy.deepcopy(case)
        c["tail"] = 0.0
        out.append(c)
    out = [grammar.normalize(c) for c in out]
    if not grammar.pin_problems(case):  # a reduction keeps the pins' meaning the same on both sides
        out = [c for c in out if not grammar.pin_problems(c)]
    return out


def evaluate(cands, a, tag):
    """Each candidate's comparator row, both sides played in one batch."""
    with tempfile.TemporaryDirectory(dir=a.scratch) as d:
        cp, rp, sp = Path(d) / "c.jsonl", Path(d) / "r.jsonl", Path(d) / "s.jsonl"
        for i, c in enumerate(cands):
            c["id"] = f"{tag}.{i}"
        cp.write_text("".join(json.dumps(c) + "\n" for c in cands))
        subprocess.run([a.manim, "-I", "-W", "ignore", str(HERE / "release.py"), "--cases", str(cp), "--out", str(rp),
                        "--workers", str(a.workers)], check=True, capture_output=True)
        cmd = shlex.split(a.sdk_python) + ["-W", "ignore", str(HERE / "adapter.py"), "--head", a.head, "--adapter",
                                           a.adapter, "--cases", str(cp), "--out", str(sp), "--workers", str(a.workers),
                                           "--clock", a.clock]
        if a.pld_ir:
            cmd += ["--pld-ir", a.pld_ir]
        subprocess.run(cmd, check=True, capture_output=True)
        return run.compare_files(cp, rp, sp, a.adapter)


def size(case):
    return len(json.dumps(case))


def shrink(case, want, a, evaluate=evaluate):
    """The smallest case reached whose row keeps the signature `want` (`run.signature`), and the rounds taken.
    `evaluate(cands, a, tag)` gives each candidate's row."""
    cur, rounds = copy.deepcopy(case), 0
    while rounds < a.max:
        cands = [c for c in reductions(cur) if size(c) < size(cur) or c["fps"] < cur["fps"] or
                 c.get("tail", 0) < cur.get("tail", 0)]
        if not cands:
            break
        rows = evaluate(cands, a, f"{case['id']}~{rounds}")
        keep = next((c for c, r in zip(cands, rows) if run.signature(r) == want), None)
        if keep is None:
            break
        cur, rounds = keep, rounds + 1
    cur["id"] = f"{case['id']}~shrunk"
    return cur, rounds


def main():
    ap = argparse.ArgumentParser()
    for k in ("--rows", "--cases", "--head", "--out", "--manim", "--sdk-python"):
        ap.add_argument(k, required=True)
    ap.add_argument("--adapter", choices=("list", "spans"), required=True)
    ap.add_argument("--pld-ir")
    ap.add_argument("--clock", choices=("exact", "manim", "auto"), default="auto",
                    help="the clock the rows were recorded on (each SDK record's `clock`); auto: adapter.py's default")
    ap.add_argument("--workers", type=int, default=16)
    ap.add_argument("--keys", default="differs,failure")
    ap.add_argument("--max", type=int, default=25)
    ap.add_argument("--limit", type=int, default=0, help="shrink at most this many cases (0: all)")
    ap.add_argument("--scratch", default=None)
    a = ap.parse_args()
    cases = {json.loads(line)["id"]: json.loads(line) for line in open(a.cases) if line.strip()}
    kinds = tuple(a.keys.split(","))
    rows = [json.loads(line) for line in open(a.rows) if line.strip()]
    rows = [r for r in rows if r["row"] in kinds]
    if a.limit:
        rows = rows[:a.limit]
    with open(a.out, "w") as f:
        for r in rows:
            want = r.get("pick_key") or run.signature(r)  # pick.py's rows carry it; a rows file's, recomputed
            small, n = shrink(cases[r["id"]], want, a)
            (final,) = evaluate([copy.deepcopy(small)], a, small["id"])
            small["id"] = f"{r['id']}~shrunk"
            f.write(json.dumps({"from": r["id"], "key": r["key"], "pick_key": want, "rounds": n, "case": small,
                                "row": final}) + "\n")
            f.flush()
            print(json.dumps({"from": r["id"], "key": r["key"], "rounds": n, "size": [size(cases[r["id"]]), size(small)],
                              "kept": run.signature(final) == want}))


if __name__ == "__main__":
    main()
