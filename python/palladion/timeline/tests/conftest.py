"""`pld-ir` for the timeline's tests: PALLADION_PLD_IR, else this checkout's release
build. Without one these tests skip, unless PALLADION_REQUIRE_PLD_IR=1 (C3's job)."""

from __future__ import annotations

import json
import os
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[4]


def _pld_ir() -> str | None:
    p = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    return p if os.path.isfile(p) else None


class PldIr:
    def __init__(self, exe: str, tmp: Path):
        self.exe, self.tmp = exe, tmp

    def build(self, scene, name: str = "scene") -> subprocess.CompletedProcess:
        wire = self.tmp / f"{name}.wire"
        wire.write_bytes(scene.to_wire())
        return subprocess.run([self.exe, "build", str(wire), "-o", str(self.tmp / f"{name}.pldn")],
                              capture_output=True, text=True)

    def baked(self, name: str = "scene") -> dict:
        out = subprocess.run([self.exe, "dump", str(self.tmp / f"{name}.pldn")], capture_output=True, text=True,
                             check=True)
        return json.loads(out.stdout)["baked"]

    def spans(self, name: str = "scene") -> list[tuple[str, int, int]]:
        """(label, start, end) of every interval, solved in frames, in the scene's order."""
        out = subprocess.run([self.exe, "dump", str(self.tmp / f"{name}.pldn")], capture_output=True, text=True,
                             check=True)
        d = json.loads(out.stdout)
        labels = [iv.get("label", "") for iv in d["composition"]["timing"]["intervals"]]
        return [(lab, s["start"], s["end"]) for lab, s in zip(labels, d["baked"]["solved"], strict=True)]

    def entities(self, frame: int, name: str = "scene") -> set[int]:
        """The entities drawn in the overlay at `frame`."""
        out = subprocess.run([self.exe, "snapshot", str(self.tmp / f"{name}.pldn"), "--frame", str(frame)],
                             capture_output=True, text=True, check=True)
        steps = json.loads(out.stdout)["overlay"]["steps"]
        return {d["entity"] for st in steps for d in st.get("draws", [])}


@pytest.fixture
def pld_ir(tmp_path: Path) -> PldIr:
    exe = _pld_ir()
    if exe is None:
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir (build the release preset, or set PALLADION_PLD_IR)")
    return PldIr(exe, tmp_path)


@pytest.fixture
def says(tmp_path, monkeypatch):
    """`says(scene, times, length)`: a narration of `length` seconds whose words `w0`, `w1`, ... are said at `times`."""
    from palladion.narration import rehearsal
    from palladion_materializer.blobstore.local import BlobStore

    def make(scene, times, length):
        def estimate(spec):
            words, at, flicks = [], 0, rehearsal.FLICKS_PER_SECOND
            for token, t in zip(spec["text"].split(), times, strict=True):
                words.append({"c0": at, "c1": at + len(token), "t0": round(t * flicks), "t1": round((t + .01) * flicks),
                              "w": token})
                at += len(token) + 1
            return words, round(length * flicks)

        monkeypatch.setattr(rehearsal, "estimate", estimate)
        scene.rehearse, scene.blob_store = True, BlobStore(tmp_path / "blobs")
        return scene.narrate("voice", " ".join(f"w{i}" for i in range(len(times))))

    return make


@pytest.fixture
def remove_class(monkeypatch) -> type:
    """V5's `Remove`, or the stand-in in its place (`remove_standin.install`)."""
    from palladion.timeline.tests import remove_standin

    return remove_standin.install(monkeypatch)


def solver_required(monkeypatch, require: bool):
    """`needs_solver`'s body, a generator a test can drive: skips (or, where `require`, fails)
    without a solver; yields the compilers that reached step 3 while the solver was not
    hidden by the test itself (`windows_route`, a patched `solve.tool`); on resuming, fails
    where `require` and one of them took the windows route."""
    from palladion.timeline import compile as C
    from palladion.timeline import solve

    if solve.tool() is None:
        if require:
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir to solve with: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir to solve with (build the release preset, or set PALLADION_PLD_IR)")
    seen: list = []
    real, real_tool = C.Compiler._solve_now, solve.tool

    def solve_now(self):
        if solve.tool is real_tool:
            seen.append(self)
        return real(self)

    monkeypatch.setattr(C.Compiler, "_solve_now", solve_now)
    yield seen
    if require:
        windows = [c for c in seen if c.order_route == "windows"]
        if windows:
            pytest.fail(f"PALLADION_REQUIRE_PLD_IR=1 and {len(windows)} compile(s) of this test ordered by the "
                        "windows route: no solver answered")


@pytest.fixture
def needs_solver(monkeypatch):
    """For a test of the solved route (the solve page's B7): skips without a solver
    (`solve.tool()`), unless PALLADION_REQUIRE_PLD_IR=1 (C3's job), where it fails. There,
    a compile in the test whose order route is "windows" (no solver answered, so the model
    answered from the tree; `Compiler.order_route`) fails the test too, as does a
    `solve.WindowsRouteUnanswered` it raises (nothing catches it); a route of "none"
    (nothing to order) passes. Yields the compilers that reached step 3, in order."""
    yield from solver_required(monkeypatch, os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1")


@pytest.fixture
def windows_route(monkeypatch) -> None:
    """Hides the solver (`solve.tool()` finds none), so every compile in the test takes the
    windows route: the scene-list model orders a `Parallel` by the windows the tree proves,
    as before the solve was asked (the route a bare checkout takes)."""
    from palladion.timeline import solve

    monkeypatch.setattr(solve, "tool", lambda: None)


@pytest.fixture
def beyond_proved(monkeypatch) -> None:
    """The scene-list model's mechanics on a group shape outside its proved set (a group
    nested in a Parallel, or a leaf beside a Parallel's play that does not begin with it), with
    the fail-closed rule lifted for the test (`listpresence._unproved`):
    what these tests pin is the model's own machinery there (its order stops, its reads of
    the solve), which the default never reaches, the shape being the tree's."""
    from palladion.timeline import listpresence

    monkeypatch.setattr(listpresence, "_unproved", lambda root: None)
