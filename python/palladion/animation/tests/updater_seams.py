"""What V3 turns green for the updater emitter (C3 AD7, AD13; V5): a strict expected
failure raised by one of `palladion.animation.updaters`'s seams and by nothing else, and the
two installs a test uses until V3's reads land.

- `emitting`: the compile's call into the emitter, as V3's compile will make it (after its
  leaves' clips are written, `Compiler.EMITS_UPDATERS`).
- `suspending`: `updaters.suspenders` answered in the shape V3's `Compiler.suspenders(node,
  prop=None)` returns (branch `c3/v3-suspenders`): each leaf whose suspension holds the node,
  with the interval it suspends over (a lagged group's member answers as its group, with the
  group's span)."""

from __future__ import annotations

import pytest

from palladion.animation import updaters
from palladion.animation.updaters import WAITING

GOLDEN = "V10's suspension golden (tests/parity/goldens/v10_suspension.json) is not recorded yet"


def pending(seam: str, why: str = ""):
    """Marks a test that waits for `updaters.<seam>`'s read of V3's compile."""
    return pytest.mark.xfail(strict=True, raises=WAITING[seam],
                             reason=f"waits for updaters' seam {seam!r} (V3){f': {why}' if why else ''}")


def golden_pending(why: str = ""):
    """Marks a test that holds a built scene to V10's suspension golden, not recorded yet."""
    return pytest.mark.xfail(strict=True, raises=FileNotFoundError, reason=f"{GOLDEN}{f': {why}' if why else ''}")


@pytest.fixture
def emitting(monkeypatch):
    from palladion.timeline import compile as K

    leaves = K.Compiler.emit_leaves

    def emit_leaves(self):
        leaves(self)
        updaters.emit(self)

    monkeypatch.setattr(K.Compiler, "EMITS_UPDATERS", True, raising=False)
    monkeypatch.setattr(K.Compiler, "emit_leaves", emit_leaves)


def suspenders_as_v3(compiler, node, prop=None) -> list:
    """V3's `Compiler.suspenders` on this base: the suspending leaves whose suspension holds
    `node`, each with its interval (`compiler.suspending`, which `emit_leaves` writes)."""
    return [(a, iv) for a, iv in compiler.suspending if id(node) in compiler._suspended_ids(a)]


@pytest.fixture
def suspending(monkeypatch, emitting):
    monkeypatch.setattr(updaters, "suspenders", suspenders_as_v3)
