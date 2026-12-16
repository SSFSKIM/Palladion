"""The visibility sample: one refused case built with its class's refusal switched off
(`switch.Switch`, a harness monkeypatch), then read against the release at value level.

Usage: admit.py JOBS.jsonl OUT.jsonl   (each job: {"pop", "case", "family", "sites": [[file, line], ...],
                                         "qualnames": {"file:line": qualname}})
Per job: the bypasses taken, the refusal that stands after (if any), and the measure:
max error in px at 1080p (135 px per unit) on exactly-defined values, frames over 1 px,
presence frames that differ, and what the record cannot read (style)."""
from __future__ import annotations

import json
import os
import sys
import tempfile
import time
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import common  # noqa: E402
import populations  # noqa: E402
from switch import Switch  # noqa: E402

PX = 1080 / 8.0
ROUNDS = 6 if not os.environ.get("ADMIT_STACK") else 12
NO_STACK = ("idiom", "waits-for-v3", "updater-admission-clause-2", "updater-refused:_Loop._calls", "diagnostic:BAKE_MAKES",
            "other:TypesetMeasureError")


def family(w: dict) -> str:
    t, f = w.get("type"), w.get("file") or ""
    if t == "Inadmissible":
        return f"updater-admission-clause-{w.get('clause')}"
    if t == "UpdaterRefused":
        return f"updater-refused:{w.get('qualname')}"
    if t and t.startswith("WaitsForV3"):
        return f"waits-for-v3:{w.get('seam') or t}"
    if w.get("code"):
        return "idiom" if w["code"] == "MANIM_IDIOM" else f"diagnostic:{w['code']}"
    if t == "IdiomError" or f.startswith("palladion/compat/"):
        return "idiom"
    if t in ("OwnerRefused", "ModelStopped", "OrderRefused", "Unmodelled", "ManimRaises"):
        return f"scene-list:{t}"
    if t in ("NotImplementedError", "_ZRefused", "_NotAFrameMethod") or (t or "").startswith("WaitsFor"):
        return f"not-implemented:{f}"
    if w.get("outcome") == "rejected":
        return f"engine:{(w.get('codes') or ['?'])[0]}"
    return f"other:{t}@{f}::{w.get('qualname')}"


def _build_admitted(make, sites, qualnames, fam, notes):
    """Builds under the switch, widening it to a further raise site of the same family up to ROUNDS
    times. Returns (scene, wire) or raises the refusal that stands (annotated)."""
    sites = [tuple(s) for s in sites]
    log = []
    for _ in range(ROUNDS):
        sw = Switch(sites, qualnames)
        notes["unswitchable"] = sw.unswitchable
        try:
            with sw:
                s, wire = common.wire_of(make, notes)
            log += sw.log
            notes["bypasses"] = log
            notes["sites"] = sites
            return s, wire
        except Exception as e:  # noqa: BLE001
            log += sw.log
            w = common.where(e)
            w["outcome"] = "refused" if w["deliberate"] else "fails"
            site = (w.get("file"), w.get("line"))
            if w["deliberate"] and family(w) == fam and site not in sites:
                sites.append(site)
                qualnames[f"{site[0]}:{site[1]}"] = w.get("qualname")
                continue
            other = family(w)
            stacked = notes.setdefault("stacked", [])
            if (os.environ.get("ADMIT_STACK") and w["deliberate"] and other != fam and site not in sites
                    and not other.startswith(NO_STACK) and len({x[0] for x in stacked}) < 3):
                # the stacked pass: a further refusal of another family is admitted too, and named
                stacked.append((other, site))
                sites.append(site)
                qualnames[f"{site[0]}:{site[1]}"] = w.get("qualname")
                continue
            notes["bypasses"], notes["sites"] = log, sites
            e.admit_where = w
            raise


# -- readers per population -------------------------------------------------------------------

def _evaluate(wire, tmp):
    ok, got = common.engine_build(wire, tmp)
    if not ok:
        raise RuntimeError("engine:" + ",".join(got["codes"]) + " " + got["tail"][-200:])
    import subprocess
    dump = json.loads(subprocess.run([common.PLD_IR, "dump", str(got)], capture_output=True, text=True,
                                     check=True).stdout)
    ev = subprocess.run([common.PLD_IR, "evaluate", str(got)], capture_output=True, text=True, check=True).stdout
    return got, dump, [json.loads(line)["nodes"] for line in ev.splitlines()]


def measure_grid(cid, job, notes, tmp):
    from palladion.animation.tests import release_grid
    from palladion.mobject import STROKE_WIDTH_UNIT
    rp = release_grid.grid()
    stem, i = cid.split("/")
    case = list(rp.cases(stem))[int(i)]
    holder = {}

    def make():
        s, objs = release_grid.build_scene(rp, case)
        holder["off"] = {k: h.get_x() - float(h.node.base("translation")[0]) for k, h in objs.items()}
        return s

    s, wire = _build_admitted(make, job["sites"], job.get("qualnames", {}), job["family"], notes)
    _pkg, dump, frames = _evaluate(wire, tmp)
    ids = {n["key"]: str(n["id"]) for n in dump["composition"]["nodes"] if "key" in n}
    off = holder["off"]
    written = {"argument": "w"}.get(case["write"], "x")
    num = release_grid._num
    rel = rp.rows(case)
    n = min(len(rel), len(frames))
    geo, style, dx = [], [], []
    for k in range(n):
        props = frames[k][ids[written]]["properties"]
        g = [abs(num(frames[k][ids["y"]]["properties"]["translation"][0]) + off["y"] - rel[k].y_x) * PX]
        if case["write"] == "stroke":
            style.append(abs(num(props["stroke_width"][0]) / STROKE_WIDTH_UNIT - rel[k].value))
        else:
            dx.append((num(props["translation"][0]) + off[written] - rel[k].value) * PX)
            g.append(abs(dx[-1]))
        geo.append(max(g))
    return {"read": "x-centre of the written object and of y per frame (release_grid's record); "
                    + ("stroke width per frame is style" if case["write"] == "stroke" else ""),
            "frames": [len(rel), len(frames)], "max_px": max(geo) if geo else None,
            "frames_over_1px": sum(1 for g in geo if g > 1) + abs(len(frames) - len(rel) - 1),
            "style_max_stroke_width_diff": max(style) if style else None,
            "frame_count_differs": len(frames) != len(rel) + 1, "signed_dx_px": _spread(dx)}


def measure_updater_calls(cid, job, notes, tmp):
    from palladion.animation.tests import test_bake_parity as BP
    from palladion.animation.tests import golden
    from palladion.animation.tests.test_schedule_golden import BUILDS, CASES, _decode
    build = dict((n, b) for n, b, _w in BUILDS)[cid]
    if cid.startswith("follower: "):  # as test_bake_parity: the release generator's writes, not the calls copy's
        class _Row9:  # `_built` reads the builder's file for its row function's locals
            __code__ = BP.row9.__code__

            def __call__(self, v=cid.partition(": ")[2]):
                return BP.row9(v)
        build = _Row9()
    holder = {}

    case = CASES[cid]
    state = case["state"]

    def make():
        s, objects = BP._built(build)
        holder["objects"] = objects
        holder["keys"] = BP._keyed(objects, [n for n in state["objects"] if n.lower() in objects])
        return s

    s, wire = _build_admitted(make, job["sites"], job.get("qualnames", {}), job["family"], notes)
    objects, keys = holder["objects"], holder["keys"]
    missing = sorted(n for n in state["objects"] if n.lower() not in objects)

    class _Ev(golden.Evaluated):
        def __init__(self):
            import subprocess
            from palladion.animation.tests.golden import container
            self.package, dump, self.frames = _evaluate(wire, tmp)
            self.ids = {n["key"]: str(n["id"]) for n in dump["composition"]["nodes"] if "key" in n}
            self.nodes = dump["composition"]["nodes"]
            self.resources = {h.hex(): data for h, data in container.read(self.package.read_bytes()).resources}

    ev = _Ev()
    phases, frames = state["phase"], _decode(state["frame"])
    worst, over, presence, style, nf, dx = 0.0, set(), 0, 0.0, len(ev.frames), []
    for n, rows in state["objects"].items():
        if n.lower() not in objects:
            continue
        want_rows = np.array(_decode(rows))
        for i, (phase, f) in enumerate(zip(phases, frames, strict=True)):
            if phase != "frame" or int(f) >= nf:
                continue
            want, got = want_rows[i], BP._state(ev, keys[n], int(f))
            if (want[14] == 1.0) != (got[14] == 1.0):
                presence += 1
                over.add(int(f))
                continue
            if want[14] != 1.0:
                continue
            dx.append(float(got[0] - want[0]) * PX)
            d = np.abs(got[[0, 1, 3, 4]] - want[[0, 1, 3, 4]]) * PX
            d = np.nan_to_num(d, nan=1e9)
            worst = max(worst, float(d.max()))
            if d.max() > 1:
                over.add(int(f))
            sd = np.abs(got[5:14] - want[5:14])
            style = max(style, float(np.nan_to_num(sd, nan=1e9).max()))
    want_n = int(max(frames)) + 1 if len(frames) else 0
    return {"read": "per watched object per frame: centre x, y, width, height (px) and drawn (golden updater_calls)",
            "missing_objects": missing, "frames": [want_n, nf], "max_px": worst, "frames_over_1px": len(over),
            "presence_frames_differ": presence, "style_max_diff": style, "frame_count_differs": want_n != nf,
            "signed_dx_px": _spread(dx)}


def _spread(v):
    """Signed SDK-minus-release x offsets in px: count, median, min, max (finite values only)."""
    a = np.array([x for x in v if np.isfinite(x) and abs(x) < 1e6])
    if not len(a):
        return None
    return {"n": int(len(a)), "median": float(np.median(a)), "min": float(a.min()), "max": float(a.max())}


def _presence_frames(got, want):
    bad = order = 0
    for g, w in zip(got, want):
        if g != w:
            if sorted(g) == sorted(w):
                order += 1
            else:
                bad += 1
    return bad, order


def measure_scenelist(cid, job, notes, tmp, pop):
    from palladion.timeline.tests import listdiff as LD
    case = populations._sl_cases(pop)[cid]
    s, wire = _build_admitted(lambda: LD.scene_of(case), job["sites"], job.get("qualnames", {}), job["family"], notes)
    ok, got = common.engine_build(wire, tmp)
    if not ok:
        raise RuntimeError("engine:" + ",".join(got["codes"]))
    holders: list = []
    bounds = LD.compare(case, s, wire, holders)
    kinds = [LD.kind_of(g, w) for _, _, _, w, g in bounds]
    return {"read": "presence and paint order of the case's shapes at each play's start and the end (the "
                    "pinned release's recorded scene lists); no geometry is recorded",
            "boundaries": len(bounds), "presence_boundaries_differ": kinds.count("presence"),
            "order_boundaries_differ": kinds.count("order"),
            "differ": [(k, kind, f, w, g) for (k, kind, f, w, g), kd in zip(bounds, kinds) if kd != "match"][:6]}


def _list_reading(adapter, case, wire):
    """`adapter.list_side`'s reading after its compile and build, of a given wire."""
    from palladion.timeline.tests import listdiff as LD
    from palladion.timeline.tests.wiremodel import Model
    out = {"sdk": "compiled"}
    try:
        model = Model(wire)
        read = LD.Read(model, adapter._spans(wire, model, case))
        end = read.end()
        out["frames"] = end
        t = model.comp.Timing()
        r = t.Intervals(t.Root())
        out["children"] = [list(read.spans[r.Children(j)]) for j in range(r.ChildrenLength())]
        out["drawn"] = adapter._rle([",".join("" if k is None else k for k in read.drawn(f)) for f in range(end)])
        groups = adapter.morph_groups(model)
        out["morph_groups"] = {model.keys[g]: [model.keys[c] for c in kids] for g, kids in groups.items()}
        out["shown"] = adapter._rle([",".join("" if k is None else k for k in adapter._shown(read, f, groups))
                                     for f in range(end)])
    except LD.Unsolved as e:
        out.update(sdk="unknown", why=f"listdiff does not lay it out: {e}")
    return out


def measure_oracle(cid, job, notes, tmp):
    o = populations._oracle()
    adapter, grammar = o["adapter"], o["grammar"]
    sys.path.insert(0, str(common.ROOT / "tests" / "parity" / "oracle"))
    import run as orun
    case = o["named"][cid] if cid in o["named"] else grammar.sample(int(cid[3:]))
    rel = json.loads(Path(job["release"]).read_text()) if job.get("release") else None
    sw_sites = job["sites"]
    s, wire = _build_admitted(lambda: adapter.spell(case)[0], sw_sites, job.get("qualnames", {}), job["family"], notes)
    ok, got_b = common.engine_build(wire, tmp)
    if not ok:
        raise RuntimeError("engine:" + ",".join(got_b["codes"]) + " " + got_b["tail"][-200:])
    sdk = _list_reading(adapter, case, wire)  # adapter.list_side's reading, of the admitted wire
    if sdk.get("sdk") != "compiled":
        return {"read": "oracle list side", "sdk": sdk}
    if rel is None:
        return {"read": "no release record for the case", "sdk_frames": sdk.get("frames")}
    if rel.get("status") != "ok":
        return {"read": "the release record", "release_status": rel.get("status"),
                "release_error": (rel.get("error") or "")[:200]}
    row = orun.compare(case, rel, sdk, "list")
    n, e = rel["frames"], sdk["frames"]
    want = [[x for x in (orun._release_name(y) for y in f.split(",") if y) if x != "?"]
            for f in orun._frames(rel["shown"], n)]
    keys = grammar.morph_keys(case)
    pairs, _unsure = orun._morph_pairs(case, sdk, keys)
    got = [[x for x in (pairs.get(y) or orun._sdk_name(y, case, keys) for y in f.split(",") if y) if x != "?"]
           for f in orun._frames(sdk["shown"], e)]
    segs = orun._segments(case, rel, sdk) if n != e else [((0, n), (0, e))]
    pairs_f = [] if segs is None else [(a + i, c + i) for (a, b), (c, d) in segs for i in range(min(b - a, d - c))]
    bad, order = _presence_frames([got[j] for _, j in pairs_f], [want[k] for k, _ in pairs_f])
    out = {"read": "presence and paint order of named objects per frame, and each named drawn object's own box "
                   "(centre, width, height) per frame (the oracle's release recorder, with boxes added)",
           "row": row.get("key"), "frames": [n, e], "aligned_frames": len(pairs_f),
           "presence_frames_differ": bad, "order_frames_differ": order,
           "frame_count_differs": n != e, "first": {k: row.get(k) for k in ("frame", "release", "sdk")}}
    geo = rel.get("geo")
    if geo is None:
        out["geometry"] = "the release record holds no boxes"
        return out
    ev = _GeoEv(wire, tmp)
    sdk_keys = [[y for y in f.split(",") if y] for f in orun._frames(sdk["shown"], e)]
    worst, over, dx = 0.0, set(), []
    for k, j in pairs_f:
        if k >= len(geo) or j >= len(ev.frames):
            continue
        by_name: dict = {}
        for y in sdk_keys[j]:
            nm = pairs.get(y) or orun._sdk_name(y, case, keys)
            if nm and nm != "?":
                by_name.setdefault(nm, []).append(y)
        for nm, box in geo[k].items():
            nm2 = orun._release_name(nm)
            if nm2 not in by_name:
                continue  # a presence difference, counted above
            b = ev.box(by_name[nm2], j)
            if b is None:
                continue
            dx.append((b[0] - box[0]) * PX)
            d = max(abs(b[i] - box[i]) for i in range(4)) * PX
            worst = max(worst, d)
            if d > 1:
                over.add(k)
    out.update(max_px=worst, frames_over_1px=len(over), signed_dx_px=_spread(dx))
    return out


class _GeoEv:
    """The wire built and evaluated: each keyed node's own control points in the scene, Manim's layout."""

    def __init__(self, wire, tmp):
        from palladion.animation.tests import golden
        self.package, dump, self.frames = _evaluate(wire, tmp)
        self.ids = {n["key"]: str(n["id"]) for n in dump["composition"]["nodes"] if "key" in n}
        self.resources = {h.hex(): d for h, d in golden.container.read(self.package.read_bytes()).resources}
        self._pts = golden.Evaluated.points

    def box(self, keys, f):
        pts = []
        for k in keys:
            if k not in self.ids:
                continue
            node = self.frames[f][self.ids[k]]
            g = node.get("geometry") or {}
            if not node.get("visible") or g.get("kind") not in ("Path", "PathResource"):
                continue
            try:
                pts.append(self._pts(self, k, f))
            except (AssertionError, KeyError):
                continue
        if not pts:
            return None
        a = np.concatenate(pts)
        lo, hi = a[:, :2].min(axis=0), a[:, :2].max(axis=0)
        return [(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, hi[0] - lo[0], hi[1] - lo[1]]

    def node(self, key, frame):
        return self.frames[frame][self.ids[key]]


READERS = {"grid": measure_grid, "updater_calls": measure_updater_calls, "oracle": measure_oracle,
           "scenelist": lambda c, j, n, t: measure_scenelist(c, j, n, t, "scenelist"),
           "owners_manim": lambda c, j, n, t: measure_scenelist(c, j, n, t, "owners_manim")}


def one(job):
    notes: dict = {}
    tmp = Path(tempfile.mkdtemp(prefix="admit-one-"))
    t0 = time.monotonic()
    rec = {"pop": job["pop"], "case": job["case"], "family": job["family"]}
    try:
        common.timed(int(job.get("timeout", 300)))
        try:
            rec["measure"] = READERS[job["pop"]](job["case"], job, notes, tmp)
            rec["admitted"] = True
        finally:
            common.untimed()
    except common.CaseTimeout:
        rec.update(admitted=False, stands="timeout")
    except Exception as e:  # noqa: BLE001
        w = getattr(e, "admit_where", None) or common.where(e)
        fam = family({**w, "outcome": "refused"})
        if str(e).startswith("engine:"):  # the admitted wire, rejected by pld-ir build
            fam = "engine:" + str(e)[7:].split(" ")[0]
        rec.update(admitted=False, stands={**w, "family": fam, "msg": str(e)[:300]})
    rec.update({k: v for k, v in notes.items()}, seconds=round(time.monotonic() - t0, 2))
    rec["bypass_count"] = len(notes.get("bypasses", []))
    rec["bypasses"] = notes.get("bypasses", [])[:20]
    return rec


def main(jobs, out):
    done = set()
    outp = Path(out)
    if outp.exists():
        done = {(json.loads(l)["pop"], json.loads(l)["case"], json.loads(l)["family"])
                for l in outp.read_text().splitlines() if l.strip()}
    with outp.open("a") as f:
        for line in Path(jobs).read_text().splitlines():
            if not line.strip():
                continue
            job = json.loads(line)
            if (job["pop"], job["case"], job["family"]) in done:
                continue
            f.write(json.dumps(one(job), default=str) + "\n")
            f.flush()
    Path(str(out) + ".done").write_text("done\n")


if __name__ == "__main__":
    _args = sys.argv[1:]
    sys.argv = sys.argv[:1]  # the measure provider reads the command line as a scene's
    main(*_args)
