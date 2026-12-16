"""What baking costs a scene whose updaters trace today: each scene of `scenes/` built traced
(its updaters as step clips) and forced through the Python stepped bake (`bake.forced`,
`record`, `provide`, then the playing compile), the Python compile and the `pld-ir build`
timed apart and together, and the package size of each. A scene is timed only after its two
packages evaluate equal frame by frame (`pld-ir evaluate`), up to its declared
`NAMED_DIFFERENCES`; a scene the bake refuses is listed with its code, untimed.

The timed part runs under the machine's measurement lock (tools/measure), with the load average
recorded beside it; traced and forced alternate within a run, so load drifts alike on both,
and each figure is the median of `--runs` runs. `--check` builds and parity-checks each scene
once, untimed and without the lock. From a checkout root, inside tools/env, with a release
build:

    python3 perf/workloads/updater_bake/measure.py --pld-ir build/release/cpp/ir/pld-ir [--check] [scene ...]
"""

from __future__ import annotations

import argparse
import importlib.util
import json
import os
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
import traceback
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
SCENES = Path(__file__).with_name("scenes")
sys.path.insert(0, str(ROOT / "python"))

from palladion.animation import bake  # noqa: E402
from palladion.animation.updaters import UpdaterRefused  # noqa: E402
from palladion.ir.diagnostics import DiagnosticError  # noqa: E402

REFUSALS = (UpdaterRefused, DiagnosticError, NotImplementedError)
CODE = re.compile(r"\b[A-Z][A-Z0-9]*(?:_[A-Z0-9]+)+\b")


# -- the scenes ------------------------------------------------------------------------------

def load(names: list[str]) -> list:
    paths = sorted(p for p in SCENES.glob("*.py") if not p.name.startswith("_"))
    if names:
        known = {p.stem: p for p in paths}
        missing = [n for n in names if n not in known]
        if missing:
            raise SystemExit(f"no scene {', '.join(missing)} in {SCENES}")
        paths = [known[n] for n in names]
    mods = []
    for p in paths:
        spec = importlib.util.spec_from_file_location(f"updater_bake_scene_{p.stem}", p)
        m = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(m)
        for attr in ("make", "CLASS", "Y_ROWS", "SOURCE", "NAMED_DIFFERENCES"):
            if not hasattr(m, attr):
                raise SystemExit(f"{p.name} lacks {attr} (README: adding a scene)")
        if m.CLASS not in CLASSES:
            raise SystemExit(f"{p.name}: CLASS is one of {', '.join(CLASSES)}, got {m.CLASS!r}")
        if (m.CLASS in ("b-served", "b-refused")) != bool(m.Y_ROWS):
            raise SystemExit(f"{p.name}: Y_ROWS names the stage rows a b-scene's reads land on (or, for "
                             f"b-refused, the read off the table), and is empty otherwise")
        m.CAUSES = list(getattr(m, "CAUSES", []))  # optional: named causes priced across classes
        m.STEM = p.stem
        m.DECLARED = [declared(p.name, d) for d in m.NAMED_DIFFERENCES]
        mods.append(m)
    return mods


# A scene's class under the narrowed allow-list (README: the four classes).
CLASSES = ("a", "b-served", "b-refused", "c")


def declared(where: str, d) -> dict:
    """A named difference: {"key", "property", "frames", "named"}. `key` is a node's own key (it must name one node of the compared scene), or its key
    path from the root as a list when one key sits under several parents; `property` is
    a schema name or one of the record's own fields (`world`, `geometry`, `inherited_visible`,
    `inherited_opacity`); `frames` a list of frame indices or "a:b" (half-open); `named` which
    documented named difference it is (the document and section)."""
    if not isinstance(d, dict) or set(d) != {"key", "property", "frames", "named"} or not d["named"]:
        raise SystemExit(f"{where}: a named difference is {{'key', 'property', 'frames', 'named'}}, got {d!r}")
    f = d["frames"]
    if isinstance(f, str):
        a, b = (int(x) for x in f.split(":"))
        frames = set(range(a, b))
    else:
        frames = {int(x) for x in f}
    return dict(d, frames=frames)


# -- the two compiles ------------------------------------------------------------------------

def refusal(e: BaseException) -> dict:
    text = str(e).replace(f"{ROOT}/", "")  # the scene's path from the checkout root, not the machine's
    if isinstance(e, DiagnosticError):
        code = e.code
    else:
        m = CODE.search(text)
        code = m.group(0) if m else text.split(". ")[0]
    out = {"code": code, "exception": type(e).__name__, "message": text}
    if hasattr(e, "clause"):
        out["clause"] = e.clause
    return out


def traced(mod) -> tuple[bytes, float]:
    s = mod.make()
    bake.seed_generators(f"scene:{mod.STEM}")
    t = time.perf_counter()
    wire = s.to_wire()
    return wire, time.perf_counter() - t


def forced(mod) -> tuple[bytes, float, float, int]:
    """The bake's two compiles in one process (`baked()` of the bake's tests); the compile's
    time includes `record`, the loop, which is the bake's cost."""
    s = mod.make()
    bake.seed_generators(f"scene:{mod.STEM}")
    with bake.forced(s):
        t0 = time.perf_counter()
        samples = bake.record(s)
        t1 = time.perf_counter()
        bake.provide(s, samples)
        wire = s.to_wire()
        t2 = time.perf_counter()
    return wire, t2 - t0, t1 - t0, len(samples.tracks)


def counted(mod, fn) -> tuple:
    """`fn(mod)` run once with every call into the scene's own file counted (its updaters, the
    helpers they call; not `make`): the author-Python calls a build makes, untimed (the profile hook
    slows the run, so no timing row is taken under it)."""
    path = os.path.realpath(mod.__file__)
    n = 0

    def hook(frame, event, _arg):
        nonlocal n
        if event == "call" and frame.f_code.co_name not in ("make", "<module>") \
                and os.path.realpath(frame.f_code.co_filename) == path:
            n += 1

    sys.setprofile(hook)
    try:
        out = fn(mod)
    finally:
        sys.setprofile(None)
    return out, n


def build(pld_ir: str, wire: bytes, path: Path) -> float:
    path.with_suffix(".wire").write_bytes(wire)
    t = time.perf_counter()
    r = subprocess.run([pld_ir, "build", str(path.with_suffix(".wire")), "-o", str(path)], capture_output=True,
                       text=True)
    took = time.perf_counter() - t
    if r.returncode:
        raise BuildFailed(r.stderr.strip())
    return took


class BuildFailed(Exception):
    pass


# -- parity ----------------------------------------------------------------------------------

def evaluated(pld_ir: str, package: Path) -> tuple[list, list]:
    dump = json.loads(subprocess.run([pld_ir, "dump", str(package)], capture_output=True, text=True,
                                     check=True).stdout)
    out = subprocess.run([pld_ir, "evaluate", str(package)], capture_output=True, text=True)
    if out.returncode:
        raise BuildFailed(f"pld-ir evaluate: {out.stderr.strip()}")
    return dump["composition"]["nodes"], [json.loads(line)["nodes"] for line in out.stdout.splitlines()]


class Ident:
    """The nodes of one package under their identities. A keyed node is identified by its IR id
    (`("id", id)`), which hashes the parent's id with the node's key, so it names the same node in
    both packages whatever else differs, and one key under two parents is two nodes. An unkeyed
    node is `("index", i)`, its index among the composition's nodes, meaningful across the two
    packages only when their node lists have the same shape. `path[label]` is the node's key path
    from the root as tuples `("key", k)` / `("index", i)`, for reports and declarations only;
    `parent` in the dump is a composition index (-1 for a root), lower than the node's own."""

    def __init__(self, nodes: list):
        self.rec: dict = {}   # label -> the node's id as the evaluate output keys it
        self.path: dict = {}  # label -> key path
        paths: list = []
        for i, n in enumerate(nodes):
            seg = ("key", n["key"]) if "key" in n else ("index", i)
            paths.append((paths[n["parent"]] if n["parent"] >= 0 else ()) + (seg,))
            # Binding (C3): an identity mismatch must fail parity as a missing or extra node, never
            # pass silently. The id folds in every ancestor, an unkeyed one by its type and ordinal
            # among unkeyed siblings, so a structural change above a keyed node changes its id and
            # surfaces in `compare` as "node missing" on both sides; it is never matched by key.
            lab = ("id", str(n["id"])) if "key" in n else ("index", i)
            if lab in self.rec:
                raise BuildFailed(f"ambiguous node identity: {shown(paths[i])} names two nodes (siblings "
                                  f"under one parent share a key), so a difference on one cannot be told "
                                  f"from the other")
            self.rec[lab], self.path[lab] = str(n["id"]), paths[i]

    def keyed(self) -> set:
        return {k for k in self.rec if k[0] == "id"}


def shown(path: tuple) -> list:
    """A key path as the report prints it, and a declaration names it: a keyed segment as its key,
    an unkeyed one as {"index": i}."""
    return [v if tag == "key" else {"index": v} for tag, v in path]


# The evaluate record's own fields, named in a declared difference and in the report: `visible`
# and `opacity` there are the values inherited down the tree, so they are `inherited_visible` and
# `inherited_opacity`, apart from a node's own schema properties of the same names.
RECORD_FIELDS = {"world": "world", "visible": "inherited_visible", "opacity": "inherited_opacity",
                 "geometry": "geometry"}
RECORD_NAMES = set(RECORD_FIELDS.values())


def fields(rec: dict) -> dict:
    """A record's comparable values under two distinct namespaces: ("record", name) for the
    record's own fields (inherited values included) and ("property", name) for its properties."""
    out = {("record", RECORD_FIELDS.get(k, k)): v for k, v in rec.items() if k != "properties"}
    out.update({("property", k): v for k, v in rec.get("properties", {}).items()})
    return out


def field_name(f: tuple) -> str:
    return f[1]


def resolve_declared(declared: list, ident: Ident, compared: list) -> list:
    """Each declaration's node: a list is a key path (`shown`'s form) and names the one node with
    that path; a string is a bare key and must name exactly one compared node, else it is refused
    by name, to be given as a path. Returns, per declaration, the label it names (None if it names
    no compared node, which then shows as stale)."""
    out = []
    for d in declared:
        key = d["key"]
        hits = [lab for lab in compared if (shown(ident.path[lab]) == key if isinstance(key, list)
                                            else ident.path[lab][-1] == ("key", key))]
        if len(hits) > 1:
            raise BuildFailed(f"declared key {key!r} names {len(hits)} nodes "
                              f"({[shown(ident.path[h]) for h in hits]}): declare it by its key path, a list")
        out.append(hits[0] if hits else None)
    return out


def parity(pld_ir: str, tp: Path, bp: Path, declared: list) -> dict:
    return compare(*evaluated(pld_ir, tp), *evaluated(pld_ir, bp), declared)


def compare(tn: list, tf: list, bn: list, bf: list, declared: list) -> dict:
    """Traced and baked evaluated equal, bit for bit as the hex floats come out: same frame
    count, and every compared node at every frame the same world matrix, inherited visibility
    and opacity, geometry and properties (a node's own `visible` and `opacity` properties are
    compared apart from the inherited values). Keyed nodes are always compared, each under its
    IR id (so under its parent's identity, and whatever its ancestors' keys); the unkeyed ones by
    their index when the two composition node lists have the same shape. `tn`/`bn` are the
    composition nodes, `tf`/`bf` the per-frame node records of `evaluated`."""
    report: dict = {"frames": [len(tf), len(bf)]}
    if len(tf) != len(bf):
        report["failures"] = [{"what": "frame count", "traced": len(tf), "baked": len(bf)}]
        return report
    shape = [(n.get("key"), n["parent"]) for n in tn] == [(n.get("key"), n["parent"]) for n in bn]
    ti, bi = Ident(tn), Ident(bn)
    compared = sorted(ti.rec.keys() & bi.rec.keys() if shape else ti.keyed() & bi.keyed())
    failures = [{"what": "node missing", "node": shown((ti if k in ti.rec else bi).path[k]),
                 "in": "baked" if k in ti.rec else "traced"}
                for k in sorted(ti.keyed() ^ bi.keyed())]
    if not shape:
        report["note"] = "the composition node lists differ in shape: only keyed nodes compared"
    named = resolve_declared(declared, ti, compared)
    diffs: dict = {}  # (node, field) -> frames, first values
    for k in range(len(tf)):
        for lab in compared:
            a, b = fields(tf[k][ti.rec[lab]]), fields(bf[k][bi.rec[lab]])
            for f in sorted(a.keys() | b.keys()):
                if a.get(f) != b.get(f):
                    d = diffs.setdefault((lab, f), {"frames": [], "traced": a.get(f), "baked": b.get(f)})
                    d["frames"].append(k)
    used = [set() for _ in declared]
    for (lab, f), d in sorted(diffs.items()):
        loose = []
        for k in d["frames"]:
            hits = [i for i, n in enumerate(declared) if named[i] == lab and n["property"] == f[1]
                    and (f[0] == "record") == (n["property"] in RECORD_NAMES) and k in n["frames"]]
            for i in hits:
                used[i].add(k)
            if not hits:
                loose.append(k)
        if loose:
            failures.append({"what": "differs", "node": shown(ti.path[lab]), "property": field_name(f),
                             "frames": loose,
                             "first": {"frame": loose[0], **({"traced": d["traced"], "baked": d["baked"]}
                                                             if loose[0] == d["frames"][0] else {})}})
    report["declared_seen"] = [{"key": n["key"], "property": n["property"], "named": n["named"],
                                "frames": sorted(u)} for n, u in zip(declared, used) if u]
    stale = [{"key": n["key"], "property": n["property"], "named": n["named"],
              "frames_without_difference": sorted(n["frames"] - u)} for n, u in zip(declared, used) if n["frames"] - u]
    if stale:
        report["stale_declarations"] = stale
    if failures:
        report["failures"] = failures
    return report


def check(pld_ir: str, mod, out: Path) -> dict:
    """One scene once: its two packages, or why it has none, and their parity."""
    row = {"scene": mod.STEM, "class": mod.CLASS, "y_rows": list(mod.Y_ROWS), "causes": mod.CAUSES,
           "source": mod.SOURCE}
    tp, bp = out / f"{mod.STEM}.traced.pldn", out / f"{mod.STEM}.baked.pldn"
    try:
        (wire, _), row["calls_traced"] = counted(mod, traced)
    except DiagnosticError as e:
        if e.code == "BAKE_NEEDS_RUNNER":  # head 1 refuses an updater: a bake scene already
            return dict(row, status="already_bake", refusal=refusal(e))
        return dict(row, status="traced_refused", refusal=refusal(e))
    except REFUSALS as e:
        return dict(row, status="traced_refused", refusal=refusal(e))
    try:
        (bwire, _, _, tracks), row["calls_baked"] = counted(mod, forced)
    except REFUSALS as e:
        return dict(row, status="bake_refused", refusal=refusal(e))
    row["tracks"] = tracks
    try:
        build(pld_ir, wire, tp)
        build(pld_ir, bwire, bp)
        p = parity(pld_ir, tp, bp, mod.DECLARED)
    except BuildFailed as e:
        return dict(row, status="build_failed", stderr=str(e))
    row.update(parity=p, traced_bytes=tp.stat().st_size, baked_bytes=bp.stat().st_size)
    row["status"] = "parity_failed" if "failures" in p else "parity_ok"
    return row


def guarded(pld_ir: str, mod, out: Path) -> dict:
    try:
        return check(pld_ir, mod, out)
    except Exception as e:  # noqa: BLE001: one scene's fault is its row, not the run's end
        return {"scene": mod.STEM, "class": mod.CLASS, "y_rows": list(mod.Y_ROWS), "causes": mod.CAUSES,
                "status": "error",
                "error": "".join(traceback.format_exception_only(type(e), e)).strip(),
                "trace": traceback.format_exc().splitlines()[-6:]}


# -- the summary -----------------------------------------------------------------------------

def summary(results: list, rows: list | None) -> dict:
    by = {c: [r for r in results if r["class"] == c] for c in CLASSES}
    code = lambda r: {"scene": r["scene"], "code": r["refusal"]["code"]}  # noqa: E731
    out = {
        "scenes": len(results),
        "by_class": {c: len(v) for c, v in by.items()},
        # (a) moves to the bake under M1: a refusal here is a loss the narrowing would cause now.
        "a_bake_refusals": [code(r) for r in by["a"] if r["status"] == "bake_refused"],
        # (b-served) builds under the stage once it lands; M1's bake refusing it is expected.
        "b_served_rows": [{"scene": r["scene"], "rows": r["y_rows"]} for r in by["b-served"]],
        # (b-refused): a read off the stage's table; the loss that goes to the owner if not empty.
        "b_refused_off_table": [{"scene": r["scene"], "read": r["y_rows"]} for r in by["b-refused"]],
        # A named cause (e.g. "author override via super()") counted within each class it falls in.
        "by_cause": {c: {k: [r["scene"] for r in results if c in r.get("causes", []) and r["class"] == k]
                         for k in CLASSES}
                     for c in sorted({c for r in results for c in r.get("causes", [])})},
        "already_bake": [r["scene"] for r in results if r["status"] == "already_bake"],
        "parity_failures": [r["scene"] for r in results if r["status"] == "parity_failed"],
        "other_failures": [{"scene": r["scene"], "status": r["status"]} for r in results
                           if r["status"] in ("traced_refused", "build_failed", "error")],
        "stale_declarations": [r["scene"] for r in results if r.get("parity", {}).get("stale_declarations")],
    }
    if rows is not None:
        timed = [r for r in rows if r["class"] == "a"]  # the M1 cost: only (a) bakes under M1 as it will
        if timed:
            delta = [(r["forced_total_s"] - r["traced_total_s"], r["scene"]) for r in timed]
            ratio = [(r["forced_total_s"] / r["traced_total_s"], r["scene"]) for r in timed]
            out["a_build_cost"] = {
                "scenes": len(timed),
                "median_forced_minus_traced_s": statistics.median(d for d, _ in delta),
                "worst_forced_minus_traced_s": dict(zip(("s", "scene"), max(delta))),
                "median_ratio": statistics.median(x for x, _ in ratio),
                "worst_ratio": dict(zip(("ratio", "scene"), max(ratio))),
            }
    return out


def quiet(below: float, wait_s: int) -> float:
    """Wait (inside the lock) for the one-minute load to fall below `below`; the seconds waited.
    Exits 3 naming the load if it does not within `wait_s`: a row timed above it is not taken."""
    t = time.monotonic()
    while os.getloadavg()[0] >= below:
        if time.monotonic() - t > wait_s:
            print(f"updater_bake: one-minute load {os.getloadavg()[0]:.2f} stayed at or above {below} "
                  f"for {wait_s} s; nothing timed", file=sys.stderr)
            sys.exit(3)
        time.sleep(5)
    return time.monotonic() - t


def exit_code(sm: dict, pld_ir: str) -> int:
    """0 when every scene built both ways and passed parity (`bake_refused` and `already_bake` are
    findings of the workload, not failures); 1 on a parity failure, a failed build or an unexpected
    exception, also in a timed recompile (no timing row is printed then); 2 when the pld-ir executable is missing. The JSON is printed first either way."""
    if shutil.which(pld_ir) is None:
        print(f"updater_bake: --pld-ir {pld_ir} is not an executable", file=sys.stderr)
        return 2
    if sm["parity_failures"] or sm["other_failures"] or sm.get("timed_failures"):
        print(f"updater_bake: parity failures {sm['parity_failures']}, other failures "
              f"{[f['scene'] for f in sm['other_failures']]}, timed failures "
              f"{[f['scene'] for f in sm.get('timed_failures', [])]}", file=sys.stderr)
        return 1
    return 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--pld-ir", required=True)
    ap.add_argument("--runs", type=int, default=5)
    ap.add_argument("--check", action="store_true", help="build and parity-check each scene once, untimed")
    ap.add_argument("--timed", action="store_true", help="the inner entry, which tools/measure runs; not for direct use")
    ap.add_argument("--quiet-load", type=float, default=4.0,
                    help="the timed part starts once the one-minute load is below this, and records it")
    ap.add_argument("--quiet-wait", type=int, default=900, help="seconds to wait for --quiet-load before giving up")
    ap.add_argument("scenes", nargs="*", help="scene module stems (default: every scene)")
    a = ap.parse_args()
    if not a.check and not a.timed:  # the outer invocation: the timed part under the measurement lock
        measure = str(ROOT / "tools" / "measure")
        os.execv(measure, [measure, sys.executable, *sys.argv, "--timed"])
    mods = load(a.scenes)
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)
        results = [guarded(a.pld_ir, m, out) for m in mods]  # parity first: no row without it
        if a.check:
            sm = summary(results, None)
            print(json.dumps({"results": results, "summary": sm}, indent=1))
            return exit_code(sm, a.pld_ir)
        ok = [(m, r) for m, r in zip(mods, results) if r["status"] == "parity_ok"]
        waited = quiet(a.quiet_load, a.quiet_wait) if ok else 0.0  # nothing to time: no wait for a quiet machine
        load_before = os.getloadavg()
        t = {m.STEM: {k: [] for k in ("tc", "tb", "fc", "fr", "fb")} for m, _ in ok}
        failed = None
        try:
            for _ in range(a.runs):
                for m, _r in ok:
                    x = t[m.STEM]
                    cur = m.STEM
                    wire, c = traced(m)
                    x["tc"].append(c)
                    x["tb"].append(build(a.pld_ir, wire, out / f"{m.STEM}.traced.pldn"))
                    wire, c, rec, _n = forced(m)
                    x["fc"].append(c)
                    x["fr"].append(rec)
                    x["fb"].append(build(a.pld_ir, wire, out / f"{m.STEM}.baked.pldn"))
        except Exception as e:  # noqa: BLE001: a timed recompile that fails voids the timing, not the report
            failed = {"scene": cur, "error": "".join(traceback.format_exception_only(type(e), e)).strip(),
                      "trace": traceback.format_exc().splitlines()[-6:]}
        load_after = os.getloadavg()
        med = statistics.median
        rows = []
        for m, r in ([] if failed else ok):
            x = t[m.STEM]
            tc, tb, fc, fr, fb = (med(x[k]) for k in ("tc", "tb", "fc", "fr", "fb"))
            tt = med(c + b for c, b in zip(x["tc"], x["tb"]))
            ft = med(c + b for c, b in zip(x["fc"], x["fb"]))
            rows.append({"scene": m.STEM, "class": r["class"], "tracks": r["tracks"],
                         "calls_traced": r["calls_traced"], "calls_baked": r["calls_baked"],
                         "traced_compile_s": tc, "traced_build_s": tb, "traced_total_s": tt,
                         "forced_compile_s": fc, "forced_record_s": fr, "forced_build_s": fb, "forced_total_s": ft,
                         "forced_minus_traced_s": ft - tt, "ratio": ft / tt if tt else None,
                         "traced_bytes": r["traced_bytes"], "baked_bytes": r["baked_bytes"],
                         "declared_differences": r["parity"].get("declared_seen", [])})
        sm = summary(results, rows if not failed else None)
        sm["timed_failures"] = [failed] if failed else []  # no timing row is taken from a run that failed
        print(json.dumps({"quiet_load": a.quiet_load, "waited_s": waited, "loadavg_before": load_before, "loadavg_after": load_after, "cpus": os.cpu_count(),
                          "runs": a.runs, "rows": rows, "results": results, "summary": sm},
                         indent=1))
    return exit_code(sm, a.pld_ir)


if __name__ == "__main__":
    sys.exit(main())
