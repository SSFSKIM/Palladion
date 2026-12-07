"""Flex and grid containers, laid out at build (C3 AD11, AD12; V8 owns layout).

A container owns its items: its node is the core container and theirs are its
children. Gaps and padding are in units.
"""

from __future__ import annotations

from palladion.core import Flex as _CoreFlex
from palladion.core import Grid as _CoreGrid
from palladion.mobject.handle import Mobject, nodes_of


class Flex(Mobject):
    def __init__(self, *children: Mobject, direction: str = "row", wrap: bool = False, align: str = "start",
                 justify: str = "start", gap=0.0, padding=0.0, key: str | None = None):
        super().__init__(_CoreFlex(*nodes_of(children, "Flex"), direction=direction, wrap=wrap, align=align,
                                   justify=justify, gap=gap, padding=padding, key=key))
        self.children = children


class Grid(Mobject):
    def __init__(self, *children: Mobject, columns: int, rows: int = 0, column_gap=0.0, row_gap=0.0,
                 key: str | None = None):
        super().__init__(_CoreGrid(*nodes_of(children, "Grid"), columns=columns, rows=rows, column_gap=column_gap,
                                   row_gap=row_gap, key=key))
        self.children = children
