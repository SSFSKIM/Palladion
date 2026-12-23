"""Observing the authoring grid and reading its record (`outcomes.toml`).

An outcome is one of three, ordered: `builds` (the daemon builds the scene, and what it draws
changes over the play, frame by frame, where its control's does not; for Manim's `Add`, whose
effect is presence alone, its last frame is that of a still scene showing the subject (a selection
alone, the rest of its whole hidden); or it changes nothing, as the pinned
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
import struct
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


def manim_rests() -> set[str]:
    """The cells whose subject the pinned release's run leaves drawn as it is at rest."""
    return {cell_name(c["class"], c["kind"]) for c in json.loads(GOLDEN.read_text())["cases"]
            if c["manim"] == "ok" and c.get("rests")}


def recorded() -> dict[str, dict]:
    """Each cell's record: {"outcome": ..., and for a refusal "code", for a gap "owner", "why",
    "saw", for a cell the release refuses "manim", for one at its place only in pixels "by"}."""
    out = {}
    for name, row in tomllib.loads(OUTCOMES.read_text()).items():
        for kind, v in row.items():
            if v in ("builds", "no-op"):
                out[cell_name(name, kind)] = {"outcome": v}
            elif "builds" in v:
                out[cell_name(name, kind)] = {"outcome": "builds", "by": v["builds"]}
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
        def _job(self, job, payload, resources=(), reply_root="", deadline=None):  # the grid has its own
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
            raise RuntimeError("no pld-measure: the grid measures with the typesetting tool")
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


def _run(pld_ir: str, *args) -> list[dict]:
    """`pld-ir`'s JSON lines, or _Unevaluated naming its first diagnostic."""
    p = subprocess.run([pld_ir, *args], capture_output=True, text=True, timeout=DEADLINE)
    if p.returncode:
        lines = [ln for ln in p.stderr.splitlines() if ln.strip()]
        d = json.loads(lines[0]) if lines and lines[0].startswith("{") else {}
        raise _Unevaluated(f"evaluate {d.get('code', '?')}: {d.get('message', p.stderr.strip()[:200])}")
    return [json.loads(ln) for ln in p.stdout.splitlines() if ln.strip()]


class _Unevaluated(Exception):
    pass


def _without_visibility(node: dict) -> dict:
    """A node's evaluated state but its visibility, the inherited one and the property alike."""
    out = {p: v for p, v in node.items() if p != "visible"}
    if isinstance(out.get("properties"), dict):
        out["properties"] = {p: v for p, v in out["properties"].items() if p.lower() != "visible"}
    return out


class GridStopped(BaseException):
    """The observation cannot go on (its private daemon is blocked): no cell's handler records it."""


def states_beyond_presence(evaluated: list[dict]) -> int:
    """How many different evaluated states the frames hold, each node's visibility left out:
    putting a node on screen or taking it off is not an effect."""
    seen = set()
    for frame in evaluated:
        seen.add(json.dumps({k: _without_visibility(n) for k, n in frame["nodes"].items()}, sort_keys=True))
    return len(seen)


def picture(snapshot: dict) -> str:
    """A frame's snapshot as what it draws and where, to a thousandth: entity ids left out (they
    name, and do not draw), every number rounded."""
    def norm(o):
        if isinstance(o, dict):
            return {k: norm(v) for k, v in o.items() if k != "entity"}
        if isinstance(o, list):
            return [norm(v) for v in o]
        if isinstance(o, str) and o.startswith("f32:"):
            v = round(struct.unpack(">f", bytes.fromhex(o[4:]))[0], 3)
            return 0.0 if v == 0 else v
        return o
    return json.dumps(norm(snapshot), sort_keys=True)


def _build(runner, out: Path, scene, tag: str, pld_ir: str, floor: int = 0,
           placed: bool = False) -> tuple[dict | None, str]:
    """({"effect", "last"}, "") when the daemon builds the scene and its frames evaluate, else
    (None, "build CODE: message" or "evaluate CODE: message"). `effect` is the fewer of the
    different colour frames the frames draw (`pld-ir keys`' frame key, which leaves out entity
    ids) and the different evaluated states beyond visibility (asked only when the first is above
    `floor`, the control's, since the fewer cannot exceed it otherwise); `last` is the last frame's key,
    and with `placed`, `picture` is the last frame's `picture` (with the package and that frame, for
    `drawn_alike`)."""
    from palladion.client import DeadlineExceeded, QueueTimeout

    package = out / f"{tag}.pldn"
    try:
        built = runner.build(scene.to_wire(), package)
    except QueueTimeout as e:  # the private daemon is blocked: no later cell can be told apart from it
        raise GridStopped(f"the grid's daemon started no job within {DEADLINE:.0f} s; the observation stops") from e
    except DeadlineExceeded:  # the client has replaced the daemon
        return None, f"build DeadlineExceeded: no answer within {DEADLINE:.0f} s"
    if not built:
        diags = runner.report["jobs"][-1]["diagnostics"]
        d = diags[0] if diags else {}
        return None, f"build {d.get('code', '?')}: {d.get('message', '')}"
    try:
        frames = _run(pld_ir, "keys", str(package))
        drawn = len({f["frame_key"] for f in frames})
        if drawn > floor:
            drawn = min(drawn, states_beyond_presence(_run(pld_ir, "evaluate", str(package))))
        got = {"effect": drawn, "last": frames[-1]["frame_key"] if frames else ""}
        if placed and frames:
            p = subprocess.run([pld_ir, "snapshot", str(package), "--frame", str(frames[-1]["frame"])],
                               capture_output=True, text=True, timeout=DEADLINE)
            if p.returncode:
                raise _Unevaluated(f"evaluate snapshot: {p.stderr.strip()[:200]}")
            got["picture"] = picture(json.loads(p.stdout))
            got["package"], got["frame"] = package.read_bytes(), frames[-1]["frame"]
        return got, ""
    except _Unevaluated as e:
        return None, str(e)
    finally:
        package.unlink(missing_ok=True)


PIXELS = (960, 540)  # the CPU render `drawn_alike` compares at
FORMULA = ("kernel", "outputs", "params", "leaf_count")  # a snapshot's KernelGeometry but its grid
SHIFT = 0.1  # a channel apart by more than this is a different drawing: a shift of about a tenth of a pixel


def drawn_alike(pld_ir: str, a: dict, b: dict) -> str | None:
    """How two last frames are found to draw the same picture: "structure" when their `picture`s
    are equal, else "pixels" when both frames rendered on the CPU (`pld-overlay-pdl`, then
    `pld-tier0`) agree channel by channel within SHIFT, since one picture can be drawn as different
    draws (a whole's path, or its glyphs' paths, each in its own units); None when they differ.
    The CPU draws no 3D: a frame with a surface is compared by its draws, all but the formula of a
    surface that was revealed, which reads the shares it is drawn between
    (python/palladion/three_d/tests/test_solids.py holds that the whole of it is the surface).
    _Uncompared when the pixels cannot be had (no tools, a tool that fails or overruns, an image
    not of the expected size): that is no observation of the cell."""
    if a["picture"] == b["picture"]:
        return "structure"
    frames = [json.loads(p["picture"]) for p in (a, b)]
    if sum([_formulas_out(f) for f in frames]):
        return "structure" if frames[0] == frames[1] else None
    exe = Path(pld_ir).resolve()  # a build tree's cpp/ir/pld-ir has its tools in bin/; an installed one, beside it
    places = [exe.parent] + ([exe.parents[2] / "bin"] if len(exe.parents) > 2 else []) + \
             [HERE.parents[2] / "build" / "release" / "bin"]
    tools = next((t for t in places if (t / "pld-overlay-pdl").is_file() and (t / "pld-tier0").is_file()), None)
    if tools is None:
        raise _Uncompared(f"no pld-overlay-pdl and pld-tier0 beside {pld_ir} or in this checkout's build/release/bin")
    size = PIXELS[0] * PIXELS[1] * 4 * 4  # premultiplied RGBA float32
    try:
        with tempfile.TemporaryDirectory(prefix="pld-grid-pixels-") as d:
            images = []
            for tag, got in (("a", a), ("b", b)):
                package, pdl = Path(d) / f"{tag}.pldn", Path(d) / f"{tag}.pdl"
                package.write_bytes(got["package"])
                for cmd in ([str(tools / "pld-overlay-pdl"), str(package), "--frame", str(got["frame"]),
                             "--size", f"{PIXELS[0]}x{PIXELS[1]}", "--out", str(pdl)],
                            [str(tools / "pld-tier0"), "render", str(pdl), "--out", str(Path(d) / tag), "--frames", "0"]):
                    p = subprocess.run(cmd, capture_output=True, text=True, timeout=DEADLINE)
                    if p.returncode:
                        raise _Uncompared(f"{Path(cmd[0]).name} exited {p.returncode}: {p.stderr.strip()[:200]}")
                found = list(Path(d).glob(f"{tag}_f*_s*.f32"))
                if len(found) != 1 or found[0].stat().st_size != size:
                    raise _Uncompared(f"pld-tier0 wrote {[f.stat().st_size for f in found]} bytes, not one image of {size}")
                images.append(found[0].read_bytes())
    except (OSError, subprocess.TimeoutExpired) as e:
        raise _Uncompared(f"{type(e).__name__}: {e}") from e
    x, y = memoryview(images[0]).cast("f"), memoryview(images[1]).cast("f")
    return "pixels" if all(abs(u - v) <= SHIFT for u, v in zip(x, y)) else None


def _formulas_out(frame) -> int:
    """Leaves out of a `picture` what computes the points of each surface given as a formula; how many."""
    found = 0
    for v in frame.values() if isinstance(frame, dict) else frame if isinstance(frame, list) else ():
        found += _formulas_out(v)
    if isinstance(frame, dict) and "u_samples" in frame:
        for name in FORMULA:
            frame.pop(name, None)
        found += 1
    return found


class _Uncompared(Exception):
    """The pixels of two frames could not be compared."""


SELECTING = {  # each provider line's scene script: the selection an author writes, resolved, then a still scene
    "equation": "whole = MathTex('a^2', '+', 'b^2')\nmembers = whole[0].family_members_with_points()",
    "text": "whole = Text('Hello')\nmembers = whole[0].family_members_with_points()",
}


SELECTION_LINES = (4,)  # the script's line that selects and resolves: a refusal elsewhere is not the selection's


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
    if diag and diag.get("line") in SELECTION_LINES and Path(diag.get("file") or "").name == "selects.py":
        return {"outcome": "refused", "code": diag["code"], "detail": diag["message"].splitlines()[0][:300]}
    lines = [ln for ln in p.stderr.splitlines() if ln.strip() and not ln.startswith("palladion: ")]
    last = lines[-1] if lines else f"exit {p.returncode}"
    saw = last.split(":")[0].strip() if "Traceback" in p.stderr else f"exit {p.returncode}"
    return {"outcome": "gap", "saw": saw, "detail": last[:300]}


_CALL_LINES = None
PREREQUISITES = {"MoveToTarget": {"generate_target"}, "Restore": {"save_state"}}  # Manim members the call reads first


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

        text, called = str(e), {name} | PREREQUISITES.get(name, set())
        return any(r.form and r.name in called and r.form.rstrip(".") in text for r in ROWS)
    return " Fix: " in str(e)


def observe(pld_ir: str, only=None) -> dict[str, dict]:
    """Every cell's outcome on this checkout but those the release refuses: {"outcome",
    "code" | "saw", "detail"}."""
    from palladion.ir.diagnostics import DiagnosticError

    found = {}
    skip, still, rests = manim_refuses(), manim_still(), manim_rests()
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
                def control(subject: bool = True):
                    ck = (kind, name in recipe.BOTH_SHOWN, subject)
                    if ck not in controls:  # first: a fixture that does not build is no animation's outcome
                        try:
                            controls[ck] = _build(runner, out, cells.control_for(name, kind, subject), "control",
                                                  pld_ir, floor=-1)
                        except Exception as e:  # noqa: BLE001
                            controls[ck] = (None, f"{type(e).__name__}: {e}")
                    return controls[ck]

                placed = name in recipe.PLACED and key in rests  # held to rest only where the release ends there

                def at_rest():  # the still scene of the subject at rest: a selection alone, the rest hidden
                    ck = (kind, "at rest")
                    if ck not in controls:
                        try:
                            scene = cells.selection_still(kind) if kind in recipe.SELECTIONS else \
                                cells.control_for(name, kind)
                            controls[ck] = _build(runner, out, scene, "control", pld_ir, floor=-1, placed=True)
                        except Exception as e:  # noqa: BLE001
                            controls[ck] = (None, f"{type(e).__name__}: {e}")
                    return controls[ck]

                base, why = control()
                if base is not None and presence and kind in recipe.SELECTIONS:
                    base, why = at_rest()
                rest = None
                if base is not None and placed:
                    rest, why = at_rest()
                    base = None if rest is None else base
                if base is None:
                    found[key] = {"outcome": "gap", "saw": "no control", "detail": f"the {kind} control: {why}"[:300]}
                    continue
                try:
                    scene = cells.scene_for(name, kind)
                    got, failed = _build(runner, out, scene, "cell", pld_ir, floor=base["effect"], placed=placed)
                except DiagnosticError as e:
                    first = str(e).splitlines()[0][:300]
                    found[key] = ({"outcome": "refused", "code": e.code, "detail": first} if _at_author(e, name) else
                                  {"outcome": "gap", "saw": f"{e.code} away from the author's call", "detail": first})
                    continue
                except Exception as e:  # noqa: BLE001 - what an author meets, whatever it is
                    found[key] = {"outcome": "gap", "saw": type(e).__name__,
                                  "detail": (str(e).splitlines() or [""])[0][:300]}
                    continue
                alike, uncompared = "structure", ""  # how a cell held to its place is found there
                if not failed and not presence and placed and got["effect"] > base["effect"]:
                    try:
                        alike = drawn_alike(pld_ir, got, rest)
                    except _Uncompared as e:  # the draws differ, and the pixels are no help: as the draws say
                        alike, uncompared = None, str(e)
                if failed:
                    found[key] = {"outcome": "gap", "saw": failed.split(":")[0], "detail": failed[:300]}
                elif presence:  # Add's effect is its subject shown: its last frame is the still scene's that
                    # shows the subject (a selection alone, the rest of its whole hidden)
                    shows = got["last"] == base["last"]
                    found[key] = ({"outcome": "builds", "detail": "its last frame shows its subject"} if shows
                                  else {"outcome": "gap", "saw": "no effect",
                                        "detail": "its last frame does not show its subject as the control does"})
                elif alike is None:
                    found[key] = {"outcome": "gap", "saw": "misplaced",
                                  "detail": "its last frame does not draw its subject as the still scene of it at rest does"}
                    if uncompared:
                        found[key].update(uncompared=uncompared, detail="its last frame's draws differ from the still "
                                          f"scene's at rest, and its pixels were not compared: {uncompared}"[:300])
                elif got["effect"] > base["effect"]:
                    found[key] = {"outcome": "builds", "detail": f"draws {got['effect']}, control {base['effect']}"}
                    if alike == "pixels":  # at its place only as drawn: its draws differ from the still scene's
                        found[key].update(by="pixels", detail=found[key]["detail"] + ", at its place in pixels")
                elif key in still:
                    found[key] = {"outcome": "no-op",
                                  "detail": f"draws {got['effect']}, control {base['effect']}, as Manim's run"}
                else:
                    found[key] = {"outcome": "gap", "saw": "no effect",
                                  "detail": f"draws {got['effect']}, control {base['effect']}"}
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
        if g.get("by") != r.get("by"):  # a build at its place by its draws, or only in pixels
            was, now = (f"{x} (at its place {'in pixels' if h.get('by') == 'pixels' else 'by its draws'})"
                        if h["outcome"] == "builds" else x for x, h in ((was, r), (now, g)))
        if RANK[g["outcome"]] < RANK[r["outcome"]]:
            worse.append(f"{key}: {now} where outcomes.toml records {was}; owner {owner}. {g['detail']}")
        elif RANK[g["outcome"]] > RANK[r["outcome"]]:
            better.append(f"{key} now {now} (outcomes.toml records {was}): flip its line in "
                          f"tests/parity/authoring/outcomes.toml in this head")
        elif g["outcome"] != r["outcome"] or g.get("by") != r.get("by") or (
                (g.get("code"), g.get("saw")) != (r.get("code"), r.get("saw")) and g["outcome"] not in ("builds", "no-op")):
            moved.append(f"{key}: {now} where outcomes.toml records {was}. {g['detail']}")
    return worse, better, moved
