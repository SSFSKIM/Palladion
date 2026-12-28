"""`Table`, `MathTable`, `MobjectTable`, `IntegerTable` and `DecimalTable` (C3 AD2, AD5, AD11; V6 M3).

Ported from `manim/mobject/table.py` of Manim CE 0.20.1 (MIT, licence in
MANIM-LICENSE.txt beside this file), operation for operation: each entry is made by
`element_to_mobject`, the labels are joined on (a placeholder of no size in the top-left
corner when there are both and no `top_left_entry`), everything is arranged with
`arrange_in_grid` `h_buff` and `v_buff` apart and centred, and a line is drawn halfway
between neighbouring rows and columns (and outside them with `include_outer_lines`),
reaching `h_buff / 2` and `v_buff / 2` beyond the entries. A cell (`get_cell`) is the
row's and column's extent grown by the same halves. Placement is Manim's arithmetic on
the typeset boxes; an entry that changes and says how far (`value_range`) counts as large as its
widest value (`layout/rooms.py`, `as_large`).

A table is a collection (AD2): it has no node, and its rows and columns
(`get_rows()`, `get_columns()`) are collections over the same entries, so an entry is in
a row and a column at once, and reading or editing through either is the entry's own, in
scene coordinates. Presence is per node (AD5): introducing one row at its cue brings that
row's entries on screen then, and every entry keeps the slot the table gave it from the
start, whether it is on screen yet or not. Generated pieces are keyed from the table's
key (Z4): entry `(i, j)` of the table without labels `child_key("entry.<i>.<j>")` (from 1,
as `get_entries_without_labels` counts), the lines `"horizontal_line.<n>"` and
`"vertical_line.<n>"` in the order they are drawn, a cell `add_highlighted_cell` adds
`"highlight.<i>.<j>"` (then `.2`, `.3`, ... for another at the same place).
`element_to_mobject` is passed the entry's key when its signature takes one, and is
otherwise called as Manim calls it, its result left as it is (an author's mobject passed
through, as `MobjectTable` passes them, is never keyed). A label or a top-left entry keeps its own key;
`get_cell` and `get_highlighted_cell` return new, unkeyed mobjects.

Under an owner (Z4), the rule of `palladion/tex/members_frame.py`: a table lives in the
frame of the innermost owner its entries share. Its lines, a cell and a highlighted cell
are Manim's arithmetic on the entries read in that frame, and are drawn in it: a detached
cell reads where the table draws, a highlighted cell the table takes draws there too, and
`add_highlighted_cell` goes through `get_highlighted_cell` and `get_cell` as Manim's
does, so an override of either is what is drawn. A table is made from entries that are
not under an owner yet, and refuses others: build it, then hand it whole to the owner,
`owner.add(table)` (the kernel's ordinary rule: the whole table is mapped by the owner,
so it stays consistent). A table brought into a frame without being mapped keeps its
buffs in the units it was built in, so the cells and lines made afterwards differ from
the drawn ones: `add_as_drawn` under an owner that scales or turns (under `scale(2)` a
cell made afterwards reaches 0.65 further out on each side), or a copy taken out of a
scaled owner (copy the table before placing it).

Differences from Manim 0.20.1, named:
- under a transforming owner, what an accessor builds lies in the table's own plane: in
  `InWorld(t).scale(2).shift(2 * OUT)` a cell is 4.6 wide, as in Manim's
  `t.scale(2).shift(2 * OUT)` (`Table.scale` scales the buffs), and at z = 2 with the
  lines, where Manim's cell is at z = 0 (Manim builds a cell at z = 0 whatever the table's
  z; unowned, this one does too);
- `Table`'s entries are `Text` by default, where Manim's are `Paragraph`: `element_to_mobject=Paragraph`
  makes them that, whose lines are objects of their own;
- the top-left placeholder is left out of `elements` by identity; Manim leaves out
  whatever first entry has no points, so an empty mobject given as the first entry of a
  `MobjectTable` is in `get_entries()` here and not there;
- `element_to_mobject_config`, `arrange_in_grid_config` and `line_config` default to a
  fresh dict per table (Manim shares one between instances and never writes it, so
  nothing differs);
- `create()` gives the entries and labels the `z_index` 2 where a highlighted cell comes in after them, to stay over it
  (Manim: the entries, always); an entry's own background rectangle comes with its entry, where Manim's `FadeIn` brings it
  a second time.
"""

from __future__ import annotations

import itertools as it

from palladion.compat import idioms
from palladion.geometry.line import Line
from palladion.geometry.polygram import Polygon
from palladion.geometry.shape_matchers import BackgroundRectangle
from palladion.mobject.typeset import _grid_measurements
from palladion.mobject import VGroup, VMobject
from palladion.tex import DecimalNumber, Integer, MathTex
from palladion.tex.matrix import KeyedGroup, add_backgrounds, backgrounds_how, key_for, refuse_on_view
from palladion.mobject.membership import add_as_drawn, owner_of
from palladion.tex.members_frame import MembersFrame, node_handles
from palladion.text import Text
from palladion.theme.colors import BLACK, PURE_YELLOW, color as as_color
from palladion.theme.constants import DL, DOWN, LEFT, RIGHT, UP, UR


class Table(KeyedGroup):
    """Manim's `Table`: entries on a grid, with optional row and column labels, between lines.

        P.Table([["a", "b"], ["c", "d"]], col_labels=[P.Text("one"), P.Text("two")], even_rows=True)

    Each row is as tall as its tallest entry, as Manim's; with `even_rows=True` all are as tall as the
    tallest of the table. An entry that changes, a number with a `value_range`, keeps the room of its
    widest value. `font=`, as `P.Text` takes it, sets the entries it makes; a label is an object with its own.
    `arrange_in_grid_config` takes what `VGroup.arrange_in_grid` takes, as `col_alignments`."""

    # One object made of pieces (V8's protocol): a layout container refuses it as an item until
    # it has a node of its own, rather than laying its pieces out as separate items.
    ONE_OBJECT = True

    def __init__(self, table, row_labels=None, col_labels=None, top_left_entry=None, v_buff: float = 0.8,
                 h_buff: float = 1.3, include_outer_lines: bool = False,
                 add_background_rectangles_to_entries: bool = False, entries_background_color=BLACK,
                 include_background_rectangle: bool = False, background_rectangle_color=BLACK,
                 element_to_mobject=Text, element_to_mobject_config: dict | None = None,
                 arrange_in_grid_config: dict | None = None, line_config: dict | None = None, *,
                 even_rows: bool = False, font=None, key: str | None = None, **kwargs) -> None:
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
        self.element_to_mobject_config = {**({} if font is None else {"font": font}), **(element_to_mobject_config or {})}
        self.arrange_in_grid_config = {} if arrange_in_grid_config is None else arrange_in_grid_config
        self.line_config = {} if line_config is None else line_config
        self._row_height = None  # with `even_rows`, that of every row's entries
        if even_rows and (own := {"row_heights", "row_alignments"} & set(self.arrange_in_grid_config)):
            raise TypeError(f"{type(self).__name__}(even_rows=True) sets the rows itself: leave out {own.pop()}= of "
                            "arrange_in_grid_config, whose cell_alignment= says where in its row an entry stands")
        self.even_rows = even_rows
        for row in table:
            if len(row) != len(table[0]):
                raise ValueError("Not all rows in table have the same length.")
        super().__init__(key=key, **kwargs)
        self._highlights: dict[tuple, int] = {}
        self._placeholder = None
        mob_table = self._table_to_mob_table(table)
        self.elements_without_labels = VGroup(*it.chain(*mob_table))
        mob_table = self._add_labels(mob_table)
        self._refuse_placed_entries(mob_table)
        with _grid_measurements(mob_table):
            self._organize_mob_table(mob_table)
        self.elements = VGroup(*it.chain(*mob_table))
        if self._placeholder is not None:
            self.elements.remove(self._placeholder)
        self.add(self.elements)
        entries = self._rooms(self.elements)
        self.center() if entries is self.elements else self.shift(-entries.get_center())
        self.mob_table = mob_table
        self._add_horizontal_lines()
        self._add_vertical_lines()
        if self.add_background_rectangles_to_entries:
            self.add_background_to_entries(color=self.entries_background_color)
        if self.include_background_rectangle:
            self.add_background_rectangle(color=self.background_rectangle_color)

    def _table_to_mob_table(self, table) -> list:
        return [[self._convert(item, self.child_key(f"entry.{i + 1}.{j + 1}")) for j, item in enumerate(row)]
                for i, row in enumerate(table)]

    def _convert(self, item, key):
        config = self.element_to_mobject_config
        return self.element_to_mobject(item, **{**key_for(self.element_to_mobject, key, item, **config), **config})

    def _refuse_placed_entries(self, table) -> None:
        """A table is arranged by the kernel's `arrange_in_grid`, in scene coordinates, so
        an entry already drawn under an owner would be spaced in another frame than its
        lines and cells: refused, naming the rewrite."""
        for row in table:
            for m in row:
                for h in node_handles(m):
                    if owner_of(h) is not None:
                        raise ValueError(f"{type(self).__name__}: the entry {m!r} is already drawn under "
                                         f"{owner_of(h)!r}; build the table from entries that are not placed under an "
                                         "owner, then add the whole table to the owner: owner.add(table)")

    def _organize_mob_table(self, table) -> VGroup:
        from palladion.layout.rooms import as_large

        entries, sides = [m for row in table for m in row], self._sides()
        rooms = [as_large(m, sides[k % len(sides)]) for k, m in enumerate(entries)]
        if self.even_rows:
            self._row_height = max(r.length_over_dim(1) for r in rooms)
            rooms = [self._as_large(r) for r in rooms]
        at = [r.get_center() for r in rooms]
        help_table = VGroup(*rooms)
        help_table.arrange_in_grid(rows=len(table), cols=len(table[0]), buff=(self.h_buff, self.v_buff),
                                   **self.arrange_in_grid_config)
        for m, r, was in zip(entries, rooms, at, strict=True):
            if r is not m:
                m.shift(r.get_center() - was)
        return help_table

    def _sides(self) -> list:
        """The edge each column aligns its entries by, -1 to 1."""
        config, n = self.arrange_in_grid_config, self.col_dim + (self.row_labels is not None)
        if (named := config.get("col_alignments")) is not None:
            return [{"l": -1.0, "r": 1.0}.get(a, 0.0) for a in named]
        return [float(config.get("cell_alignment", (0.0,))[0])] * n

    def _as_large(self, m):
        """What the table counts for its entry `m`: the entry, or the box of its widest value, as tall as every row."""
        from palladion.layout.rooms import Room, as_large

        m, height = as_large(m), self._row_height
        if height is None or not m.has_points() and not m.family_members_with_points():  # an empty corner has no place
            return m
        frame = MembersFrame([self.elements] if "elements" in vars(self) else [])
        (x0, y0), (x1, y1) = (frame.critical(m, d)[:2] for d in (DL, UR))
        up = float(self.arrange_in_grid_config.get("cell_alignment", (0.0, 0.0))[1])
        low = y0 + (y1 - y0 - height) * (1 + up) / 2
        room = Room()
        room.hold((x0, low, x1, low + height))
        return frame.to_scene(room)

    def _rooms(self, group: VGroup) -> VGroup:
        """The entries `group` as large as the table counts them; itself where that is as they stand."""
        rooms = [self._as_large(m) for m in group]
        return group if all(a is b for a, b in zip(rooms, group, strict=True)) else VGroup(*rooms)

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
                    # A placeholder of no size, so the grid has a corner to arrange (Manim's
                    # dummy mobject): in the first row and column, never on screen.
                    self._placeholder = VMobject()
                    col_labels = [self._placeholder] + self.col_labels
                    mob_table.insert(0, col_labels)
            else:
                mob_table.insert(0, self.col_labels)
        return mob_table

    def _line(self, kind: str, group: VGroup, frame: MembersFrame, start, end) -> None:
        """Build a divider in the entries' frame. All parallel lines use the
        same geometry, so one add per axis can preserve their placement
        without taking a rollback snapshot of the whole table per line."""
        line = frame.to_scene(Line(start, end, **{"key": self.child_key(f"{kind}_line.{len(group)}"),
                                                  **self.line_config}))
        group.add(line)

    def _add_horizontal_lines(self):
        frame = MembersFrame([self.elements])
        entries = self._rooms(self.elements)
        anchor_left = frame.critical(entries, LEFT)[0] - 0.5 * self.h_buff
        anchor_right = frame.critical(entries, RIGHT)[0] + 0.5 * self.h_buff
        rows = [self._rooms(row) for row in self.get_rows()]
        line_group = VGroup()
        if self.include_outer_lines:
            anchor = frame.critical(rows[0], UP)[1] + 0.5 * self.v_buff
            self._line("horizontal", line_group, frame, [anchor_left, anchor, 0], [anchor_right, anchor, 0])
            anchor = frame.critical(rows[-1], DOWN)[1] - 0.5 * self.v_buff
            self._line("horizontal", line_group, frame, [anchor_left, anchor, 0], [anchor_right, anchor, 0])
        for k in range(len(self.mob_table) - 1):
            top_next, bottom = frame.critical(rows[k + 1], UP)[1], frame.critical(rows[k], DOWN)[1]
            anchor = top_next + 0.5 * (bottom - top_next)
            self._line("horizontal", line_group, frame, [anchor_left, anchor, 0], [anchor_right, anchor, 0])
        if len(line_group):
            add_as_drawn(self, *line_group)
        self.horizontal_lines = line_group
        return self

    def _add_vertical_lines(self):
        frame = MembersFrame([self.elements])
        rows, columns = (VGroup(*map(self._rooms, lines)) for lines in (self.get_rows(), self.get_columns()))
        anchor_top = frame.critical(rows, UP)[1] + 0.5 * self.v_buff
        anchor_bottom = frame.critical(rows, DOWN)[1] - 0.5 * self.v_buff
        line_group = VGroup()
        if self.include_outer_lines:
            anchor = frame.critical(columns[0], LEFT)[0] - 0.5 * self.h_buff
            self._line("vertical", line_group, frame, [anchor, anchor_top, 0], [anchor, anchor_bottom, 0])
            anchor = frame.critical(columns[-1], RIGHT)[0] + 0.5 * self.h_buff
            self._line("vertical", line_group, frame, [anchor, anchor_top, 0], [anchor, anchor_bottom, 0])
        for k in range(len(self.mob_table[0]) - 1):
            left_next, right = frame.critical(columns[k + 1], LEFT)[0], frame.critical(columns[k], RIGHT)[0]
            anchor = left_next + 0.5 * (right - left_next)
            self._line("vertical", line_group, frame, [anchor, anchor_bottom, 0], [anchor, anchor_top, 0])
        if len(line_group):
            add_as_drawn(self, *line_group)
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
            self._colour(column, c)
        return self

    def set_row_colors(self, *colors):
        for c, row in zip(colors, self.get_rows(), strict=False):
            self._colour(row, c)
        return self

    def _colour(self, line: VGroup, color) -> None:
        """Colours a row or a column as one group, without the empty corner this table
        made (the first entry of its first row): it draws nothing and is never on screen,
        so on the timeline (`table.animate.set_row_colors`) a colour of it would be an
        animation of what is not there."""
        corner = self.mob_table[0][0] if self._placeholder is not None else None
        if any(m is corner for m in line):
            line = VGroup(*(m for m in line if m is not corner))
        line.set_color(color)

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

    def create(self, lag_ratio: float = 1, line_animation=None, label_animation=None, element_animation=None, entry_animation=None,
               **kwargs):
        """An animation that draws the table: its lines, its entries, its labels, then the cells `add_highlighted_cell` added, one
        after another. `line_animation` and `element_animation` are `Create` where none is named, `label_animation` is `Write` and
        `entry_animation`, of the cells, `FadeIn`; each is given `kwargs`."""
        from palladion.animation import Create, FadeIn, Write
        from palladion.timeline.composition import AnimationGroup

        labels, cells = self.get_labels(), [m for m in self.submobjects if any(
            m is e.__dict__.get("background_rectangle") for e in self.get_entries())]
        if cells:
            self.elements.set_z_index(2)
        plays = [(line_animation or Create, VGroup(*self.vertical_lines, *self.horizontal_lines)),
                 (element_animation or Create, self.elements_without_labels), (label_animation or Write, labels),
                 *((entry_animation or FadeIn, cell) for cell in cells)]
        return AnimationGroup(*(play(m, **kwargs) for play, m in plays if len(m) or m in cells), lag_ratio=lag_ratio)

    create.plain_read = True

    def add_background_to_entries(self, color=BLACK):
        """Manim's, all or none: an entry refusing leaves every entry as it was."""
        refuse_on_view(self, "add_background_to_entries", "change of members (a rectangle per entry)",
                       backgrounds_how(repr(as_color(color).hex)))
        add_backgrounds(self.get_entries(), color=as_color(color))
        return self

    def get_cell(self, pos=(1, 1), **kwargs) -> Polygon:
        """The cell at `pos` (row, column, from 1, counting labels): a new rectangle,
        Manim's, built in the table's frame and drawn there."""
        frame = MembersFrame([self.elements])
        row, col = self._rooms(self.get_rows()[pos[0] - 1]), self._rooms(self.get_columns()[pos[1] - 1])
        left, right = frame.critical(col, LEFT)[0], frame.critical(col, RIGHT)[0]
        top, bottom = frame.critical(row, UP)[1], frame.critical(row, DOWN)[1]
        edge_ul = [left - self.h_buff / 2, top + self.v_buff / 2, 0]
        edge_ur = [right + self.h_buff / 2, top + self.v_buff / 2, 0]
        edge_dl = [left - self.h_buff / 2, bottom - self.v_buff / 2, 0]
        edge_dr = [right + self.h_buff / 2, bottom - self.v_buff / 2, 0]
        return frame.to_scene(Polygon(edge_ul, edge_ur, edge_dr, edge_dl, **kwargs))

    def get_highlighted_cell(self, pos=(1, 1), color=PURE_YELLOW, **kwargs) -> BackgroundRectangle:
        """A background rectangle on `get_cell(pos)`, built in the table's frame."""
        frame = MembersFrame([self.elements])
        cell = self.get_cell(pos)
        return frame.to_scene(BackgroundRectangle(cell if frame.scene else frame.copy_in(cell),
                                                  color=as_color(color), **kwargs))

    def add_highlighted_cell(self, pos=(1, 1), color=PURE_YELLOW, **kwargs):
        """`get_highlighted_cell(pos)` behind the table, drawn where it was built, which the
        entry there names as its `background_rectangle`."""
        refuse_on_view(self, "add_highlighted_cell", "change of members (a highlighted cell)",
                       "add the cell before the timeline names the table, or make it with "
                       "`get_highlighted_cell(pos)`, drawn above what is behind the table and below the entries (a "
                       "z_index between theirs), and introduce it with `FadeIn`")
        at = (pos[0], pos[1])
        n = self._highlights[at] = self._highlights.get(at, 0) + 1
        role = f"highlight.{at[0]}.{at[1]}" + (f".{n}" if n > 1 else "")
        key = key_for(self.get_highlighted_cell, self.child_key(role), pos, color=color, **kwargs)
        bg_cell = self.get_highlighted_cell(pos, color=color, **{**key, **kwargs})
        add_as_drawn(self, bg_cell)
        self.add_to_back(bg_cell)
        entry = self.get_entries(pos)
        entry.background_rectangle = bg_cell
        return self

    def scale(self, scale_factor, *args, **kwargs):
        """Manim's: the buffs scale with the table, so a cell measured later fits it."""
        super().scale(scale_factor, *args, **kwargs)  # a refused scale leaves the buffs as they were
        self.h_buff *= scale_factor
        self.v_buff *= scale_factor
        if self._row_height is not None:
            self._row_height *= scale_factor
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
