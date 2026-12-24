"""palladion.text — text (C3 AD1). `Text`, whose letters are its members (V6 M6), and what is made of it."""

from .markup import MarkupText
from .paragraph import Paragraph
from .text import Text, TextGlyph

__all__ = ["Text", "Paragraph", "MarkupText"]
