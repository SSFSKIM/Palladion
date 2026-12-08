"""`Table`, `MathTable`, `MobjectTable`, `IntegerTable` and `DecimalTable` (C3 AD2, AD5, AD11; V6 M3).

Ported from `manim/mobject/table.py` of Manim CE 0.20.1 (MIT, licence in
MANIM-LICENSE.txt beside this file), operation for operation: each entry is made by
`element_to_mobject`, the labels are joined on (a placeholder of no size in the top-left
corner when there are both and no `top_left_entry`), everything is arranged with
`arrange_in_grid` `h_buff` and `v_buff` apart and centred, and a line is drawn halfway
between neighbouring rows and columns (and outside them with `include_outer_lines`),
reaching `h_buff / 2` and `v_buff / 2` beyond the entries. A cell (`get_cell`) is the
row's and column's extent grown by the same halves. Placement is Manim's arithmetic on
the typeset boxes.

A table is a collection (AD2): it has no node, and its rows and columns
(`get_rows()`, `get_columns()`) are collections over the same entries, so an entry is in
a row and a column at once, and reading or editing through either is the entry's own, in
scene coordinates. Presence is per node (AD5): introducing one row at its cue brings that
row's entries on screen then, and every entry keeps the slot the table gave it from the
start, whether it is on screen yet or not. Generated pieces are keyed from the table's key (Z4): entry `(i, j)` of the table
without labels `child_key("entry.<i>.<j>")` (from 1, as `get_entries_without_labels`
counts), the lines `"horizontal_line.<n>"` and `"vertical_line.<n>"` in the order they are
drawn, a cell `add_highlighted_cell` adds `"highlight.<i>.<j>"` (then `.2`, `.3`, ... for
another at the same place). A label, a top-left entry or an entry the author passes
keeps its own key; `get_cell` and `get_highlighted_cell` return new, unkeyed mobjects.

Differences from Manim 0.20.1, named:
- `Table`'s entries are `Text` by default, where Manim's are `Paragraph`, which this SDK
  does not have yet (C2's text mobjects): a string entry is one line of text, and a
  string with a line break is not set as lines;
- the top-left placeholder is left out of `elements` by identity; Manim leaves out
  whatever first entry has no points, so an empty mobject given as the first entry of a
  `MobjectTable` is in `get_entries()` here and not there;
- `element_to_mobject_config`, `arrange_in_grid_config` and `line_config` default to a
  fresh dict per table (Manim shares one between instances and never writes it, so
  nothing differs);
- `create()` (Manim's `AnimationGroup` of `Create` on the lines, `Create` on the entries,
  `Write` on the labels and `FadeIn` on highlighted cells, lagged by `lag_ratio`) is not
  built yet: it waits for the animation vocabulary (V5).
"""

from __future__ import annotations

import itertools as it

from palladion.compat import idioms
from palladion.geometry.line import Line
from palladion.geometry.polygram import Polygon
from palladion.geometry.shape_matchers import BackgroundRectangle
from palladion.mobject import VGroup, VMobject
from palladion.tex import DecimalNumber, Integer, MathTex
from palladion.tex.matrix import KeyedGroup, keyed
from palladion.text import Text
from palladion.theme.colors import BLACK, PURE_YELLOW, color as as_color


class Table(KeyedGroup):
    """Manim's `Table`: entries on a grid, with optional row and column labels, between lines."""

    def __init__(self, table, row_labels=None, col_labels=None, top_left_entry=None, v_buff: float = 0.8,
                 h_buff: float = 1.3, include_outer_lines: bool = False,
                 add_background_rectangles_to_entries: bool = False, entries_background_color=BLACK,
                 include_background_rectangle: bool = False, background_rectangle_color=BLACK,
                 element_to_mobject=Text, element_to_mobject_config: dict | None = None,
                 arrange_in_grid_config: dict | None = None, line_config: dict | None = None, *,
                 key: str | None = None, **kwargs) -> None:
        self.row_labels = row_labels
        self.col_labels = col_labels
        self.top_left_entry = top_left_entry
        self.row_dim = len(table)
        self.col_dim = len(table[0])
        self.v_buff = v_buff
        self.h_buff = h_buff
        self.include_outer_lines = include_outer_lines
        self.add_background_rectangles_to_entries = add_background_rectangles_to_entries
        self.entries_background_color = as_color(entries_background_color)
        self.include_background_rectangle = include_background_rectangle
        self.background_rectangle_color = as_color(background_rectangle_color)
        self.element_to_mobject = element_to_mobject
        self.element_to_mobject_config = {} if element_to_mobject_config is None else element_to_mobject_config
        self.arrange_in_grid_config = {} if arrange_in_grid_config is None else arrange_in_grid_config
        self.line_config = {} if line_config is None else line_config
        for row in table:
            if len(row) != len(table[0]):
                raise ValueError("Not all rows in table have the same length.")
        super().__init__(key=key, **kwargs)
        self._highlights: dict[tuple, int] = {}
        self._placeholder = None
        mob_table = self._table_to_mob_table(table)
        self.elements_without_labels = VGroup(*it.chain(*mob_table))
        mob_table = self._add_labels(mob_table)
        self._organize_mob_table(mob_table)
        self.elements = VGroup(*it.chain(*mob_table))
        if self._placeholder is not None:
            self.elements.remove(self._placeholder)
        self.add(self.elements)
        self.center()
        self.mob_table = mob_table
        self._add_horizontal_lines()
        self._add_vertical_lines()
        if self.add_background_rectangles_to_entries:
            self.add_background_to_entries(color=self.entries_background_color)
        if self.include_background_rectangle:
            self.add_background_rectangle(color=self.background_rectangle_color)

    def _table_to_mob_table(self, table) -> list:
        return [[self.element_to_mobject(item, **{**keyed(self.element_to_mobject,
                                                          self.child_key(f"entry.{i + 1}.{j + 1}")),
                                                  **self.element_to_mobject_config})
                 for j, item in enumerate(row)]
                for i, row in enumerate(table)]

    def _organize_mob_table(self, table) -> VGroup:
        help_table = VGroup()
        for i, row in enumerate(table):
            for j, _ in enumerate(row):
                help_table.add(table[i][j])
        help_table.arrange_in_grid(rows=len(table), cols=len(table[0]), buff=(self.h_buff, self.v_buff),
                                   **self.arrange_in_grid_config)
        return help_table

    def _add_labels(self, mob_table: list) -> list:
        if self.row_labels is not None:
            for k in range(len(self.row_labels)):
                mob_table[k] = [self.row_labels[k]] + mob_table[k]
        if self.col_labels is not None:
            if self.row_labels is not None:
                if self.top_left_entry is not None:
                    col_labels = [self.top_left_entry] + self.col_labels
                    mob_table.insert(0, col_labels)
                else:
                    # A placeholder of no size, so the grid has a corner to arrange.
                    self._placeholder = VMobject()
                    col_labels = [self._placeholder] + self.col_labels
                    mob_table.insert(0, col_labels)
            else:
                mob_table.insert(0, self.col_labels)
        return mob_table

    def _line(self, kind: str, group: VGroup, start, end) -> None:
        line = Line(start, end, **{"key": self.child_key(f"{kind}_line.{len(group)}"), **self.line_config})
        group.add(line)
        self.add(line)

    def _add_horizontal_lines(self):
        anchor_left = self.get_left()[0] - 0.5 * self.h_buff
        anchor_right = self.get_right()[0] + 0.5 * self.h_buff
        line_group = VGroup()
        if self.include_outer_lines:
            anchor = self.get_rows()[0].get_top()[1] + 0.5 * self.v_buff
            self._line("horizontal", line_group, [anchor_left, anchor, 0], [anchor_right, anchor, 0])
            anchor = self.get_rows()[-1].get_bottom()[1] - 0.5 * self.v_buff
            self._line("horizontal", line_group, [anchor_left, anchor, 0], [anchor_right, anchor, 0])
        for k in range(len(self.mob_table) - 1):
            anchor = self.get_rows()[k + 1].get_top()[1] + 0.5 * (
                self.get_rows()[k].get_bottom()[1] - self.get_rows()[k + 1].get_top()[1])
            self._line("horizontal", line_group, [anchor_left, anchor, 0], [anchor_right, anchor, 0])
        self.horizontal_lines = line_group
        return self

    def _add_vertical_lines(self):
        anchor_top = self.get_rows().get_top()[1] + 0.5 * self.v_buff
        anchor_bottom = self.get_rows().get_bottom()[1] - 0.5 * self.v_buff
        line_group = VGroup()
        if self.include_outer_lines:
            anchor = self.get_columns()[0].get_left()[0] - 0.5 * self.h_buff
            self._line("vertical", line_group, [anchor, anchor_top, 0], [anchor, anchor_bottom, 0])
            anchor = self.get_columns()[-1].get_right()[0] + 0.5 * self.h_buff
            self._line("vertical", line_group, [anchor, anchor_top, 0], [anchor, anchor_bottom, 0])
        for k in range(len(self.mob_table[0]) - 1):
            anchor = self.get_columns()[k + 1].get_left()[0] + 0.5 * (
                self.get_columns()[k].get_right()[0] - self.get_columns()[k + 1].get_left()[0])
            self._line("vertical", line_group, [anchor, anchor_bottom, 0], [anchor, anchor_top, 0])
        self.vertical_lines = line_group
        return self

    def get_horizontal_lines(self) -> VGroup:
        return self.horizontal_lines

    def get_vertical_lines(self) -> VGroup:
        return self.vertical_lines

    def get_columns(self) -> VGroup:
        """Each column as a collection of its entries and label, left to right."""
        return VGroup(*(VGroup(*(row[i] for row in self.mob_table)) for i in range(len(self.mob_table[0]))))

    def get_rows(self) -> VGroup:
        """Each row as a collection of its entries and label, top to bottom."""
        return VGroup(*(VGroup(*row) for row in self.mob_table))

    def set_column_colors(self, *colors):
        for c, column in zip(colors, self.get_columns(), strict=False):
            column.set_color(c)
        return self

    def set_row_colors(self, *colors):
        for c, row in zip(colors, self.get_rows(), strict=False):
            row.set_color(c)
        return self

    def get_entries(self, pos=None):
        """Every entry and label, or the one at `pos` (row, column, from 1, counting the
        label row and column), as Manim indexes them."""
        if pos is not None:
            if self.row_labels is not None and self.col_labels is not None and self.top_left_entry is None:
                index = len(self.mob_table[0]) * (pos[0] - 1) + pos[1] - 2
                return self.elements[index]
            index = len(self.mob_table[0]) * (pos[0] - 1) + pos[1] - 1
            return self.elements[index]
        return self.elements

    def get_entries_without_labels(self, pos=None):
        if pos is not None:
            index = self.col_dim * (pos[0] - 1) + pos[1] - 1
            return self.elements_without_labels[index]
        return self.elements_without_labels

    def get_row_labels(self) -> VGroup:
        return VGroup(*self.row_labels)

    def get_col_labels(self) -> VGroup:
        return VGroup(*self.col_labels)

    def get_labels(self) -> VGroup:
        label_group = VGroup()
        if self.top_left_entry is not None:
            label_group.add(self.top_left_entry)
        for label in (self.col_labels, self.row_labels):
            if label is not None:
                label_group.add(*label)
        return label_group

    def add_background_to_entries(self, color=BLACK):
        for mob in self.get_entries():
            mob.add_background_rectangle(color=as_color(color))
        return self

    def get_cell(self, pos=(1, 1), **kwargs) -> Polygon:
        """The cell at `pos` (row, column, from 1, counting labels): a new rectangle."""
        row = self.get_rows()[pos[0] - 1]
        col = self.get_columns()[pos[1] - 1]
        edge_ul = [col.get_left()[0] - self.h_buff / 2, row.get_top()[1] + self.v_buff / 2, 0]
        edge_ur = [col.get_right()[0] + self.h_buff / 2, row.get_top()[1] + self.v_buff / 2, 0]
        edge_dl = [col.get_left()[0] - self.h_buff / 2, row.get_bottom()[1] - self.v_buff / 2, 0]
        edge_dr = [col.get_right()[0] + self.h_buff / 2, row.get_bottom()[1] - self.v_buff / 2, 0]
        return Polygon(edge_ul, edge_ur, edge_dr, edge_dl, **kwargs)

    def get_highlighted_cell(self, pos=(1, 1), color=PURE_YELLOW, **kwargs) -> BackgroundRectangle:
        cell = self.get_cell(pos)
        return BackgroundRectangle(cell, color=as_color(color), **kwargs)

    def add_highlighted_cell(self, pos=(1, 1), color=PURE_YELLOW, **kwargs):
        """A highlighted cell behind the table at `pos`, which the entry there names as its
        `background_rectangle`."""
        at = (pos[0], pos[1])
        n = self._highlights[at] = self._highlights.get(at, 0) + 1
        role = f"highlight.{at[0]}.{at[1]}" + (f".{n}" if n > 1 else "")
        bg_cell = self.get_highlighted_cell(pos, color=as_color(color), **{"key": self.child_key(role), **kwargs})
        self.add_to_back(bg_cell)
        entry = self.get_entries(pos)
        entry.background_rectangle = bg_cell
        return self

    def scale(self, scale_factor, **kwargs):
        """Manim's: the buffs scale with the table, so a cell measured later fits it."""
        self.h_buff *= scale_factor
        self.v_buff *= scale_factor
        super().scale(scale_factor, **kwargs)
        return self


class MathTable(Table):
    """A table whose entries are `MathTex`."""

    def __init__(self, table, element_to_mobject=MathTex, **kwargs) -> None:
        super().__init__(table, element_to_mobject=element_to_mobject, **kwargs)


class MobjectTable(Table):
    """A table of the author's mobjects, as they are."""

    def __init__(self, table, element_to_mobject=lambda m: m, **kwargs) -> None:
        super().__init__(table, element_to_mobject=element_to_mobject, **kwargs)


class IntegerTable(Table):
    """A table of `Integer`s."""

    def __init__(self, table, element_to_mobject=Integer, **kwargs) -> None:
        super().__init__(table, element_to_mobject=element_to_mobject, **kwargs)


class DecimalTable(Table):
    """A table of `DecimalNumber`s, one decimal place by default."""

    def __init__(self, table, element_to_mobject=DecimalNumber, element_to_mobject_config: dict | None = None,
                 **kwargs) -> None:
        if element_to_mobject_config is None:
            element_to_mobject_config = {"num_decimal_places": 1}
        super().__init__(table, element_to_mobject=element_to_mobject,
                         element_to_mobject_config=element_to_mobject_config, **kwargs)


# `create` is a row of the idiom table (compat/) until the animation vocabulary lands.
idioms.install(Table, "class:Table")

__all__ = ["Table", "MathTable", "MobjectTable", "IntegerTable", "DecimalTable"]
