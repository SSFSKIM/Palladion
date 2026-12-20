"""palladion.plot — coordinate systems and plots (C3 AD1; V7). Each module mirrors one
of Manim CE 0.20.1's and is a port of it (MIT; licence and what was ported in this
directory: NOTICE.md)."""

from .axes import *  # noqa: F401,F403
from .axes import __all__ as _axes
from .field import *  # noqa: F401,F403
from .field import __all__ as _field
from .functions import *  # noqa: F401,F403
from .functions import __all__ as _functions
from .number_line import *  # noqa: F401,F403
from .number_line import __all__ as _number_line
from .plane import *  # noqa: F401,F403
from .plane import __all__ as _plane
from .scale import *  # noqa: F401,F403
from .scale import __all__ as _scale

__all__ = [*_axes, *_field, *_functions, *_number_line, *_plane, *_scale]
