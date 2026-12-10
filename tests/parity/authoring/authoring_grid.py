"""Observing the authoring grid and reading its record (`outcomes.toml`).

An outcome is one of three, ordered: `builds` (the daemon builds the scene, and what it draws
changes over the play, frame by frame, where its control's does not; for Manim's `Add`, whose
effect is presence alone, the play shows its subject; or it changes nothing, as the pinned
release's own run of the cell changes nothing drawn, recorded `no-op`, owned by no one) above
`refused` (the SDK raises a diagnostic at the author's call, naming its fix) above `gap`
(anything else: an exception that names no fix, a build the daemon refuses or does not finish,
a build with no effect, a kind whose control does not build). A gap names the head or lane that
owns it and what the probe saw (`saw`: the exception's class, or `build CODE`). A fourth outcome
is set apart from that order and owned by no one: `manim`, a cell the pinned release itself
refuses (the exception type its run raised, from the golden `tests/parity/goldens/v10_authoring.json`);
such a cell is not observed.

The build is the daemon's, as an author's `palladion.run` builds: one daemon for the whole grid,
one build job per cell, each cell a fresh scene from fresh handles; what a frame draws is
`pld-ir keys`'s hash of its snapshot. The measure provider is the typesetting tool, which
answers structure, so a cell says what C3's surface does whatever the runner's default provider
answers; that provider has lines of its own (`PROVIDER`, `provider_selects`), run as scene
scripts, and no cell depends on them."""
from __future__ import annotations

import hashlib
import inspect
import json
import os
import shutil
import subprocess
import sys
import tempfile
import tomllib
from contextlib import contextmanager
from pathlib import Path

import authoring_cells as cells
import recipe

HERE = Path(__file__).resolve().parent
OUTCOMES = HERE / "outcomes.toml"
RANK = {"builds": 2, "no-op": 2, "refused": 1, "gap": 0}
GOLDEN = HERE.parent / "goldens" / "v10_authoring.json"
VISIBLE = 5  # PropertyId.Visible: putting a node on screen or taking it off, which is not an effect
DEADLINE = 60.0  # seconds a cell's build job may wait to start, and run, before it is given up
PROVIDER = "the runner's default provider"
SELECTS = {"selects a part of an equation": "equation", "selects a letter of a text": "text"}
MOVED: list[str] = []  # the last comparison's gaps that met something else; tests/parity/conftest.py reports them


def cell_name(name: str, kind: str) -> str:
    return f"{name} x {kind}"


def manim_refuses() -> dict[str, str]:
    """The cells the pinned release refuses, with the exception type its run raised."""
    return {cell_name(c["class"], c["kind"]): c["manim"] for c in json.loads(GOLDEN.read_text())["cases"]
            if c["manim"] != "ok"}


def manim_still() -> set[str]:
    """The cells the pinned release plays with nothing drawn changing."""
    return {cell_name(c["class"], c["kind"]) for c in json.loads(GOLDEN.read_text())["cases"]
            if c["manim"] == "ok" and not c["changes"]}


def recorded() -> dict[str, dict]:
    """Each cell's record: {"outcome": ..., and for a refusal "code", for a gap "owner", "why",
    "saw", for a cell the release refuses "manim"}."""
    out = {}
    for name, row in tomllib.loads(OUTCOMES.read_text()).items():
        for kind, v in row.items():
            if v in ("builds", "no-op"):
                out[cell_name(name, kind)] = {"outcome": v}
            elif "manim" in v:
                out[cell_name(name, kind)] = {"outcome": "manim", "manim": v["manim"]}
            elif "refused" in v:
                out[cell_name(name, kind)] = {"outcome": "refused", "code": v["refused"]}
            else:
                out[cell_name(name, kind)] = {"outcome": "gap", "owner": v["gap"], "why": v.get("why", ""),
                                              "saw": v.get("saw", "")}
    return out


def class_owner(name: str) -> str:
    """The child the coverage table names for a class."""
    from palladion.compat.table import ROWS

    return next((r.child for r in ROWS if r.name == name and r.receiver == "top"), "?")


def recipe_digest() -> str:
    """The recipe's digest, which the golden records: a golden made from another recipe is stale."""
    return hashlib.sha256((HERE / "recipe.py").read_bytes()).hexdigest()


def _bounded_runner():
    """A Runner whose jobs carry a deadline: a build that never answers is ended, its daemon
    replaced, and the grid goes on to the next cell."""
    from palladion.runner import Runner

    class Bounded(Runner):
        def _job(self, job, payload, resources=(), reply_root=""):
            import time

            from palladion.runner import _check

            c = self.connect()
            t0 = time.perf_counter()
            reply = c.call(job, payload, resources, deadline=DEADLINE, queue_timeout=DEADLINE)
            dt = time.perf_counter() - t0
            _check(reply.payload, reply_root)
            return reply.payload, dt

    return Bounded


@contextmanager
def daemon():
    """A runner over a daemon of this checkout's build, in a runtime directory of its own, and
    the daemon's measure as the provider; the daemon is stopped and the directory removed after."""
    from palladion.client import Client
    from palladion.glyphs.structure import TypesetToolProvider, typeset_tool
    from palladion.mobject import using_measure_provider
    runtime = Path(tempfile.mkdtemp(prefix="pldrt-grid-", dir="/tmp"))
    out = Path(tempfile.mkdtemp(prefix="pld-grid-"))
    previous = os.environ.get("PALLADION_RUNTIME_DIR")
    os.environ["PALLADION_RUNTIME_DIR"] = str(runtime)
    try:
        runner = _bounded_runner()(out=out, stem="cell", project=out)
        tool = typeset_tool()
        if tool is None:
            raise RuntimeError("no pld-typeset-corpus: the grid measures with the typesetting tool")
        with using_measure_provider(TypesetToolProvider(tool)):
            yield runner, out, runtime
    finally:
        try:
            Client().stop(wait=10)
        finally:
            if previous is None:
                os.environ.pop("PALLADION_RUNTIME_DIR", None)
            else:
                os.environ["PALLADION_RUNTIME_DIR"] = previous
            shutil.rmtree(runtime, ignore_errors=True)
            shutil.rmtree(out, ignore_errors=True)


def _drawn(pld_ir: str, package: Path) -> int:
    """How many different things the package's frames draw: the distinct hashes of their snapshots."""
    p = subprocess.run([pld_ir, "keys", str(package)], capture_output=True, text=True, timeout=DEADLINE)
    if p.returncode:
        lines = [ln for ln in p.stderr.splitlines() if ln.strip()]
        d = json.loads(lines[0]) if lines and lines[0].startswith("{") else {}
        raise _Unevaluated(f"evaluate {d.get('code', '?')}: {d.get('message', p.stderr.strip()[:200])}")
    return len({json.loads(ln)["snapshot"] for ln in p.stdout.splitlines() if ln.strip()})


class _Unevaluated(Exception):
    pass


def _build(runner, out: Path, scene, tag: str, pld_ir: str, presence: bool) -> tuple[int | None, str]:
    """(effect, "") when the daemon builds the scene and its frames evaluate, else (None, "build
    CODE: message" or "evaluate CODE: message"). The effect is how many different things the
    frames draw, or with `presence` how many visibility clips the package holds."""
    from palladion.client import DeadlineExceeded, QueueTimeout

    package = out / f"{tag}.pldn"
    try:
        built = runner.build(scene.to_wire(), package)
    except (DeadlineExceeded, QueueTimeout) as e:
        return None, f"build {type(e).__name__}: no answer within {DEADLINE:.0f} s"
    if not built:
        diags = runner.report["jobs"][-1]["diagnostics"]
        d = diags[0] if diags else {}
        return None, f"build {d.get('code', '?')}: {d.get('message', '')}"
    try:
        if presence:
            dump = subprocess.run([pld_ir, "dump", str(package)], capture_output=True, text=True, check=True,
                                  timeout=DEADLINE).stdout
            return _visibility(json.loads(dump)), ""
        return _drawn(pld_ir, package), ""
    except _Unevaluated as e:
        return None, str(e)
    finally:
        package.unlink(missing_ok=True)


def _visibility(obj) -> int:
    """The clips of the package's visibility tracks."""
    if isinstance(obj, dict):
        own = len(obj["clips"]) if isinstance(obj.get("clips"), list) and obj.get("property") in (VISIBLE, "Visible") else 0
        return own + sum(_visibility(v) for v in obj.values())
    if isinstance(obj, list):
        return sum(_visibility(v) for v in obj)
    return 0


SELECTING = {  # each provider line's scene script: the selection an author writes, resolved, then a still scene
    "equation": "whole = MathTex('a^2', '+', 'b^2')\nmembers = whole[0].family_members_with_points()",
    "text": "whole = Text('Hello')\nmembers = whole[0].family_members_with_points()",
}


def provider_selects(runtime: Path, what: str) -> dict:
    """What a scene script meets resolving a part of an equation, or a letter of a text, run as
    an author runs it (`python3 scene.py`, building through `palladion.run`) with whatever
    provider the runner gives it, over the grid's daemon. The scene plays nothing: only the
    selection is under test."""
    with tempfile.TemporaryDirectory(prefix="pld-grid-provider-") as d:
        script = Path(d) / "selects.py"
        script.write_text("from palladion import *\nscene = Scene(fps=30)\n" + SELECTING[SELECTS[what]] +
                          "\nassert members, 'the selection resolves to nothing drawn'\nscene.add(whole)\n"
                          "scene.timeline = Sequential(Wait(0.5))\nrun(scene)\n")
        env = dict(os.environ, PALLADION_RUNTIME_DIR=str(runtime))
        try:
            p = subprocess.run([sys.executable, str(script), "--out", str(Path(d) / "out")], capture_output=True,
                               text=True, cwd=d, env=env, timeout=4 * DEADLINE)
        except subprocess.TimeoutExpired:
            return {"outcome": "gap", "saw": "timeout", "detail": f"the scene script ran past {4 * DEADLINE:.0f} s"}
        report = Path(d) / "out" / "report.json"
        diag = json.loads(report.read_text()).get("diagnostic") if report.exists() else None
    if p.returncode == 0:
        return {"outcome": "builds", "detail": f"{what} in a scene script's run"}
    if diag and diag.get("line") is not None and Path(diag.get("file") or "").name == "selects.py":
        return {"outcome": "refused", "code": diag["code"], "detail": diag["message"].splitlines()[0][:300]}
    lines = [ln for ln in p.stderr.splitlines() if ln.strip() and not ln.startswith("palladion: ")]
    last = lines[-1] if lines else f"exit {p.returncode}"
    saw = last.split(":")[0].strip() if "Traceback" in p.stderr else f"exit {p.returncode}"
    return {"outcome": "gap", "saw": saw, "detail": last[:300]}


_CALL_LINES = None


def _at_author(e, name: str) -> bool:
    """A diagnostic placed at the author's call (a line of `recipe.animation`) and naming its fix:
    for MANIM_IDIOM, the form the coverage table gives for the class, or for the Manim member
    the call reads first (`generate_target`, `save_state`)."""
    global _CALL_LINES
    if _CALL_LINES is None:
        src, first = inspect.getsourcelines(recipe.animation)
        _CALL_LINES = range(first, first + len(src))
    if not e.file or Path(e.file).resolve() != (HERE / "recipe.py") or e.line not in _CALL_LINES:
        return False
    if e.code == "MANIM_IDIOM":
        from palladion.compat.table import ROWS

        text = str(e)
        return any(r.form and r.form.rstrip(".") in text and (r.name == name or f"{r.name}" in text) for r in ROWS)
    return " Fix: " in str(e)


def observe(pld_ir: str, only=None) -> dict[str, dict]:
    """Every cell's outcome on this checkout but those the release refuses: {"outcome",
    "code" | "saw", "detail"}."""
    from palladion.ir.diagnostics import DiagnosticError

    found = {}
    skip, still = manim_refuses(), manim_still()
    with daemon() as (runner, out, runtime):
        for what in SELECTS:
            if only is None or cell_name(PROVIDER, what) in only:
                found[cell_name(PROVIDER, what)] = provider_selects(runtime, what)
        controls: dict[tuple, tuple[int | None, str]] = {}
        for name in cells.CLASSES:
            presence = name in recipe.PRESENCE_ONLY
            for kind in recipe.KINDS:
                key = cell_name(name, kind)
                if key in skip or (only is not None and key not in only):
                    continue
                ck = (kind, name in recipe.BOTH_SHOWN, presence)
                if ck not in controls:  # first: a fixture that does not build is no animation's outcome
                    try:
                        controls[ck] = _build(runner, out, cells.control_for(name, kind), "control", pld_ir, presence)
                    except Exception as e:  # noqa: BLE001
                        controls[ck] = (None, f"{type(e).__name__}: {e}")
                base, why = controls[ck]
                if base is None:
                    found[key] = {"outcome": "gap", "saw": "no control", "detail": f"the {kind} control: {why}"[:300]}
                    continue
                try:
                    scene = cells.scene_for(name, kind)
                    effect, failed = _build(runner, out, scene, "cell", pld_ir, presence)
                except DiagnosticError as e:
                    first = str(e).splitlines()[0][:300]
                    found[key] = ({"outcome": "refused", "code": e.code, "detail": first} if _at_author(e, name) else
                                  {"outcome": "gap", "saw": f"{e.code} away from the author's call", "detail": first})
                    continue
                except Exception as e:  # noqa: BLE001 - what an author meets, whatever it is
                    found[key] = {"outcome": "gap", "saw": type(e).__name__,
                                  "detail": (str(e).splitlines() or [""])[0][:300]}
                    continue
                if failed:
                    found[key] = {"outcome": "gap", "saw": failed.split(":")[0], "detail": failed[:300]}
                elif effect > base:
                    found[key] = {"outcome": "builds", "detail": f"draws {effect}, control {base}"}
                elif key in still:
                    found[key] = {"outcome": "no-op", "detail": f"draws {effect}, control {base}, as Manim's run"}
                else:
                    found[key] = {"outcome": "gap", "saw": "no effect", "detail": f"draws {effect}, control {base}"}
    return found


def compare(rec: dict, got: dict) -> tuple[list[str], list[str], list[str]]:
    """(worse, better, moved): cells whose rank fell, rose, or kept its rank with another
    refusal code or another thing seen."""
    worse, better, moved = [], [], []
    for key, g in got.items():
        r = rec.get(key)
        if r is not None and r["outcome"] == "manim":
            worse.append(f"{key}: recorded as refused by the release, which its golden no longer says (V10's to re-record)")
            continue
        if r is None:
            worse.append(f"{key}: not in outcomes.toml (a new cell is V10's to record)")
            continue
        name = key.split(" x ")[0]
        owner = r.get("owner") or class_owner(name)
        was = r["outcome"] + (f" {r['code']}" if "code" in r else "") + (f" ({r['saw']}, {r['owner']})" if r["outcome"] == "gap" else "")
        now = g["outcome"] + (f" {g.get('code', g.get('saw', ''))}" if g["outcome"] != "builds" else "")
        if RANK[g["outcome"]] < RANK[r["outcome"]]:
            worse.append(f"{key}: {now} where outcomes.toml records {was}; owner {owner}. {g['detail']}")
        elif RANK[g["outcome"]] > RANK[r["outcome"]]:
            better.append(f"{key} now {now} (outcomes.toml records {was}): flip its line in "
                          f"tests/parity/authoring/outcomes.toml in this head")
        elif g["outcome"] != r["outcome"] or (
                (g.get("code"), g.get("saw")) != (r.get("code"), r.get("saw")) and g["outcome"] not in ("builds", "no-op")):
            moved.append(f"{key}: {now} where outcomes.toml records {was}. {g['detail']}")
    return worse, better, moved
