"""The updater emitter's tests on V3's compile (C3 AD7, AD13; V5): the marker of a test
that waits on a seam of `palladion.animation.updaters` (`pending`), and the fixtures the
tests name. The seams call V3's landed reads (`Compiler.suspenders`, `suspension_spans`,
`suspended`, `live`, `on_lists`, and `brief`, the ids of intervals of a fixed length that
round to no frames, which `suspension_spans` leaves out), and the emitter fills the
compile's two hooks on import.

- `hooks`, `classing`, `suspending`: name what a test reads; they install nothing.
- `emitting`: names V3's `Compiler.on_lists`, which `schedule.on_lists` reads.
- `entering`: a test's own `on_lists` answers by handle (`entering[h] = OnLists(...)`),
  given before V3's read."""

from __future__ import annotations

import pytest

from palladion.animation.updaters import WAITING


def pending(seam: str, why: str = ""):
    """Marks a test that waits for `updaters.<seam>`'s read of V3's compile."""
    return pytest.mark.xfail(strict=True, raises=WAITING[seam],
                             reason=f"waits for updaters' seam {seam!r} (V3){f': {why}' if why else ''}")


@pytest.fixture
def hooks():
    """The compile's two updater hooks, which the emitter fills on import (`_install`)."""


@pytest.fixture
def emitting(hooks):
    """V3's `Compiler.on_lists`, read by `schedule.on_lists`."""


@pytest.fixture
def entering(monkeypatch, emitting):
    """A test's own answers of `on_lists`, by handle: `entering[h] = OnLists(...)`, given
    before V3's read."""
    from palladion.timeline import compile as K

    answers: dict = {}
    real = K.Compiler.__init__

    def init(self, *a, **kw):
        real(self, *a, **kw)
        self.__dict__["_on_lists_answers"] = {id(h): v for h, v in answers.items()}

    monkeypatch.setattr(K.Compiler, "__init__", init)
    read = getattr(K.Compiler, "on_lists", None)
    if read is not None:
        def on_lists(self, handle):
            got = self.__dict__.get("_on_lists_answers", {}).get(id(handle))
            return got if got is not None else read(self, handle)

        monkeypatch.setattr(K.Compiler, "on_lists", on_lists)
    return answers


@pytest.fixture
def classing(emitting):
    """V3's `Compiler.suspenders`, read by `schedule.suspenders`."""


@pytest.fixture
def suspending(classing):
    """V3's `Compiler.live` and `Compiler.suspension_spans`, read by `updaters`."""
