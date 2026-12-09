"""palladion.table — tables (C3 AD1, AD2; V6 M3).

`Table`, `MathTable`, `MobjectTable`, `IntegerTable` and `DecimalTable`: entries on a
grid between lines, each row and column a collection over the same entries (`table.py`).
Matrices are `palladion.tex`'s.
"""

from .table import DecimalTable, IntegerTable, MathTable, MobjectTable, Table

# What `from palladion import *` gives authors (vocabulary.py).
__all__ = ["Table", "MathTable", "MobjectTable", "IntegerTable", "DecimalTable"]
