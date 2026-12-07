"""Flex and grid containers, laid out at build (C3 AD11, AD12; V8 owns layout).

Thin at V3's M1: the core containers under C3's names, with the core's constructors.
Gaps and padding are in units.
"""

from __future__ import annotations

from palladion.core import Flex as _CoreFlex
from palladion.core import Grid as _CoreGrid


class Flex(_CoreFlex):
    def __init__(self, *children, direction: str = "row", wrap: bool = False, align: str = "start",
                 justify: str = "start", gap=0.0, padding=0.0, key: str | None = None):
        super().__init__(*children, direction=direction, wrap=wrap, align=align, justify=justify, gap=gap,
                         padding=padding, key=key)


class Grid(_CoreGrid):
    def __init__(self, *children, columns: int, rows: int = 0, column_gap=0.0, row_gap=0.0, key: str | None = None):
        super().__init__(*children, columns=columns, rows=rows, column_gap=column_gap, row_gap=row_gap, key=key)
