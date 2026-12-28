"""C3's export list (C3 AD1): what `from palladion import *` gives an author.

Each subpackage's `__all__` is what it gives authors, and this module is their join,
in the order imported here. A child of C3 adds its subpackage with one import pair
below and from then on edits only its own `__init__.py`. Two subpackages exporting one
name is an ImportError naming both. `compat` comes last: the Manim names that have no
counterpart of their shape, each raising MANIM_IDIOM with the form to write.

`palladion/__init__.py` (C1's) re-exports this list, beside `run`, the package's own
entry point, which is not part of the vocabulary.
"""

import sys

from palladion.theme import *  # noqa: F401,F403
from palladion.theme import __all__ as _theme
from palladion.rate import *  # noqa: F401,F403
from palladion.rate import __all__ as _rate
from palladion.mobject import *  # noqa: F401,F403
from palladion.mobject import __all__ as _mobject
from palladion.ground import *  # noqa: F401,F403
from palladion.ground import __all__ as _ground
from palladion.paint import *  # noqa: F401,F403
from palladion.paint import __all__ as _paint
from palladion.geometry import *  # noqa: F401,F403
from palladion.geometry import __all__ as _geometry
from palladion.light import *  # noqa: F401,F403
from palladion.light import __all__ as _light
from palladion.painting import *  # noqa: F401,F403
from palladion.painting import __all__ as _painting
from palladion.timeline import *  # noqa: F401,F403
from palladion.timeline import __all__ as _timeline
from palladion.animation import *  # noqa: F401,F403
from palladion.animation import __all__ as _animation
from palladion.layout import *  # noqa: F401,F403
from palladion.layout import __all__ as _layout
from palladion.plot import *  # noqa: F401,F403
from palladion.plot import __all__ as _plot
from palladion.tex import *  # noqa: F401,F403
from palladion.tex import __all__ as _tex
from palladion.text import *  # noqa: F401,F403
from palladion.text import __all__ as _text
from palladion.three_d import *  # noqa: F401,F403
from palladion.three_d import __all__ as _three_d
from palladion.scale import *  # noqa: F401,F403
from palladion.scale import __all__ as _scale
from palladion.field import *  # noqa: F401,F403
from palladion.field import __all__ as _field
from palladion.rows import *  # noqa: F401,F403
from palladion.rows import __all__ as _rows
from palladion.flow import *  # noqa: F401,F403
from palladion.flow import __all__ as _flow
from palladion.turns import *  # noqa: F401,F403
from palladion.turns import __all__ as _turns
from palladion.claims import *  # noqa: F401,F403
from palladion.claims import __all__ as _claims
from palladion.shader import *  # noqa: F401,F403
from palladion.shader import __all__ as _shader
from palladion.water import *  # noqa: F401,F403
from palladion.water import __all__ as _water
from palladion.rig import *  # noqa: F401,F403
from palladion.rig import __all__ as _rig
from palladion.figures import *  # noqa: F401,F403
from palladion.figures import __all__ as _figures
from palladion.branch import *  # noqa: F401,F403
from palladion.branch import __all__ as _branch
from palladion.table import *  # noqa: F401,F403
from palladion.table import __all__ as _table
from palladion.listing import *  # noqa: F401,F403
from palladion.listing import __all__ as _listing
from palladion.film import *  # noqa: F401,F403
from palladion.film import __all__ as _film
from palladion.results import *  # noqa: F401,F403
from palladion.results import __all__ as _results
from palladion.assets import *  # noqa: F401,F403
from palladion.assets import __all__ as _assets
from palladion.maps import *  # noqa: F401,F403
from palladion.maps import __all__ as _maps
from palladion.compat import *  # noqa: F401,F403,E402 (last: the idioms)
from palladion.compat import __all__ as _compat


def _join(namespace: dict) -> list[str]:
    """The `__all__` of every subpackage imported above, in order: each `_<name>` bound
    to `palladion.<name>.__all__`."""
    out: dict[str, str] = {}
    for var, names in list(namespace.items()):
        pkg = sys.modules.get(f"palladion.{var[1:]}") if var.startswith("_") else None
        if pkg is None or getattr(pkg, "__all__", None) is not names:
            continue
        for n in names:
            if n in out:
                raise ImportError(f"palladion.{out[n]} and palladion.{var[1:]} both export {n!r}")
            out[n] = var[1:]
    return list(out)


__all__ = _join(globals())
