"""Coordinate systems, plots and fields (C3 AD1; V7).

See NOTICE.md for the modules ported from Manim CE and their licence.
"""

from ._ranges import *  # noqa: F401,F403
from ._ranges import __all__ as _ranges_names
from .aligned import *  # noqa: F401,F403
from .aligned import __all__ as _aligned
from .axes import *  # noqa: F401,F403
from .axes import __all__ as _axes
from .bar_chart import *  # noqa: F401,F403
from .bar_chart import __all__ as _bar_chart
from .bars import *  # noqa: F401,F403
from .bars import __all__ as _bars
from .color_bar import *  # noqa: F401,F403
from .color_bar import __all__ as _color_bar
from .crowd import *  # noqa: F401,F403
from .crowd import __all__ as _crowd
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
from .sample_space import *  # noqa: F401,F403
from .sample_space import __all__ as _sample_space
from .scale import *  # noqa: F401,F403
from .scale import __all__ as _scale
from .streams import *  # noqa: F401,F403
from .streams import __all__ as _streams
from .trail import *  # noqa: F401,F403
from .trail import __all__ as _trail

__all__ = [*_aligned, *_axes, *_bar_chart, *_bars, *_color_bar, *_crowd, *_field, *_functions, *_live_range, *_number_line, *_plane,
           *_ranges_names, *_sample_space, *_scale, *_streams, *_trail]
