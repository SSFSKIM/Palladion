"""The one handle call in progress (M1's page, section 4.1): a stepped bake's call of an
updater on the author's object, or of an admitted `Do`, from entry to return, refusal or
exception. Its value is the call's context; None outside one.

Its readers are the SDK's state primitives and score guards. The latter refuse writes
of authored state during admission (`TRACING`) as well as during a step or Do (`CALL`).
The state primitives (section 4.1's field contract):
`handle.py` (`Mobject._frame_edit`, `_shift_own`, `_affine_own`, `visible`,
`_guard_edit`, `_set_members`, `live`), `animate.py` (`_LiveView._in_call`: a `.live` read run in a
call, a saved method's included), `placement.py` (`_view_boxes`, `_reduced`, `shift`,
`rotate`, `apply_points_function_about_point`), `vmobject.py` (`_view`, `_point_groups`,
`_shift_own`, `_affine_own`), `style.py` (`_get_paint`, `_set_paint`, `z_index`), `tracker.py`
(`_get_tracked`, `_set_tracked`, `increment_value`, `_apply`), and `constant_points.py`
(`servable`, `serve`, `local`, `world`) per its row; the migrated reads in `dashed.py`
(`_dash_placement`, `_manim_dash_pieces`), `line.py` (`Arrow.scale`), `number_line.py` and
`timeline/view.py`; each reads its own module's `_IN_CALL` (`register`) before `CALL`; `copying.py` (`copy_handle`, refused in a call by any route); and the
bake's `running.concrete` (a captured read, refused in a call). A new reader is an amendment
of that contract. With no context, each reads and edits as it always has, and nothing is
recorded.

A leaf: it imports nothing from `palladion`."""

from __future__ import annotations

import threading
from contextvars import ContextVar

CALL: ContextVar = ContextVar("palladion_handle_call", default=None)


class _Tracing(threading.local):
    # All traces on the current call stack, even in a fresh context (updaters._run).
    traces = ()


TRACING = _Tracing()


def guard_score(what: str) -> None:
    """Check where an SDK operation writes the score, not where it was bound.
    A trace runs on views, not the frame's journal, but the score is equally fixed."""
    if (call := CALL.get()) is not None:
        call.refuse_timeline_edit(what)
    if traces := TRACING.traces:
        traces[-1].refuse_timeline_edit(what)


# How many stepped bake calls are active in any thread (kept by `animation.bake._active`, with
# `core.nodes._ANY`, under `LOCK`). A context that holds a call (a thread made in one) is only
# reached while the count is up.
ANY = 0
LOCK = threading.Lock()
# Each hook module's own hint, `_IN_CALL` in its globals, true while the count is above 0: a hook
# reads it (one global load) before `CALL`, so a reader with no call active pays that load alone.
# A hint only: a hook that finds it true still reads `CALL`. By module name.
HOOKS: dict[str, dict] = {}


def register(module_globals: dict) -> None:
    """Gives a hook module its `_IN_CALL`, kept by `count`: called once, at its import."""
    with LOCK:
        module_globals["_IN_CALL"] = ANY > 0
        HOOKS[module_globals["__name__"]] = module_globals


def count(by: int) -> None:
    """The count moved by `by`, the hook modules' hints set where it crosses 0. The caller holds
    `LOCK` (`animation.bake._active`, which moves `core.nodes._ANY` with it)."""
    global ANY
    was = ANY > 0
    ANY += by
    if (ANY > 0) != was:
        for g in HOOKS.values():
            g["_IN_CALL"] = ANY > 0
