"""What V3 turns green for the updater emitter (C3 AD7, AD13; V5): a strict expected
failure raised by one of `palladion.animation.updaters`'s seams and by nothing else, and the
installs a test uses until V3's reads land (branch `c3/v3-suspenders`), each in the shape
V3's read returns, so that the switch is a deletion.

- `emitting`: the compile's two hooks, `Mobject._plan_updaters(compiler, handles)` before
  its leaves' clips are written and `Mobject._emit_updaters(compiler, handles)` after,
  each handed the scene's reached handles in update order.
- `classing`: `updaters.suspenders` answered as V3's `Compiler.suspenders(node, prop=None)`:
  each leaf whose suspension holds the node, with the interval it suspends over (a lagged
  group's member answers as its group, with the group's span).
- `suspending`: `classing`, V3's `Compiler.live(node, prop, item)` as a record of the
  declarations, and `updaters.suspension_spans` answered as V3's
  `Compiler.suspension_spans(node, prop=None)` where no two suspensions cluster: `((item,),
  interval)` per suspender, less those declared live (with `prop` None, for any property)."""

from __future__ import annotations

import pytest

from palladion.animation import updaters
from palladion.animation.updaters import WAITING


def pending(seam: str, why: str = ""):
    """Marks a test that waits for `updaters.<seam>`'s read of V3's compile."""
    return pytest.mark.xfail(strict=True, raises=WAITING[seam],
                             reason=f"waits for updaters' seam {seam!r} (V3){f': {why}' if why else ''}")


@pytest.fixture
def emitting(monkeypatch):
    from palladion.mobject.membership import reachable
    from palladion.timeline import compile as K

    leaves = K.Compiler.emit_leaves

    def emit_leaves(self):
        handles = reachable(list(self.s._handles) + self.s._timeline_handles())
        updaters.plan(self, handles)
        leaves(self)
        updaters.emit(self, handles)

    monkeypatch.setattr(K.Compiler, "emit_leaves", emit_leaves)


def suspenders_as_v3(compiler, node, prop=None) -> list:
    """V3's `Compiler.suspenders` on this base: the suspending leaves whose suspension holds
    `node`, each with its interval (the leaves `emit_leaves` suspends, `compiler.suspending`)."""
    pairs = [(a, iv) for a, iv in compiler.leaves] + [(a, iv) for *_, a, iv in compiler.remapped]
    return [(a, iv) for a, iv in pairs if id(node) in compiler._suspended_ids(a)]


def suspension_spans_as_v3(compiler, node, prop=None) -> list:
    """V3's `Compiler.suspension_spans` where no two suspensions of `node` cluster."""
    live = compiler.__dict__.get("_live_as_v3", set())
    return [((a,), iv) for a, iv in suspenders_as_v3(compiler, node)
            if (id(node), prop, id(a)) not in live and (prop is not None or not any(
                n == id(node) and x == id(a) for n, _, x in live))]


def live_as_v3(compiler, node, prop, item) -> None:
    """V3's `Compiler.live`, recorded for the double of `suspension_spans`."""
    compiler.__dict__.setdefault("_live_as_v3", set()).add((id(node), prop, id(item)))


@pytest.fixture
def classing(monkeypatch, emitting):
    monkeypatch.setattr(updaters, "suspenders", suspenders_as_v3)


@pytest.fixture
def suspending(monkeypatch, classing):
    from palladion.timeline import compile as K

    monkeypatch.setattr(K.Compiler, "live", live_as_v3, raising=False)
    monkeypatch.setattr(updaters, "suspension_spans", suspension_spans_as_v3)
