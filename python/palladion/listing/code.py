"""`Code`: a program as a figure (C3; Manim's `Code`).

A listing is three objects: the card behind it, its line numbers and its lines, the last two `Paragraph`s in a
monospaced face. Pygments reads the program where the scene is built, and nothing of it is drawn from but colours.
Everything stands on one lattice: a number on the baseline of its line, the card about the lines and not about their
ink, so two programs of as many lines have the same card.

**A changed program** is another listing, `code.with_code(new)`, and a `Transform` or `ReplacementTransform` of one into the
other pairs them by what they say (`palladion.listing.program`), where Manim pairs their n-th letters.

Differences from Manim 0.20.1, named. The words' colours are the style "palladion" where none is named, and another style's card is
its own background; Manim's default is "vim" on a grey card. A program given as a string names its language, where
Manim guesses it. Blank lines around such a string and an indentation all of its lines share are left out. Numbers are dimmer
than the program."""

from __future__ import annotations

import math
import os
import textwrap

import numpy as np

from palladion import files
from palladion.expr import call_site
from palladion.geometry import Dot, Polygon, RoundedRectangle
from palladion.mobject.collection import VGroup
from palladion.mobject.membership import to_scene
from palladion.tex.matrix import KeyedGroup
from palladion.text.paragraph import Paragraph
from palladion.text.ranges import Paint
from palladion.text.text import EM_PER_FONT_SIZE, _expanded, _face_of
from palladion.theme.colors import PURE_YELLOW, ManimColor, interpolate_color
from palladion.theme.constants import RIGHT
from palladion.theme.fonts import WEIGHTS
from palladion.theme.text import BOLD, ITALIC


# In ems of the type: from a line's baseline to the top and the foot of its row, and between a number and its line.
_OVER, _UNDER, _GAP = .76, .24, 1.3
_BUTTONS = ("#FF5F56", "#FFBD2E", "#27C93F")
_ONCE = {  # Manim's words of earlier releases: what is said now
    "code": "code_string", "file_name": "code_file", "insert_line_no": "add_line_numbers", "line_no_from": "line_numbers_from",
    "style": "formatter_style", "margin": 'background_config={"buff": ...}', "corner_radius": 'background_config={"corner_radius": ...}',
    "background_stroke_width": 'background_config={"stroke_width": ...}',
    "background_stroke_color": 'background_config={"stroke_color": ...}', "tab_size": "tab_width",
    "align": "nothing: the lines of a program begin at the left", "alignment": "nothing: the lines of a program begin at the left",
}
_NOW = {"background_mobject": "background", "code_string": "text", "line_no": "line_numbers"}


class Code(KeyedGroup):
    """A program, its words coloured by what they are, on a card with line numbers.

        code = P.Code("sort.py")                                       # a file beside the script
        code = P.Code(code_string=\'\'\'
            def area(r):
                return PI * r**2
        \'\'\', language="python", background="window", font_size=28)

        code.line(2).set_color(P.YELLOW)                               # a line by the number it shows
        scene.play(P.Indicate(code.select("PI * r**2")))               # words, wherever they stand
        scene.play(code.animate.focus(2))                              # the other lines dim; focus() lights them again
        scene.play(P.FadeIn(code.band(1, 2)))                          # a strip over lines 1 to 2
        scene.play(P.ReplacementTransform(code, code.with_code(new)))  # what stays moves; what goes and comes fades

    `code.code_lines` are the lines, `code.line_numbers` the numbers and `code.background` the card. `language` is taken from a
    file's ending. `background` is "rectangle", "window" or None. `font`, `font_size` and `line_spacing` are as in `P.Text`; what else a
    `P.Text` takes goes in `paragraph_config`, and what a rectangle takes in `background_config`, with `buff`, the card's margin.
    `formatter_style` is a style of Pygments and has its card (`Code.get_styles_list()`). Those whose every word is read well in a film:
    "palladion", "github-dark", "native", "monokai" and "night-owl" on a dark card, "xcode" and "default" on a light one. Others have
    words near the colour of their card, as "vim" its comments.

    The listing keeps its lines: in an area it is made smaller where it is too wide (`area.place(code)`)."""

    ONE_OBJECT = True
    default_background_config: dict = {"buff": .3, "corner_radius": .2, "stroke_width": 1, "fill_opacity": 1}
    default_paragraph_config: dict = {"font": "monospace", "font_size": 24, "line_spacing": .5, "disable_ligatures": True}

    def __init__(self, code_file=None, code_string: str | None = None, language: str | None = None,
                 formatter_style="palladion", tab_width: int = 4, add_line_numbers: bool = True, line_numbers_from: int = 1,
                 background: str | None = "rectangle", background_config: dict | None = None,
                 paragraph_config: dict | None = None, *, font=None, font_size: float | None = None,
                 line_spacing: float | None = None, key: str | None = None, **manim):
        for name in manim:
            raise TypeError(f"Code takes no {name}=" + (f": write {_ONCE[name]}" if name in _ONCE else ""))
        if background not in ("rectangle", "window", None):
            raise ValueError(f'background is "rectangle", "window" or None, not {background!r}')
        if isinstance(line_numbers_from, bool) or not isinstance(line_numbers_from, int):
            raise ValueError(f"line_numbers_from is the number of the first line, not {line_numbers_from!r}")
        program, name = _program(code_file, code_string, tab_width)
        type_ = {**self.default_paragraph_config, **(paragraph_config or {}), **{
            k: v for k, v in (("font", font), ("font_size", font_size), ("line_spacing", line_spacing)) if v is not None}}
        for k in ("alignment", "align", "t2f", "text2font"):
            if k in type_:
                raise TypeError(f"Code: paragraph_config takes no {k}: " + (
                    "the lines of a program begin at the left" if "align" in k else "a program is set in one face"))
        self._made_with = {
            "language": language, "formatter_style": formatter_style, "tab_width": tab_width, "add_line_numbers": add_line_numbers,
            "line_numbers_from": line_numbers_from, "background": background, "background_config": background_config,
            "paragraph_config": type_, "file": name}
        super().__init__(key=key)
        from .tokens import style_named, words

        style = style_named(formatter_style)
        self._words = words(program, language, name)
        paper = (background_config or {}).get("fill_color", self.default_background_config.get("fill_color", style.background_color))
        plain = type_.pop("color", None) or ManimColor(f"#{_plain(style)}" if _plain(style) else _against(paper))
        self.code_lines = Paragraph(*program.split("\n"), color=plain, _said=_painted(self._words, style, plain, type_["font"]),
                                    **{"key": self.child_key("lines"), **type_})
        self.code_lines._listed = ("lines",)
        self.line_numbers = None
        self._lattice(type_, line_numbers_from if add_line_numbers else None, _number_color(style, plain, paper))
        self.background = self._card(background, {**self.default_background_config, "fill_color": paper, **(background_config or {})})
        self.add(*(m for m in (self.background, self.line_numbers, self.code_lines) if m is not None))
        x0, y0, x1, y1 = self._rows if self.background is None else self._outside
        self.shift([-(x0 + x1) / 2, -(y0 + y1) / 2, 0])

    # -- how it is set ------------------------------------------------------------------------
    def _lattice(self, type_: dict, first: int | None, color) -> None:
        """Stands its lines and numbers on one lattice: the first line's baseline at 0, its first column at 0."""
        lines, em = self.code_lines, type_["font_size"] * EM_PER_FONT_SIZE
        spacing = type_["line_spacing"]
        self._em, self._step = em, em * (.975 if spacing in (-1, .3) else .75 * (1 + spacing))
        ink = lines.ink_box()
        _to_origin(lines, ink)
        left = 0.0
        if first is not None:
            type_ = {k: v for k, v in type_.items() if k not in _PARTS}
            shown = [str(first + i) for i in range(len(lines))]
            self.line_numbers = numbers = Paragraph(*shown, alignment="right", color=color,
                                                    **{"key": self.child_key("numbers"), **type_})
            numbers._listed = ("numbers",)
            wide = Paragraph("0" * max(map(len, shown)), **type_).ink_box()[2]
            left = -_GAP * em - wide
            _to_origin(numbers, numbers.ink_box(), left)
        self._rows = left, -(len(lines) - 1) * self._step - _UNDER * em, float(ink[2]), _OVER * em

    def _card(self, kind: str | None, config: dict):
        """The card about its rows, with its window's bar over them; `_outside` is what it takes."""
        buff = config.pop("buff")
        x0, y0, x1, y1 = self._rows
        across, up = buff if isinstance(buff, (tuple, list)) else (buff, buff)
        k = self._em / (24 * EM_PER_FONT_SIZE)  # its buttons go with its type
        bar = .42 * k if kind == "window" else 0.0
        self._outside = x0, y0, x1, y1 = x0 - across, y0 - up, x1 + across, y1 + up + bar
        if kind is None:
            return None
        if "stroke_color" not in config:
            config["stroke_color"] = interpolate_color(ManimColor(config["fill_color"]), ManimColor(_against(config["fill_color"])), .28)
        card = RoundedRectangle(width=x1 - x0, height=y1 - y0, **{"key": self.child_key("card"), **config})
        card.shift([(x0 + x1) / 2, (y0 + y1) / 2, 0])
        card._listed = "card", 0
        if kind == "window":
            buttons = VGroup(*(Dot(radius=.08 * k, stroke_width=0, color=c) for c in _BUTTONS)).arrange(RIGHT, buff=.09 * k)
            for i, b in enumerate(buttons):
                b._listed = "button", i
            card.add(buttons.shift([x0 + across + .08 * k, y1 - up * .5 - .16 * k, 0] - buttons[0].get_center()))
        return card

    @classmethod
    def get_styles_list(cls) -> list[str]:
        """The names `formatter_style` takes."""
        from .tokens import styles

        return styles()

    @staticmethod
    def _correspond(mine, other, what: str) -> bool:
        """How a morph of a listing into another pairs their drawings (`morph.family`)."""
        from .program import correspond

        return correspond(mine, other, what)

    # -- its parts, by what they say and by their numbers ---------------------------------------
    @property
    def text(self) -> str:
        """The program it was made of."""
        return self.code_lines.text

    def _its_own(self, name: str) -> None:
        """Refuses `name` where a play has left this listing showing another, whose lines are not the ones it knows."""
        from palladion.timeline.script_state import current

        lines = self.code_lines
        if (state := current()) is not None and id(lines.__dict__.get("_real", lines)) in state.redrawn:
            raise NotImplementedError(
                f"{name}(...) of {self!r} after a Transform of it: it shows another listing, whose lines and place are the ones "
                "to take. Name that one: b = code.with_code(two); scene.play(P.ReplacementTransform(code, b)); then "
                f"b.{name}(...)")

    def _number(self, n) -> int:
        """The index of the line that shows `n`."""
        first = self._made_with["line_numbers_from"]
        if isinstance(n, bool) or not isinstance(n, int) or not first <= n < first + len(self.code_lines):
            raise ValueError(f"the lines of this Code are {first} to {first + len(self.code_lines) - 1}, by the numbers they show; "
                             f"there is no line {n!r}")
        return n - first

    def _numbers(self, first, last) -> tuple[int, int]:
        a, b = self._number(first), self._number(first if last is None else last)
        if b < a:
            raise ValueError(f"lines {first} to {last}: the first comes before the last")
        return a, b

    def line(self, first: int, last: int | None = None):
        """The line that shows the number `first`, or those from `first` to `last`."""
        self._its_own("line")
        a, b = self._numbers(first, last)
        return self.code_lines[a] if last is None else VGroup(*self.code_lines[a:b + 1])

    def select(self, words: str, occurrence: int | None = None):
        """The letters of `words` wherever they stand in the program, or only at the `occurrence`-th place, from 1."""
        self._its_own("select")
        return self.code_lines._selected(words, occurrence, 0, len(self.text), "this Code")

    def focus(self, first: int | None = None, last: int | None = None, *, dim: float = .3):
        """Dims every line but `first`, or `first` to `last`; with no line, none is dim. `code.animate.focus(3, 5)` moves the
        light."""
        self._its_own("focus")
        a, b = (0, len(self.code_lines) - 1) if first is None else self._numbers(first, last)
        for group in (self.code_lines, self.line_numbers):
            for i, line in enumerate(group if group is not None else ()):
                if len(line):
                    line.set_opacity(1 if a <= i <= b else dim)
        return self

    def band(self, first: int, last: int | None = None, *, color=PURE_YELLOW, opacity: float = .16, **style) -> Polygon:
        """A strip across the card over the line that shows `first`, or over `first` to `last`, to show which is meant: an object of its
        own, which a `Transform` into another takes from line to line."""
        self._its_own("band")
        a, b = self._numbers(first, last)
        x0, _, x1, _ = self._rows if self.background is None else self._outside
        x0, x1 = (x0, x1) if self.background is None else (x0 + .06, x1 - .06)
        middle, half = (_OVER - _UNDER) / 2 * self._em, self._step / 2
        up, down = middle + half - a * self._step, middle - half - b * self._step
        corners = self._drawn([[x0, up, 0], [x1, up, 0], [x1, down, 0], [x0, down, 0]])
        return Polygon(*corners, **{"stroke_width": 0, "fill_color": color, "fill_opacity": opacity, **style})

    def _drawn(self, points) -> list:
        """Points of the lattice, where the listing is now."""
        lines = self.code_lines.copy()
        groups = lines._members_frame().map_groups([(np.asarray(points, dtype=float), (None, None, None))])
        (at, off), = to_scene(lines, groups)
        return [[x + (o or 0.0) for x, o in zip(p, off, strict=True)] for p in at]

    def with_code(self, code_string: str | None = None, *, code_file=None, **changed) -> Code:
        """The same listing of another program: its settings, its size and its place, by the corner its first line is at. What a
        `P.Code` takes can be changed with it.

            scene.play(P.ReplacementTransform(code, code.with_code(new)))"""
        self._its_own("with_code")
        made = {k: v for k, v in self._made_with.items() if k != "file"}
        if made["language"] is None and code_file is None:
            from .tokens import language_of

            made["language"] = language_of(self._made_with["file"], self.text)
        new = type(self)(code_file, code_string, **{**made, **changed})
        # Both as they lie on their lattices: a corner of the card, or where the first line begins, and a step along it.
        by_card = self.background is not None and new.background is not None
        x, y = (self._outside[0], self._outside[3]) if by_card else (0.0, 0.0)
        at, along = np.asarray(self._drawn([[x, y, 0], [x + 1, y, 0]]), dtype=float)
        way = along - at
        if (k := float(np.linalg.norm(way))) != 1:
            new.scale(k)
        if abs(angle := math.atan2(way[1], way[0])) > 1e-9:
            new.rotate(angle)
        x, y = (new._outside[0], new._outside[3]) if by_card else (0.0, 0.0)
        return new.shift(at - np.asarray(new._drawn([[x, y, 0]])[0], dtype=float))

    band.plain_read = with_code.plain_read = True  # they make another object, and change nothing of this one (`mobject.at_line`)

    def __getattr__(self, name: str):
        if name == "code":
            from palladion.compat.idioms import IdiomError, raise_idiom, row

            raise_idiom(row("class:Code", "code"), IdiomError)
        if name in _NOW:
            raise AttributeError(f"a Code has no {name}: write {_NOW[name]}", name=name, obj=self)
        return super().__getattr__(name)

    def __repr__(self) -> str:
        first = next((line.strip() for line in self.text.split("\n") if line.strip()), "")
        return f"Code({first[:40]!r}, {len(self.code_lines)} lines)"


_PARTS = ("t2c", "t2w", "t2s", "t2g", "text2color", "text2weight", "text2slant", "text2gradient", "gradient", "key", "color")


def _to_origin(paragraph: Paragraph, ink, x: float = 0.0) -> None:
    """Puts the left end of its first baseline at `x`: a text is made with its ink about the origin."""
    x0, y0, x1, y1 = ink
    paragraph.shift([x + (x0 + x1) / 2, (y0 + y1) / 2, 0])


def _plain(style) -> str | None:
    from .tokens import Token

    return style.style_for_token(Token)["color"]


def _against(paper) -> str:
    """Black or white, whichever is read on `paper`."""
    r, g, b = ManimColor(paper).to_rgb()
    return "#FFFFFF" if .299 * r + .587 * g + .114 * b < .5 else "#000000"


def _program(code_file, code_string, tab_width: int) -> tuple[str, str | None]:
    """The program, and the name of the file it is from."""
    if (code_file is None) == (code_string is None):
        raise TypeError("Code is of a file, P.Code(\"sort.py\"), or of a string, P.Code(code_string=..., language=\"python\")"
                        + ("" if code_file is None else ": not of both"))
    name = None
    if code_string is None:
        if not isinstance(code_file, (str, os.PathLike)):
            raise TypeError(f"code_file is the name of a file, not {code_file!r}")
        name = os.fspath(code_file)
        if "\n" in name:
            raise ValueError("Code's first argument is the name of a file: a program given as a string is code_string=")
        try:
            program = files.read(name, files.beside(call_site()[0])).decode()
        except files.FileUnread as e:
            raise ValueError(f"no file {name!r}: {e}; a program given as a string is code_string=") from None
        except UnicodeDecodeError:
            raise ValueError(f"{name!r} is no text in UTF-8") from None
    elif isinstance(code_string, str):
        program = code_string
    else:
        raise TypeError(f"code_string is a string, not {code_string!r}")
    program = _expanded(program.replace("\r\n", "\n"), tab_width).rstrip()
    if name is None:  # as it stands in a script, between quotes and indented
        lines = textwrap.dedent(program).split("\n")
        program = "\n".join(lines[next((i for i, line in enumerate(lines) if line.strip()), 0):])
    if not program.strip():
        raise ValueError(f"there is no program in {name!r}" if name else "there is no program in code_string")
    return program, name


def _painted(program: list, style, plain, font) -> tuple[list, list]:
    """What the words of a program are set and painted in: the bold and slanted ones as far as the face goes."""
    face = _face_of(font, False)
    bold = any(f.weights[0] <= WEIGHTS[BOLD] <= f.weights[1] for f in face.faces)
    slanted = any(ITALIC in f.slants for f in face.faces)
    plain_hex, sets, paints = _plain(style), [], []
    for a, b, kind in program:
        said = style.style_for_token(kind)
        if said["bold"] and bold:
            sets.append((a, b, _bold))
        if said["italic"] and slanted:
            sets.append((a, b, _slanted))
        if said["color"] and said["color"] != plain_hex:
            paints.append(Paint(a, b, color=ManimColor("#" + said["color"])))
    return sets, paints


def _bold(style):
    return style._replace(weight=WEIGHTS[BOLD])


def _slanted(style):
    return style._replace(slant=ITALIC)


def _number_color(style, plain, paper):
    own = style.line_number_color
    return ManimColor(own) if own.startswith("#") else interpolate_color(ManimColor(plain), ManimColor(paper), .55)
