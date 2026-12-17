"""palladion.tex — mathematics text (C3 AD1, AD9, AD10; V6).

`MathTex`, `Tex` and `SingleStringMathTex` are one equation node each; parts and
selections by TeX substring and by syntax node are collections of glyph nodes,
declared only where used. Structure comes from the measure provider's `structure`
question (`structure.py`): `TypesetToolProvider` over the typesetting library's tool
until K9's `measure` returns it.
"""

from .mathtex import MathTex, SingleStringMathTex, Tex
from .parts import TexGlyph, TexSelection
from .structure import Item, RecordedStructure, Structure, SyntaxNode, TypesetToolProvider, typeset_tool
from .titles import BulletedItem, BulletedList, Title

# What `from palladion import *` gives authors (vocabulary.py); the providers and the
# part classes are imported by name, as `palladion.tex.<name>`.
__all__ = ["MathTex", "Tex", "SingleStringMathTex", "Title", "BulletedList", "BulletedItem"]

# M2: numbers (`numbers.py`; their digits `digits.py`, arrangement `arrangement.py`, following form `following.py`).
from .numbers import DecimalNumber, Integer, Variable  # noqa: E402

__all__ += ["DecimalNumber", "Integer", "Variable"]

# M3: matrices (`matrix.py`) and brace labels (`brace_label.py`); tables are `palladion.table`'s.
from .matrix import DecimalMatrix, IntegerMatrix, Matrix, MobjectMatrix, get_det_text  # noqa: E402
from .brace_label import BraceLabel, BraceText  # noqa: E402

__all__ += ["Matrix", "DecimalMatrix", "IntegerMatrix", "MobjectMatrix", "get_det_text", "BraceLabel", "BraceText"]

# M2 part 2: a number's value on the timeline (`changing.py`).
from .changing import ChangeDecimalToValue, ChangingDecimal  # noqa: E402

__all__ += ["ChangingDecimal", "ChangeDecimalToValue"]
