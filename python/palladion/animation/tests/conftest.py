"""`pld-ir` for the animation tests, which compare evaluation of a built package:
PALLADION_PLD_IR, else this checkout's release build. Without one these tests skip,
unless PALLADION_REQUIRE_PLD_IR=1 (C3's job).

The updater tracer's and admission's modules (`test_updater*.py`, `test_updaters.py`, and the
release-parity sample's pinned refusals, `test_release_parity_sample.py`) run
with the Python stepped bake withheld: they assert the admission's verdict, which a one-run
compile otherwise meets as the bake's `BAKE_NEEDS_RUNNER`, its facts carried there. A test there
that asks for `bake_on` runs with the bake as every scene has it."""

from __future__ import annotations

import os
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[4]


@pytest.fixture(scope="session")
def pld_ir() -> str:
    exe = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.isfile(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir (build the release preset, or set PALLADION_PLD_IR)")
    return exe


@pytest.fixture(autouse=True)
def _admission_alone(request):
    name = request.node.module.__name__.rpartition(".")[2] if request.node.module else ""
    if not (name.startswith("test_updater") or name in ("test_updaters", "test_release_parity_sample")) \
            or "bake_on" in request.fixturenames:
        yield
        return
    from palladion.animation import bake

    with bake._withheld():
        yield


@pytest.fixture
def bake_on():
    """The Python stepped bake as every scene has it, in a module that otherwise withholds it."""


@pytest.fixture
def route_back(monkeypatch):
    """The route back from Phase 1 (main's ruling), kept behind its refusal as the evidence BX's M3 starts from:
    the served reads on (`bake._SERVING`) and C3's whole-scene rule in place of Phase 1's
    (`bake._refuse_unrecorded` for `bake._refuse_beside_animation`). A test that plays beside a baked updater
    asks for it to check the bake's machinery there; what the build itself does with such a scene is
    test_bake_phase1.py's."""
    from palladion.animation import bake

    monkeypatch.setattr(bake, "_SERVING", True)
    monkeypatch.setattr(bake, "_refuse_beside_animation",
                        lambda compiler, handles, whole=True, **_: bake._refuse_unrecorded(compiler, handles, whole))
