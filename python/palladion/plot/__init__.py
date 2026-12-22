"""Coordinate systems, plots and fields (C3 AD1; V7).

See NOTICE.md for the modules ported from Manim CE and their licence.
"""

from ._ranges import *  # noqa: F401,F403
from ._ranges import __all__ as _ranges_names
from .axes import *  # noqa: F401,F403
from .axes import __all__ as _axes
from .field import *  # noqa: F401,F403
from .field import __all__ as _field
from .functions import *  # noqa: F401,F403
from .functions import __all__ as _functions
from .live_range import *  # noqa: F401,F403
from .live_range import __all__ as _live_range
from .number_line import *  # noqa: F401,F403
from .number_line import __all__ as _number_line
from .plane import *  # noqa: F401,F403
from .plane import __all__ as _plane
from .scale import *  # noqa: F401,F403
from .scale import __all__ as _scale
from .trail import *  # noqa: F401,F403
from .trail import __all__ as _trail

__all__ = [*_axes, *_field, *_functions, *_live_range, *_number_line, *_plane, *_ranges_names, *_scale, *_trail]
