"""palladion.theme — Manim's constants by value and the default theme (C3 AD1, owner V3)."""

from .colors import *  # noqa: F401,F403
from .colors import __all__ as _colors
from .text import (BOLD, BOOK, HEAVY, ITALIC, LIGHT, MEDIUM, NORMAL, OBLIQUE, SEMIBOLD, SEMILIGHT, THIN,  # noqa: F401
                   ULTRABOLD, ULTRAHEAVY, ULTRALIGHT)

__all__ = [*_colors, "NORMAL", "BOLD", "ITALIC", "OBLIQUE", "THIN", "ULTRALIGHT", "LIGHT", "SEMILIGHT", "BOOK",
           "MEDIUM", "SEMIBOLD", "ULTRABOLD", "HEAVY", "ULTRAHEAVY"]
