"""The one handle call in progress (M1's page, section 4.1): a stepped bake's call of an
updater on the author's object, or of an admitted `Do`, from entry to return, refusal or
exception. Its value is the call's context; None outside one.

Its readers are the SDK's state primitives, and only they consult it (section 4.1's field
contract): `handle.py` (`Mobject._frame_edit`, `_shift_own`, `_affine_own`, `visible`,
`_guard_edit`, `_set_members`, `live`), `animate.py` (`_LiveView._in_call`: a `.live` read run in a
call, a saved method's included), `placement.py` (`_view_boxes`, `_reduced`, `shift`,
`rotate`, `apply_points_function_about_point`), `vmobject.py` (`_view`, `_point_groups`,
`_shift_own`, `_affine_own`), `style.py` (`_get_paint`, `_set_paint`, `z_index`), `tracker.py`
(`_get_tracked`, `_set_tracked`, `increment_value`, `_apply`), and `constant_points.py`
(`servable`, `serve`, `local`, `world`) per its row; the migrated reads in `dashed.py`
(`_dash_placement`, `_manim_dash_pieces`), `line.py` (`Arrow.scale`), `number_line.py` and
`timeline/view.py`; `copying.py` (`copy_handle`, refused in a call by any route); and the
bake's `running.concrete` (a captured read, refused in a call). A new reader is an amendment
of that contract. With no context, each reads and edits as it always has, and nothing is
recorded.

A leaf: it imports nothing from `palladion`."""

from __future__ import annotations

from contextvars import ContextVar

CALL: ContextVar = ContextVar("palladion_handle_call", default=None)
# How many stepped bake calls are active in any thread (kept by `animation.bake._active`, with
# `core.nodes._ANY`): a hint read before `CALL`, so a reader with no call active pays one module
# read. A context that holds a call (a thread made in one) is only reached while the count is up.
ANY = 0
