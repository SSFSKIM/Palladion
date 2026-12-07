"""Flex and grid containers, laid out at build (C3 AD11, AD12; V8 owns layout).

A container owns its items (a layout owner): its node is the core container and
theirs are its children. Gaps and padding are in units.
"""

from __future__ import annotations

from palladion.core import Flex as _CoreFlex
from palladion.core import Grid as _CoreGrid
from palladion.mobject.handle import Mobject, scene_nodes
from palladion.mobject.owner import LayoutOwner


class Flex(LayoutOwner):
    def __init__(self, *children: Mobject, direction: str = "row", wrap: bool = False, align: str = "start",
                 justify: str = "start", gap=0.0, padding=0.0, key: str | None = None):
        super().__init__(_CoreFlex(*scene_nodes(children, "Flex"), direction=direction, wrap=wrap, align=align,
                                   justify=justify, gap=gap, padding=padding, key=key), *children)


class Grid(LayoutOwner):
    def __init__(self, *children: Mobject, columns: int, rows: int = 0, column_gap=0.0, row_gap=0.0,
                 key: str | None = None):
        super().__init__(_CoreGrid(*scene_nodes(children, "Grid"), columns=columns, rows=rows, column_gap=column_gap,
                                   row_gap=row_gap, key=key), *children)
