"""C3's export list (C3 AD1): what `from palladion import *` gives an author.

`palladion/__init__.py` re-exports this module with one line. Each child of C3 adds its
names here as they land; V3's M4 generates the coverage test against it.
"""

from palladion.animation import FadeIn, SpringTo
from palladion.layout import Flex, Grid
from palladion.mobject import Group, InWorld, Mobject, VGroup, VMobject
from palladion.plot import Axes
from palladion.rate import *  # noqa: F401,F403
from palladion.rate import __all__ as _rate
from palladion.tex import MathTex
from palladion.text import Text
from palladion.theme import *  # noqa: F401,F403
from palladion.theme import __all__ as _theme
from palladion.three_d import ParametricSurface
from palladion.timeline import Hold, Parallel, Scene, Sequential, Wait

__all__ = ["Scene", "Sequential", "Parallel", "Wait", "Hold", "FadeIn", "SpringTo", "Mobject", "VMobject", "Group",
           "VGroup", "InWorld", "MathTex", "Text", "Flex", "Grid", "Axes", "ParametricSurface", *_rate, *_theme]

# V6 (mathematics text).
from palladion.tex import BulletedList, SingleStringMathTex, Tex, Title  # noqa: E402

__all__ += ["Tex", "SingleStringMathTex", "Title", "BulletedList"]

# V6's M2 (numbers).
from palladion.tex import DecimalNumber, Integer, Variable  # noqa: E402

__all__ += ["DecimalNumber", "Integer", "Variable"]
