"""palladion.geometry — Manim's plain shapes, under Manim's names, with Manim's control
points (C3 V4; AD4). Each module mirrors one of Manim CE 0.20.1's and is a port of it
(MIT; licences and what was ported in this directory: NOTICE.md)."""

from .arc import *  # noqa: F401,F403
from .arc import __all__ as _arc
from .boundary import *  # noqa: F401,F403
from .boundary import __all__ as _boundary
from .brace import *  # noqa: F401,F403
from .brace import __all__ as _brace
from .dashed import *  # noqa: F401,F403
from .dashed import __all__ as _dashed
from .frame import *  # noqa: F401,F403
from .frame import __all__ as _frame
from .labeled import *  # noqa: F401,F403
from .labeled import __all__ as _labeled
from .line import *  # noqa: F401,F403
from .line import __all__ as _line
from .polygram import *  # noqa: F401,F403
from .polygram import __all__ as _polygram
from .shape_matchers import *  # noqa: F401,F403
from .shape_matchers import __all__ as _shape_matchers
from .shapes import *  # noqa: F401,F403
from .shapes import __all__ as _shapes
from .svg_path import *  # noqa: F401,F403
from .svg_path import __all__ as _svg_path
from .tips import *  # noqa: F401,F403
from .tips import __all__ as _tips

__all__ = [*_arc, *_line, *_polygram, *_tips, *_shape_matchers, *_frame, *_labeled, *_brace, *_dashed, *_boundary, *_shapes, *_svg_path]
