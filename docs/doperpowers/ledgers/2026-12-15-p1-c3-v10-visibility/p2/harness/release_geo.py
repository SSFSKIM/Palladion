# P2 copy of tests/parity/oracle/release.py at b60c79f4b, recording each named drawn object's box per frame.
"""The oracle's release recorder (C3 V10, oracle v1, 2026-12-13): plays a grammar case (`grammar.py`) through the
pinned Manim CE 0.20.1's own loop and records, per drawn frame k:

- `calls[k]`: every call of a watched updater since the frame before, in order, as `[owner, copy, source, dt]`:
  `owner` is the watched object whose updater it is; `copy` is "" where it was called on that object, else the copy
  it was called on (`x'1`, the first copy made of x; a copy's family members are named after their originals');
  `source` is the innermost release function that made it: L a frame's update pass
  (`Scene.update_mobjects` from `update_to_time`, dt not 0), P the same with dt 0 (a play's first update), M an
  animation advancing its copies (`Animation.update_mobjects`), A the after-loop update (`play_internal`), W a
  wait's entry (`compile_animation_data`), S another scene update, R `resume_updating`, F `finish`, C
  `clean_up_from_scene`, B `begin`, U `add_updater`, O other. Counts per frame, per object and per copy, follow
  (V3's change 2a: a nested resume's d+1 zero-step calls show as d+1 entries). Calls after the last frame drawn
  are `calls_after`.
- `flags[name]`: `s` where `updating_suspended` is set as the frame is drawn, for every watched object and every
  member of a watched object's family (`tracked`).
- `listed`, `fg`, `drawn`: the scene's list, its foreground list, and what the camera draws, in order:
  `extract_mobject_family_members(list_update(mobjects, foreground_mobjects), use_z_index, only_those_with_points)`,
  the renderer's own call, at every frame, inside plays too. Run-length coded: `[[first frame, "a,b,c"], ...]`.
  A mobject the case does not name is `Cls#n`. `shown` is `drawn` less what puts no paint down (no fill and no
  stroke above opacity 0: a fade's first or last frame, a faded-out remover the release keeps on its lists
  until its play's clean-up), which the engine does not draw.
- `events`: every `suspend_updating` / `resume_updating` an animation makes on an object whose family holds a tracked
  one: `[frame, op, animation path or ~Class, tracked names whose flag it changed]`; a path is `play.item.member...`
  in the release program's plays.
- `steps`: `[op, first frame, end frame]` per release step (a root pin's leading wait is its own `pin-wait` step).
- `v3`: the projection in V3's `release_spans_runs.json` schema (`frames`, `flags`, `spans`, `calls{pass, zero,
  copies}` as frame lists), for comparing with V3's ledger.

`status` is `ok`, `refused` (the release raised while playing the case: its own outcome) or `harness` (the recorder
failed, or the grammar's duration model disagreed with the built animation): a harness failure is never a refusal.
Each case runs in its own process (forked from a parent that has imported Manim and run nothing); one that runs
past `ORACLE_CASE_TIMEOUT` seconds is a harness record whose error names the timeout (`CaseTimeout`). A record
holds no wall time: the file's digest is a function of the cases and the release (the timings are the summary's).

Run under the pinned venv only, never in a test:
    <venv>/bin/python -I tests/parity/oracle/release.py --cases cases.jsonl --out records.jsonl --workers 16
"""

from __future__ import annotations

import argparse
import json
import multiprocessing
import os
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, os.environ["ORACLE_DIR"])  # the checkout's tests/parity/oracle (P2 copy: adds geometry)
import grammar  # noqa: E402
from casetime import atomic, timed  # noqa: E402

TIMEOUT = int(os.environ.get("ORACLE_CASE_TIMEOUT", "120"))


class Harness(BaseException):
    """The recorder failed: never counted as the release refusing the case."""


def _rle(seq):
    out = []
    for k, v in enumerate(seq):
        if not out or out[-1][1] != v:
            out.append([k, v])
    return out


def _spans(flags, events, name):
    def last(f, op):
        got = [e[2] for e in events if e[0] == f and e[1] == op and name in e[3]]
        return got[-1] if got else None
    out, cur, start = [], False, None
    for f, v in enumerate(list(flags) + ["."]):
        if v == "s" and not cur:
            cur, start = True, f
        elif v != "s" and cur:
            out.append([start, f, last(start, "suspend"), last(f, "resume")])
            cur = False
    return out


def record(case: dict) -> dict:
    import numpy as np
    import manim
    from manim import Scene, tempconfig
    from manim.animation.animation import Animation, prepare_animation
    from manim.utils.family import extract_mobject_family_members
    from manim.utils.iterables import list_update

    manim_dir = os.path.dirname(os.path.realpath(manim.__file__)) + os.sep
    SRC = {"resume_updating": "R", "add_updater": "U", "begin": "B", "finish": "F", "clean_up_from_scene": "C"}
    st = {"scene": None, "calls": [], "frames": 0, "freezing": False, "harness": None}
    names: dict[int, str] = {}
    keep: list = []  # every named mobject, so no id is reused
    counter: dict[str, int] = {}
    paths: dict[int, str] = {}
    rows = {"calls": [], "listed": [], "fg": [], "drawn": [], "shown": [], "frozen": [], "geo": []}

    def paints(m):
        """Whether a drawn mobject puts any paint down: a fill or a stroke (of nonzero width) above opacity 0."""
        fill = getattr(m, "fill_rgbas", None)
        stroke = getattr(m, "stroke_rgbas", None)
        f = fill is not None and len(fill) and float(np.max(fill[:, 3])) > 0
        s_ = stroke is not None and len(stroke) and float(np.max(stroke[:, 3])) > 0 and \
            float(getattr(m, "stroke_width", 0) or 0) > 0
        return bool(f or s_)
    flags: dict[str, list] = {}
    events: list = []
    steps: list = []

    def harness(e):
        if st["harness"] is None:
            st["harness"] = f"{type(e).__name__}: {e}"
        raise Harness(st["harness"])

    def name_of(m):
        n = names.get(id(m))
        if n is None:
            cls = type(m).__name__
            counter[cls] = counter.get(cls, 0) + 1
            n = names[id(m)] = f"{cls}#{counter[cls]}"
            keep.append(m)
        return n

    # -- the namespace a case's text is evaluated in
    def CLOCK(t):  # a time-varying rate: reads the scene's clock
        _ = st["scene"].renderer.time
        return t

    class MyParallel(manim.AnimationGroup):
        pass

    class MySequential(manim.Succession):
        pass

    class Alias(manim.Indicate):
        pass
    Alias.__qualname__ = manim.Indicate.__qualname__

    class Novel(Animation):
        __slots__ = ("other",)

        def __init__(self, mobject, other, **kw):
            self.other = other
            super().__init__(mobject, **kw)

        def begin(self):
            super().begin()
            self.other.suspend_updating()

        def finish(self):
            super().finish()
            self.other.resume_updating()

    NS = {n: getattr(manim, n) for n in (
        "AnimationGroup", "Succession", "LaggedStart", "LaggedStartMap", "Wait", "FadeIn", "FadeOut", "Create",
        "Write", "Indicate", "Rotate", "MoveAlongPath", "Transform", "ReplacementTransform",
        "TransformMatchingShapes", "FadeTransform", "ChangeSpeed", "Group", "VGroup", "Line", "LEFT", "RIGHT", "UP",
        "DOWN", "RED", "linear", "smooth")}
    def FLAGS(anim, **kw):  # the introducer and remover flags, set on the built animation
        for k, v in kw.items():
            setattr(anim, k, v)
        return anim

    NS.update(FLAGS=FLAGS, CLOCK=CLOCK, IDENTITY=lambda t: t, MyParallel=MyParallel, MySequential=MySequential, Alias=Alias, Novel=Novel)

    # -- hooks
    orig_copy = manim.Mobject.copy

    def copy(self, *a, **k):
        res = orig_copy(self, *a, **k)
        try:
            for src, dst in zip(self.get_family(), res.get_family()):
                base = names.get(id(src))
                if base is None or base.endswith(tuple("0123456789")) and "#" in base:
                    continue
                counter[base] = counter.get(base, 0) + 1
                names[id(dst)] = f"{base}'{counter[base]}"
                keep.append(dst)
        except Exception as e:  # noqa: BLE001
            harness(e)
        return res

    susp, resume = manim.Mobject.suspend_updating, manim.Mobject.resume_updating

    def flag_wrap(orig, op):
        def f(self, *a, **k):
            caller = sys._getframe(1).f_locals.get("self")
            top = isinstance(caller, Animation)
            before = {n: m.updating_suspended for n, m in TRACK.items()} if top else None
            out = orig(self, *a, **k)
            if top:
                try:
                    fam = {id(m) for m in self.get_family()}
                    if any(id(m) in fam for m in TRACK.values()):
                        changed = sorted(n for n, m in TRACK.items() if m.updating_suspended != before[n])
                        events.append([st["frames"], op, paths.get(id(caller), "~" + type(caller).__name__), changed])
                except Exception as e:  # noqa: BLE001
                    harness(e)
            return out
        return f

    def source(dt):
        f = sys._getframe(2)
        while f is not None:
            co = f.f_code
            if co.co_filename.startswith(manim_dir):
                n = co.co_name
                if n == "update_mobjects":
                    me = f.f_locals.get("self")
                    if isinstance(me, Animation):
                        return "M"
                    if isinstance(me, Scene):
                        caller = f.f_back.f_code.co_name if f.f_back is not None else ""
                        return {"update_to_time": "L" if dt else "P", "play_internal": "A",
                                "compile_animation_data": "W"}.get(caller, "S")
                elif n in SRC:
                    return SRC[n]
            f = f.f_back
        return "O"

    def add_frame_wrap(orig):
        def add_frame(frame, num_frames=1):
            try:
                if case.get("inject") == "record" and st["frames"] == 3:
                    raise RuntimeError("injected fault in the recorder")
                sc = st["scene"]
                listed = ",".join(name_of(m) for m in sc.mobjects)
                fg = ",".join(name_of(m) for m in sc.foreground_mobjects)
                fam = extract_mobject_family_members(
                    list_update(sc.mobjects, sc.foreground_mobjects), use_z_index=sc.renderer.camera.use_z_index,
                    only_those_with_points=True)
                drawn = ",".join(name_of(m) for m in fam)
                shown = ",".join(name_of(m) for m in fam if paints(m))
                geo = {}
                for m in fam:  # P2: each named drawn mobject's own points' box (centre x, y, width, height)
                    nm = name_of(m)
                    if "#" in nm or not paints(m) or not len(m.points):
                        continue
                    lo, hi = m.points[:, :2].min(axis=0), m.points[:, :2].max(axis=0)
                    geo[nm] = [float((lo[0] + hi[0]) / 2), float((lo[1] + hi[1]) / 2), float(hi[0] - lo[0]),
                               float(hi[1] - lo[1])]
                for i in range(num_frames):
                    rows["calls"].append(list(st["calls"]) if i == 0 else [])
                    rows["listed"].append(listed)
                    rows["fg"].append(fg)
                    rows["drawn"].append(drawn)
                    rows["shown"].append(shown)
                    rows["geo"].append(geo)
                    rows["frozen"].append(st["freezing"])
                    for n, m in TRACK.items():
                        flags[n].append("s" if m.updating_suspended else ".")
                    st["frames"] += 1
                st["calls"].clear()
            except Exception as e:  # noqa: BLE001
                harness(e)
            return orig(frame, num_frames)
        return add_frame

    def walk(a, path):
        paths[id(a)] = path
        for j, m in enumerate(getattr(a, "animations", None) or []):
            walk(m, f"{path}.{j}")
        inner = getattr(a, "anim", None)  # ChangeSpeed's
        if isinstance(inner, Animation):
            walk(inner, f"{path}.w")

    TRACK: dict = {}
    result: dict = {}

    class Case(Scene):
        def construct(self):
            st["scene"] = self
            r = self.renderer
            r.add_frame = add_frame_wrap(r.add_frame)
            real_freeze = r.freeze_current_frame

            def freeze(duration):
                st["freezing"] = True
                try:
                    return real_freeze(duration)
                finally:
                    st["freezing"] = False
            r.freeze_current_frame = freeze
            objs = {}
            specs = case["objects"]

            def build(n):
                if n in objs:
                    return objs[n]
                s = specs[n]
                if s["cls"] == "VGroup":
                    m = manim.VGroup(*(build(c) for c in s["of"]))
                else:
                    m = getattr(manim, s["cls"])()
                    m.move_to(np.array([*map(float, s.get("at", [0, 0])), 0.0]))
                objs[n] = m
                names[id(m)] = n
                keep.append(m)
                return m
            for n in specs:
                build(n)
            for n, s in specs.items():  # unnamed family members: parent/i
                for i, sub in enumerate(objs[n].submobjects):
                    names.setdefault(id(sub), f"{n}/{i}")
            for n in case.get("watched", []):
                for m in objs[n].get_family():
                    TRACK[names[id(m)]] = m
            for n in TRACK:
                flags[n] = []

            def updater(n, obj):
                def up(m, dt):
                    try:
                        cp = "" if m is obj else names.get(id(m), "?" + type(m).__name__)
                        st["calls"].append([n, cp, source(dt), float(dt)])
                    except Exception as e:  # noqa: BLE001
                        harness(e)
                    m.shift(manim.RIGHT * dt * 0.1)
                return up
            for n in case.get("watched", []):
                objs[n].add_updater(updater(n, objs[n]))
            env = {**NS, **objs}
            plays = 0
            for s in grammar.release_program(case):
                first = st["frames"]
                op = s["op"]
                if op == "play":
                    nodes = [None] * len(s["texts"])
                    tl = [x for x in case.get("setup", []) + case["timeline"] if x["op"] == "play"]
                    if plays < len(tl):
                        nodes = tl[plays]["items"]
                    anims = [prepare_animation(eval(t, {"__builtins__": {}}, env)) for t in s["texts"]]  # noqa: S307
                    for j, (a, nd) in enumerate(zip(anims, nodes)):
                        walk(a, f"{plays}.{j}")
                        d = grammar.duration(nd) if nd is not None else None
                        if d is not None and abs(d - a.run_time) > 1e-9:
                            harness(AssertionError(f"duration model: {s['texts'][j]} is {a.run_time}, grammar {d}"))
                    pin = s.get("pin")
                    if pin:
                        end = pin["at"] if "at" in pin else pin["until"] - max(a.run_time for a in anims)
                        gap = end - r.time
                        if gap > 1e-9:
                            self.wait(gap)
                            steps.append(["pin-wait", first, st["frames"]])
                            first = st["frames"]
                        else:
                            steps.append(["pin-late", first, first])
                    self.play(*anims)
                    plays += 1
                elif op == "wait":
                    self.wait(s["t"])
                elif op in ("add", "remove", "add_foreground"):
                    getattr(self, op if op != "add_foreground" else "add_foreground_mobjects")(
                        *(objs[o] for o in s["objs"]))
                else:
                    harness(ValueError(f"step {op}"))
                steps.append([op, first, st["frames"]])

    manim.Mobject.copy = copy
    manim.Mobject.suspend_updating = flag_wrap(susp, "suspend")
    manim.Mobject.resume_updating = flag_wrap(resume, "resume")
    status, err = "ok", None
    try:
        with tempfile.TemporaryDirectory() as media, tempconfig({
                "frame_rate": case["fps"], "pixel_width": 160, "pixel_height": 90, "dry_run": True,
                "disable_caching": True, "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
            Case().render()
    except Harness as e:
        status, err = "harness", str(e)
    except Exception as e:  # noqa: BLE001
        status, err = ("harness", st["harness"]) if st["harness"] else ("refused", f"{type(e).__name__}: {e}")
    finally:
        manim.Mobject.copy = orig_copy
        manim.Mobject.suspend_updating, manim.Mobject.resume_updating = susp, resume
    fl = {n: "".join(v) for n, v in flags.items()}
    watched = case.get("watched", [])

    v3calls = {}
    for n in watched:
        v3calls[n] = {
            "pass": [k for k, cs in enumerate(rows["calls"]) if any(c[:3] == [n, "", "L"] for c in cs)],
            "zero": [k for k, cs in enumerate(rows["calls"]) if any(c[:3] == [n, "", "P"] for c in cs)],
            "copies": [k for k, cs in enumerate(rows["calls"]) if any(c[0] == n and c[1] for c in cs)]}
    result.update({
        "id": case["id"], "version": grammar.GRAMMAR_VERSION, "status": status, "error": err,
        "fps": case["fps"], "frames": st["frames"],
        "steps": steps, "tracked": list(TRACK), "flags": fl, "events": events, "calls": rows["calls"],
        "calls_after": list(st["calls"]), "listed": _rle(rows["listed"]), "fg": _rle(rows["fg"]),
        "drawn": _rle(rows["drawn"]), "shown": _rle(rows["shown"]), "geo": rows["geo"], "frozen": [k for k, v in enumerate(rows["frozen"]) if v],
        "v3": {"frames": st["frames"], "flags": {n: fl[n] for n in watched},
               "spans": {n: _spans(fl[n], events, n) for n in watched}, "calls": v3calls},
    })
    return result


def _child(case):
    """The case's record; a harness record where it runs past TIMEOUT (`CaseTimeout`) or faults outside the scene,
    the worker going on to the next case."""
    try:
        return timed(record, TIMEOUT, case)
    except BaseException as e:  # noqa: BLE001  (a timeout or a fault outside the scene)
        return {"id": case.get("id"), "status": "harness", "error": f"{type(e).__name__}: {e}"}


def _child_line(case):
    """`_child`'s record serialised in the worker, and what the parent's tally needs: its status and its wall
    seconds, which stay out of the record (the record file is a function of the cases and the release alone)."""
    t0 = time.perf_counter()
    r = _child(case)
    return json.dumps(r, separators=(",", ":")), r.get("status"), time.perf_counter() - t0


def run_many(cases, workers=1, out=None):
    """Each case in its own process (V3's change 1e): a pool whose workers each run one case. Without `out`, the
    records, in order. With `out`, each record is written as it finishes (in the cases' order) to a file renamed
    onto that path once every case is written, and the parent keeps only the tally, which it returns: a run of any size holds no record in the parent, whose size
    every per-case fork would otherwise copy."""
    import manim  # noqa: F401  imported once in the parent, so each fork starts warm
    ctx = multiprocessing.get_context("fork")
    with ctx.Pool(max(1, workers), maxtasksperchild=1) as pool:
        if out is None:
            return pool.map(_child, list(cases), chunksize=1)
        tally = {"cases": 0, "case_seconds_sum": 0.0, "status": {"ok": 0, "refused": 0, "harness": 0}}
        with atomic(out) as f:
            for line, status, secs in pool.imap(_child_line, cases, chunksize=1):
                f.write(line + "\n")
                tally["cases"] += 1
                tally["case_seconds_sum"] += secs or 0
                tally["status"][status] = tally["status"].get(status, 0) + 1
        return tally


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cases", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--workers", type=int, default=1)
    a = ap.parse_args()
    if os.path.exists(f"{a.out}.meta"):  # a pipeline's sidecar binds the records it wrote, not these
        os.unlink(f"{a.out}.meta")
    t0 = time.perf_counter()
    with open(a.cases) as src:
        tally = run_many((json.loads(line) for line in src if line.strip()), a.workers, out=a.out)
    print(json.dumps({"cases": tally["cases"], "wall": round(time.perf_counter() - t0, 2),
                      "case_seconds_sum": round(tally["case_seconds_sum"], 2), "status": tally["status"]}))


if __name__ == "__main__":
    main()
