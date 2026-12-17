"""The oracle's SDK side (C3 V10, oracle step 2, 2026-12-13): a grammar case written as an SDK scene
(`grammar.sdk_text`), compiled on a given head's `python/` tree, and asked what the release's record answers.
Run on the host, never in a test (it imports the SDK of the head under test, not this checkout's):

    <tools/env python3> adapter.py --head <tree>/python --adapter list|spans --cases c.jsonl --out s.jsonl \
        [--pld-ir <exe>] [--workers 16] [--clock auto|manim|exact]

Each case's scene names its frame clock explicitly (`Scene(frame_clock=...)`), relying on no SDK default: on
`--clock auto`, the default (`resolve_clock`), Manim's frame clock, which a play-form translation of the case's Manim
script builds on, and the exact clock only where the case pins an item, which only the exact clock places. Every record
names the clock its scene was spelled on (`clock`).

Every case passes through three phases, each case in its own process:
- `spell`: the script runs and builds the scene. A constructor that refuses an argument the release spelling
  passes (a flag a class fixes, `Transform`, which the SDK refuses as Manim's idiom) is `unspellable` or a declared
  refusal, by its type.
- `compile`: `Scene.to_wire()` (the default arm), with the scene-list model's verdict captured for the label.
- `build`: `pld-ir build` of the wire (`--pld-ir`): a nonzero exit is an engine rejection, a failure (V3's 1c).

An exception in `compile` is a declared refusal (`DECLARED`, reported apart by its type) or a failure: a
`DiagnosticError` with code `TIME_VARYING_READ`, a `RuntimeError`, or any other type (V3's 1c, the grid's rule).

Adapters:
- `list` (stage C's presence; V3's 3a-3e): the wire's draw order at every frame, inside plays too, read with
  `listdiff`'s reader (`Read.drawn(frame)`: z_index then paint_rank, stably over the root's order) from the
  head's own `palladion.timeline.tests.listdiff`, its intervals laid out by the build's solve
  (`solve.solved_frames`, pld-ir; listdiff's own `solve` does not lay out a held sub-frame remover). The model's verdict (which writer drew
  the scene, the stop's reason) is a label only.
- `spans` (V3's release_spans heads): `Compiler.release_spans(node)` and `release_calls(handle)` of every watched
  object, asked where V5's emitter asks them (`Mobject._emit_updaters`), the compile run to its end.
"""

from __future__ import annotations

import argparse
import json
import multiprocessing
import os
import subprocess
import sys
import tempfile
import time
import traceback
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import grammar  # noqa: E402
from casetime import CaseTimeout, atomic, timed  # noqa: E402

TIMEOUT = int(os.environ.get("ORACLE_CASE_TIMEOUT", "300"))
ST: dict = {}


def setup(head: str, pld_ir: str | None) -> None:
    """Imports the head's SDK (its tree first on the path), with V5's `Remove` or the tests' stand-in."""
    sys.path.insert(0, head)
    if pld_ir:
        os.environ["PALLADION_PLD_IR"] = pld_ir
    import palladion  # noqa: F401
    assert palladion.__file__.startswith(head), (palladion.__file__, head)
    try:
        import palladion.animation.remove  # noqa: F401
        ST["remove"] = "V5's"
    except ImportError:
        from palladion.timeline import listpresence as LP
        from palladion.timeline.tests import remove_standin
        sys.modules["palladion.animation.remove"] = remove_standin
        LP._TABLE = None
        ST["remove"] = "stand-in"
    ST.update(head=head, pld_ir=pld_ir)


# The clock a case is spelled on where no caller names one ("auto"): Manim's frame clock, which a play-form translation
# of the case's Manim script builds on, and the exact clock only where the case pins an item, which only the exact
# clock places (`grammar.has_pin`). The scene names it explicitly, so neither the SDK's default (exact) nor the play
# form's (manim where nothing pins) decides it. Every record states the clock its scene was built on (`clock`).
CLOCKS = ("exact", "manim", "auto")
DEFAULT_CLOCK = "auto"


def set_clock(clock: str) -> None:
    if clock not in CLOCKS:
        raise ValueError(f"set_clock({clock!r}): the clock is one of {', '.join(CLOCKS)}")
    ST["clock"] = clock


def resolve_clock(case: dict) -> str:
    """The `frame_clock` the case's scene is spelled with: the clock asked (`set_clock`, else `DEFAULT_CLOCK`), with
    "auto" read as "exact" where the case pins an item and "manim" elsewhere."""
    clock = ST.get("clock", DEFAULT_CLOCK)
    if clock == "auto":
        clock = "exact" if grammar.has_pin(case) else "manim"
    return clock


def declared():
    """The SDK's declared refusal types at this head (each where it exists)."""
    out = [NotImplementedError]
    for mod, name in (("palladion.timeline.owners", "OwnerRefused"), ("palladion.timeline.scenelist", "OrderRefused"),
                      ("palladion.timeline.scenelist", "ManimRaises"), ("palladion.compat.idioms", "IdiomError"),
                      ("palladion.ir.diagnostics", "DiagnosticError")):
        try:
            out.append(getattr(__import__(mod, fromlist=[name]), name))
        except (ImportError, AttributeError):
            pass
    return tuple(out)


def classify(e: BaseException, phase: str) -> dict:
    if isinstance(e, CaseTimeout):  # the case's time, not the SDK's outcome
        raise e
    code = getattr(e, "code", None)
    name = type(e).__name__
    msg = str(e).splitlines()[0][:300] if str(e) else ""
    if code == "TIME_VARYING_READ":
        kind = "failure"
    elif isinstance(e, declared()):
        kind = "refused"
    elif phase == "spell" and isinstance(e, TypeError):
        kind = "unspellable"
    else:
        kind = "failure"
    return {"sdk": kind, "phase": phase, "type": name + (f"[{code}]" if code else ""), "msg": msg}


def spell(case: dict):
    clock = resolve_clock(case)
    text = grammar.sdk_text(case, clock)
    ns: dict = {}
    exec(compile(text, f"<{case['id']}>", "exec"), ns)  # noqa: S102  the grammar's own spelling
    return ns["s"], ns, clock


def compile_scene(s):
    """The wire on the default arm, and the scene-list model's last verdict (stop, fact) as the label."""
    from palladion.timeline import listpresence as LP
    got = {}
    rv, re_ = LP.verdicts, getattr(LP, "entries", None)

    def verdicts(*a, **k):
        v = rv(*a, **k)
        got["v"] = v
        return v

    def entries(*a, **k):
        r = re_(*a, **k)
        got["v"] = r[0]
        return r
    LP.verdicts = verdicts
    if re_ is not None:
        LP.entries = entries
    try:
        wire = s.to_wire()
    finally:
        LP.verdicts = rv
        if re_ is not None:
            LP.entries = re_
    v = got.get("v")
    if not hasattr(LP, "MODEL"):  # a head before AD17's stage C: the tree's presence draws every scene
        writer = "tree (the head has no model arm)"
    else:
        writer = "tree (no verdict)" if v is None else ("tree (model stop)" if v.stop else "model")
    label = {"writer": writer,
             "stop": None if v is None else v.stop, "fact": None if v is None else v.fact}
    return wire, label


def build(wire: bytes) -> dict | None:
    """None where the engine builds the wire; else the rejection."""
    exe = ST.get("pld_ir")
    if not exe:
        return {"skipped": "no pld-ir"}
    with tempfile.TemporaryDirectory() as tmp:
        p = Path(tmp) / "s.wire"
        p.write_bytes(wire)
        r = subprocess.run([exe, "build", str(p), "-o", str(Path(tmp) / "s.pldn")], capture_output=True, text=True,
                           timeout=TIMEOUT)
        if r.returncode == 0:
            return None
        return {"rc": r.returncode, "stderr": (r.stderr or r.stdout).strip()[:600]}


def list_side(case: dict) -> dict:
    from palladion.timeline.tests import listdiff as LD
    from palladion.timeline.tests.wiremodel import Model
    try:
        s, ns, clock = spell(case)
    except BaseException as e:  # noqa: BLE001
        return classify(e, "spell")
    try:
        wire, label = compile_scene(s)
    except BaseException as e:  # noqa: BLE001
        return classify(e, "compile")
    out = {"sdk": "compiled", "clock": clock, "label": label}
    rej = build(wire)
    if rej and "skipped" not in rej:
        return {**out, "sdk": "failure", "phase": "build", "type": "engine rejection", "msg": rej["stderr"]}
    out["build"] = "skipped" if rej else "built"
    try:
        model = Model(wire)
        read = LD.Read(model, _spans(wire, model, case))
        end = read.end()
        out["frames"] = end
        t = model.comp.Timing()
        r = t.Intervals(t.Root())
        out["children"] = [list(read.spans[r.Children(j)]) for j in range(r.ChildrenLength())]
        out["drawn"] = _rle([",".join("" if k is None else k for k in read.drawn(f)) for f in range(end)])
        groups = morph_groups(model)
        out["morph_groups"] = {model.keys[g]: [model.keys[c] for c in kids] for g, kids in groups.items()}
        out["shown"] = _rle([",".join("" if k is None else k for k in _shown(read, f, groups)) for f in range(end)])
    except LD.Unsolved as e:
        out.update(sdk="unknown", why=f"listdiff does not lay it out: {e}")
    return out


def morph_groups(model) -> dict:
    """The root's children that are a family morph's group (`<key>.morph`, morphing.py: the node holding the pairs'
    nodes `<key>.morph.<i>` in Manim's order), by index: `{group index: [pair indices, in order]}`."""
    out: dict = {}
    for i in range(model.comp.NodesLength()):
        p = model.parents[i]
        if p < 0 or p == i:  # the root's parent is -1: indexing by it would read the last node
            continue
        key = model.keys[p] or ""
        if model.parents[p] == 0 and key.endswith(".morph") and key.count(".") == 1:
            out.setdefault(p, []).append(i)
    return out


def _shown(read, frame: int, groups: dict | None = None) -> list:
    """`Read.drawn(frame)` less the nodes that put no paint down: opacity 0, or neither a fill nor a stroke (of
    nonzero width) above opacity 0 (the release's `shown`). A family morph's group (`groups`, `morph_groups`) is
    its visible pairs' nodes in its place, as the release draws the subject's members, not the subject."""
    from palladion.ir import schema_fb as fb
    P = fb.PropertyId
    m = read.model
    groups = groups or {}
    top = [i for i in range(m.comp.NodesLength()) if m.parents[i] == 0]
    on = [i for i in top if read.prop(i, P.Visible, frame)[0] > 0.5]

    def val(i, p):
        try:
            return read.prop(i, p, frame)[0]
        except Exception:  # noqa: BLE001  a property the node does not carry
            return None

    def paints(i):
        o = val(i, P.Opacity)
        if o is not None and o <= 0:
            return False
        f, so, sw = val(i, P.FillOpacity), val(i, P.StrokeOpacity), val(i, P.StrokeWidth)
        if f is None and so is None:
            return True
        return bool((f or 0) > 0 or ((so or 0) > 0 and (sw is None or sw > 0)))
    on = [i for i in on if paints(i)]
    on.sort(key=lambda i: (read.prop(i, P.ZIndex, frame)[0], read.prop(i, P.PaintRank, frame)[0]))
    out = []
    for i in on:
        if i not in groups:
            out.append(m.keys[i])
            continue
        pairs = [c for c in groups[i] if (val(c, P.Visible) is None or val(c, P.Visible) > 0.5) and paints(c)]
        pairs.sort(key=lambda c: val(c, P.ZIndex) or 0.0)  # stable over Manim's order
        out.extend(m.keys[c] for c in pairs)
    return out


def _spans(wire, model, case) -> dict:
    """The intervals' frames from the build's own solve (`solve.solved_frames`, pld-ir), the layout the engine
    draws; listdiff's `solve` (the earliest the tree allows) only where no solver answers. listdiff's layout does
    not meet the constraints a held sub-frame remover adds (`Unsolved: constraint 'presence'`)."""
    from palladion.timeline import solve as SV
    from palladion.timeline.tests import listdiff as LD
    if ST.get("pld_ir"):
        sf = SV.solved_frames(wire)
        return {i: tuple(iv) for i, iv in enumerate(sf.intervals)}
    return LD.solve(model, int(case["fps"]))


def spans_side(case: dict) -> dict:
    from palladion.mobject.handle import Mobject
    from palladion.timeline import run as RUN
    try:
        s, ns, clock = spell(case)
    except BaseException as e:  # noqa: BLE001
        return classify(e, "spell")
    got = {}
    raw, real = Mobject.__dict__["_emit_updaters"], Mobject._emit_updaters

    def jl(v):
        if isinstance(v, RUN.Unknown):
            return {"unknown": v.reason}
        return [list(map(_plain, x)) for x in v]

    def ask(c):
        out = {}
        for n in case.get("watched", []):
            h = ns[n]
            calls = c.release_calls(h)
            out[n] = {"spans": {"unknown": "has no node of its own"} if h.node is None else jl(c.release_spans(h.node)),
                      "original": jl(calls.original), "copies": jl(calls.copies),
                      "firsts": sorted(int(f) for f in calls.firsts)}
        return out

    def emit(compiler, reached):
        got["v"] = ask(compiler)
        return real(compiler, reached)
    Mobject._emit_updaters = staticmethod(emit)
    try:
        wire, label = compile_scene(s)
    except BaseException as e:  # noqa: BLE001
        return classify(e, "compile")
    finally:
        Mobject._emit_updaters = raw
    out = {"sdk": "compiled", "clock": clock, "label": label, "answers": got.get("v")}
    rej = build(wire)
    if rej and "skipped" not in rej:
        return {**out, "sdk": "failure", "phase": "build", "type": "engine rejection", "msg": rej["stderr"]}
    return out


def _plain(v):
    try:
        return int(v)
    except (TypeError, ValueError):
        return type(v).__name__ if not isinstance(v, (str, float)) else v


def _rle(seq):
    out = []
    for k, v in enumerate(seq):
        if not out or out[-1][1] != v:
            out.append([k, v])
    return out


def _child(args):
    """The case's record; a harness record where it runs past TIMEOUT (`CaseTimeout`) or the adapter faults, the
    worker going on to the next case."""
    case, which = args
    try:
        r = timed(list_side if which == "list" else spans_side, TIMEOUT, case)
    except CaseTimeout as e:
        r = {"sdk": "harness", "type": "CaseTimeout", "msg": f"CaseTimeout: {e}"}
    except BaseException as e:  # noqa: BLE001  a fault of the adapter, never the SDK's refusal
        r = {"sdk": "harness", "type": type(e).__name__, "msg": traceback.format_exc()[-800:]}
    r.update(id=case["id"])
    if "clock" not in r:  # a refusal, failure or harness record: the clock its scene was (or would be) spelled on
        try:
            r["clock"] = resolve_clock(case)
        except Exception:  # noqa: BLE001  a case the grammar cannot read: the clock asked
            r["clock"] = ST.get("clock", DEFAULT_CLOCK)
    return r


def _child_line(args):
    """`_child`'s record serialised in the worker, and what the parent's tally needs: its kind and its wall seconds,
    which stay out of the record (`release._child_line`'s reason)."""
    t0 = time.perf_counter()
    r = _child(args)
    return json.dumps(r, separators=(",", ":")), r["sdk"], round(time.perf_counter() - t0, 4)


def run_many(cases, which, workers=1, out=None):
    """One process per case. Without `out`, the records, in order; with `out`, each record is written there as it
    finishes (in the cases' order) to a file renamed onto `out` once complete, and only the tally is kept and
    returned (`release.run_many`'s reason)."""
    ctx = multiprocessing.get_context("fork")
    with ctx.Pool(max(1, workers), maxtasksperchild=1) as pool:
        if out is None:
            return pool.map(_child, [(c, which) for c in cases], chunksize=1)
        secs, sdk = [], {}
        with atomic(out) as f:
            for line, kind, s in pool.imap(_child_line, ((c, which) for c in cases), chunksize=1):
                f.write(line + "\n")
                secs.append(s)
                sdk[kind] = sdk.get(kind, 0) + 1
        return {"cases": len(secs), "seconds": secs, "sdk": sdk}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--head", required=True)
    ap.add_argument("--adapter", choices=("list", "spans"), required=True)
    ap.add_argument("--cases", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--pld-ir")
    ap.add_argument("--workers", type=int, default=1)
    ap.add_argument("--clock", choices=CLOCKS, default=DEFAULT_CLOCK,
                    help="the scenes' frame clock; auto (the default): manim unless the case pins an item")
    a = ap.parse_args()
    setup(str(Path(a.head).resolve()), a.pld_ir)
    set_clock(a.clock)
    t0 = time.perf_counter()
    with open(a.cases) as src:
        tally = run_many((json.loads(line) for line in src if line.strip()), a.adapter, a.workers, out=a.out)
    secs = sorted(tally["seconds"])
    print(json.dumps({"cases": tally["cases"], "clock": a.clock, "wall": round(time.perf_counter() - t0, 2),
                      "remove": ST["remove"], "median_s": secs[len(secs) // 2] if secs else None,
                      "sdk": dict(sorted(tally["sdk"].items()))}))


if __name__ == "__main__":
    main()
