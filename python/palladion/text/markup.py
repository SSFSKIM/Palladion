"""`MarkupText`: a text whose parts are styled by tags in it (C3; Manim's, which hands them to Pango).

The tags are read here into the words and what each part of them is set in (`palladion.text.ranges`), so it is a
`Text` like any other: one node, letters for members, lines that break in an area.

Differences from Manim 0.20.1, named. A gradient begins and ends where its tags stand, ligatures or not, so
`offset=` is refused. `text` is the words without the tags, and `markup` the string as it was written. A line under letters
is one member after all of the letters, and has their colours where it has none. A colour may be a Manim constant's name
beside CSS's (`foreground="RED_A"`); a name both have is CSS's, as in Pango."""

from __future__ import annotations

import difflib
import re
from xml.parsers import expat

from palladion.theme.colors import COLORS, Color, ManimColor
from palladion.theme.css_colors import CSS_COLORS
from palladion.theme.fonts import Font, weight_number
from palladion.theme.text import NORMAL, WEIGHTS
from palladion.theme.tokens import number_now

from .ranges import Mark, Paint
from .text import Text, _expanded, _face_of, _gradient

_POINTS = 4.8  # Manim sets a text at font_size / 4.8 points
_SIZES = {"xx-small": 1.2 ** -3, "x-small": 1.2 ** -2, "small": 1 / 1.2, "medium": 1.0, "large": 1.2, "x-large": 1.2 ** 2,
          "xx-large": 1.2 ** 3}
# A script's size and place, as the library sets the figures of x² and H₂O.
_SCRIPT, _RAISED, _LOWERED = .7, .413, -.15
_LINES = {"single": "", "double": " double", "error": " wavy"}
_SIMPLE = {"b": {"weight": "bold"}, "i": {"style": "italic"}, "u": {"underline": "single"}, "s": {"strikethrough": "true"},
           "tt": {"font_family": "monospace"}, "big": {"size": "larger"}, "small": {"size": "smaller"}, "span": {},
           "sup": {}, "sub": {}, "gradient": {}}
_ALIASES = {"face": "font_family", "font_size": "size", "font_weight": "weight", "font_style": "style", "fgcolor": "foreground",
            "color": "foreground", "fgalpha": "alpha", "foreground_alpha": "alpha"}
_SPAN = ("font_family", "size", "weight", "style", "foreground", "alpha", "underline", "underline_color", "overline",
         "overline_color", "strikethrough", "strikethrough_color", "rise", "letter_spacing", "font_features")
_INSTEAD = {
    **dict.fromkeys(("background", "bgcolor", "background_alpha", "bgalpha"),
                    "put a rectangle behind the words: BackgroundRectangle(text.select(\"words\"), color=...)"),
    **dict.fromkeys(("font", "font_desc"), "say font_family=, weight=, style= and size= each"),
    **dict.fromkeys(("font_variant", "variant"), 'font_features="smcp" has small capitals, where the face has them'),
    **dict.fromkeys(("font_stretch", "stretch"), "name the narrow or wide font as font_family="),
    "font_variations": "P.Font(..., axes=...) as the text's font= places a variable font on its axes",
    "line_height": "line_spacing= says how far apart the lines stand",
}


class _Reader:
    """The words of a markup, and what its tags say of them. A tag's part goes over that of the tags around it."""

    def __init__(self, font_size: float, apart: bool):
        self.font_size, self.apart = font_size, apart  # `apart`: no ligatures
        self.words: list[str] = []
        self.at = 0
        self.said: list[list] = []  # [a, b, changes of style, paints, lines], in the order they open
        self.open: list[list] = []

    def start(self, tag: str, given: dict) -> None:
        if tag == "markup" and not self.open:
            self.open.append([0, 0, [], [], {}])
            return
        if tag == "color":
            raise ValueError('<color col="...">: write <span foreground="...">')
        if tag not in _SIMPLE:
            near = {"em": "i", "strong": "b", "code": "tt", "del": "s", "strike": "s", "ins": "u", "br": None}.get(tag, "")
            raise ValueError(f"<{tag}> is no tag of a MarkupText: " + (
                "a line ends with \\n" if near is None else f"write <{near}>" if near else
                f"it has {', '.join(f'<{t}>' for t in _SIMPLE)}"))
        part = [self.at, self.at, [], [], {}]
        if tag == "gradient":
            self._gradient(part, given)
        else:
            if given and tag != "span":
                raise ValueError(f"<{tag}> takes no {next(iter(given))}=: write <span {next(iter(given))}=...>")
            self._span(part, {**_SIMPLE[tag], **given})
            if tag in ("sup", "sub"):
                up = _RAISED if tag == "sup" else _LOWERED
                part[2].append(lambda s: s._replace(size=s.size * _SCRIPT, rise=s.rise + s.size * up))
        self.said.append(part)
        self.open.append(part)

    def end(self, _tag: str) -> None:
        self.open.pop()[1] = self.at

    def data(self, words: str) -> None:
        self.words.append(words)
        self.at += len(words)

    # -- what a tag says --------------------------------------------------------------------
    def _gradient(self, part: list, given: dict) -> None:
        if "offset" in given:
            raise ValueError("<gradient offset=...>: leave it out: a gradient begins and ends where its tags stand")
        if given.keys() != {"from", "to"}:
            raise ValueError('a gradient runs from one colour to another: <gradient from="YELLOW" to="RED">')
        part[3].append(("gradient", tuple(_color(given[k], "RED", manim=True) for k in ("from", "to"))))

    def _span(self, part: list, given: dict) -> None:
        _, _, styles, paints, lines = part
        for name, value in given.items():
            what = _ALIASES.get(name, name)
            if what not in _SPAN:
                raise ValueError(f"<span {name}=...>: " + (_INSTEAD[name] if name in _INSTEAD else (
                    f"write {near[0]}=" if (near := difflib.get_close_matches(name, _SPAN, 1)) else f"a span has {', '.join(_SPAN)}")))
            wrong = ValueError(f"<span {name}={value!r}>: {_FORMS.get(what, '')}")
            if what == "font_family":
                styles.append(lambda s, f=_face_of(value, self.apart): s._replace(font=f))
            elif what == "weight":
                w = value.upper().replace("-", "")
                styles.append(lambda s, w=weight_number(w if w in WEIGHTS else _number(value, wrong)): s._replace(weight=w))
            elif what == "style":
                if value not in ("normal", "italic", "oblique"):
                    raise wrong
                styles.append(lambda s, v=value.upper(): s._replace(slant=v))
            elif what == "size":
                styles.append(self._size(value, wrong))
            elif what == "rise":
                up = self._points(value, wrong) * _POINTS / self.font_size
                styles.append(lambda s, up=up: s._replace(rise=s.rise + up))
            elif what == "letter_spacing":
                styles.append(self._spacing(value, wrong))
            elif what == "font_features":
                styles.append(lambda s, tags=_features(value, wrong): s._replace(font=_featured(s.font, tags)))
            elif what == "foreground":
                paints.append(("color", _color(value, "red")))
            elif what == "alpha":
                share = _number(value[:-1], wrong) / 100 if value.endswith("%") else _number(value, wrong) / 65535
                if not 0 <= share <= 1:
                    raise wrong
                paints.append(("opacity", share))
            elif what.endswith("_color"):
                lines[what] = _color(value, "red")
            elif what == "strikethrough":
                if value not in ("true", "false"):
                    raise wrong
                lines[what] = "line-through" if value == "true" else None
            elif value != "none" and (value not in _LINES or what == "overline" and value != "single"):
                raise wrong
            else:
                lines[what] = None if value == "none" else what + _LINES[value]

    def _size(self, value: str, wrong):
        if value in _SIZES:
            return lambda s, v=_SIZES[value]: s._replace(size=v)
        if value in ("larger", "smaller"):
            return lambda s, k=1.2 if value == "larger" else 1 / 1.2: s._replace(size=s.size * k)
        if value.endswith("%"):
            k = _number(value[:-1], wrong) / 100
            if not k > 0:
                raise wrong
            return lambda s: s._replace(size=s.size * k)
        v = self._points(value, wrong) * _POINTS / self.font_size
        if not v > 0:
            raise wrong
        return lambda s: s._replace(size=v)

    def _spacing(self, value: str, wrong):
        ems = value.endswith("em")
        v = _number(value[:-2], wrong) if ems else self._points(value, wrong) * _POINTS / self.font_size

        def change(s):
            by = v if ems else v / s.size
            if not by > -1:
                raise wrong
            return s._replace(spacing=by)

        return change

    def _points(self, value: str, wrong) -> float:
        return _number(value[:-2], wrong) if value.endswith("pt") else _number(value, wrong) / 1024

    # -- the parts --------------------------------------------------------------------------
    def styles(self) -> list:
        return [(a, b, do) for a, b, changes, _, _ in self.said for do in changes]

    def paints(self) -> list[Paint]:
        return [Paint(a, b, **{k: v}) for a, b, _, given, _ in self.said for k, v in given if a < b]

    def marks(self) -> list[Mark]:
        drawn: list[dict] = [{}] * self.at
        for a, b, _, _, lines in self.said:
            if lines:
                drawn[a:b] = [{**d, **lines} for d in drawn[a:b]]
        out = []
        for name in ("underline", "overline", "strikethrough"):
            now = [(d.get(name), d.get(f"{name}_color")) for d in drawn]
            a = 0
            for b in range(1, self.at + 1):
                if b == self.at or now[b] != now[a]:
                    if now[a][0] is not None:
                        out.append(Mark(a, b, *now[a]))
                    a = b
        return out


_FORMS = {
    "style": "normal, italic or oblique",
    "size": 'a share of the text around it, "150%"; larger or smaller; xx-small to xx-large; or points as Manim counts them, '
            '"10pt" of a font_size of 48',
    "weight": "a weight by its name, bold, or a number from 1 to 1000",
    "rise": 'points as Manim counts them, "3pt" of the 10 a font_size of 48 has, or 1024ths of one',
    "alpha": '"50%", or a number to 65535',
    "letter_spacing": 'what is added between two letters, in em of their size, ".05em"; or points as "rise" has them, "1pt"',
    "font_features": 'OpenType features by name, "smcp" or "liga=0, ss01"',
    "underline": "none, single, double or error, which is a wave",
    "overline": "none or single",
    "strikethrough": "true or false",
}


def _number(value: str, wrong) -> float:
    try:
        return float(value)
    except ValueError:
        raise wrong from None


def _color(value: str, like: str, manim: bool = False) -> Color:
    """A colour by its hexadecimal digits or its name: CSS's, else Manim's, or the other way about."""
    css, ours = CSS_COLORS.get(value.strip().lower()), COLORS.get(value.strip().upper())
    if css is not None and not (manim and ours is not None):
        return Color(css)
    if ours is not None:
        return ManimColor(value.strip().upper())
    if re.fullmatch(r"#([0-9a-fA-F]{3}|[0-9a-fA-F]{6})", value.strip()):
        return ManimColor(value.strip())
    raise ValueError(f'there is no colour {value!r}: a colour is a name, "{like}", or its digits, "#58C4DD"')


def _features(value: str, wrong) -> dict[str, int]:
    out = {}
    for said in filter(None, (v.strip() for v in value.split(","))):
        m = re.fullmatch(r"""([-+]?)["']?([A-Za-z0-9]{4})["']?(?:\s*=\s*|\s+)?(\d+|on|off)?""", said)
        if m is None:
            raise wrong
        sign, tag, number = m.groups()
        out[tag] = 0 if sign == "-" or number == "off" else int(number) if number and number.isdigit() else 1
    if not out:
        raise wrong
    return out


def _featured(face: Font, tags: dict[str, int]) -> Font:
    there = frozenset.intersection(*(f.features for f in face.faces)) | {"kern"}
    if lacks := [t for t in tags if t not in there]:
        raise ValueError(f"<span font_features=...>: {face.family} has no feature {lacks[0]!r}: it has {', '.join(sorted(there))}")
    return face.with_features(tags, over=True)


def read(markup: str, font_size: float, apart: bool = False) -> tuple[str, _Reader]:
    """The words of `markup`, and what its tags say of them."""
    reader, parser = _Reader(font_size, apart), expat.ParserCreate(encoding="utf-8")
    parser.buffer_text, parser.ordered_attributes = True, False
    parser.StartElementHandler, parser.EndElementHandler, parser.CharacterDataHandler = reader.start, reader.end, reader.data
    try:
        parser.Parse(f"<markup>{markup}</markup>".encode(), True)
    except expat.ExpatError as e:
        raise ValueError(_unread(markup, e)) from None
    return "".join(reader.words), reader


def _unread(markup: str, e: expat.ExpatError) -> str:
    line, column = e.lineno - 1, e.offset - (len("<markup>") if e.lineno == 1 else 0)
    lines = markup.split("\n")
    at = lines[line][max(0, column - 12):column + 12] if line < len(lines) else ""
    near = f", near {at!r}" if at else ""
    why = expat.errors.messages.get(e.code, "")
    if e.code == expat.errors.codes[expat.errors.XML_ERROR_TAG_MISMATCH]:
        return f"MarkupText: a tag is closed that is not the last one opened{near}: every <b> has its </b>, inside the tags around it"
    if e.code == expat.errors.codes[expat.errors.XML_ERROR_UNDEFINED_ENTITY]:
        return f"MarkupText: no such character name{near}: it has &lt; &gt; &amp; &quot; &apos; and numbers, &#176;"
    return (f"MarkupText: the markup cannot be read{near} ({why}): a < that begins no tag is written &lt; and an & is &amp;; "
            "words that hold no tag are a P.Text")


class MarkupText(Text):
    """Words with tags in them that say how parts are set.

        P.MarkupText('H<sub>2</sub>O is <b>not</b> <span foreground="#FFFF00">an element</span>')
        P.MarkupText('<u>one</u> and <span underline="error" underline_color="red">tow</span>', font_size=36)

    The tags are Pango's: `<b> <i> <u> <s> <tt> <big> <small> <sup> <sub>`, and `<span ...>` with `foreground`, `size`
    ("150%", "larger", "x-large"), `font_family`, `weight`, `style`, `underline` ("single", "double", "error"),
    `overline`, `strikethrough="true"`, a `..._color` for each of the three, `rise`, `letter_spacing` (".05em"),
    `alpha` and `font_features`; and Manim's `<gradient from="YELLOW" to="RED">`. Write `&lt;` for < and `&amp;` for &.

    The rest is as in `P.Text`, of which this is one: `align=`, areas that break it into lines, and
    `text.select("not")`, which finds words without the tags."""

    _TYPE_NAME = "MarkupText"

    def __init__(self, text: str, *, font_size: float = 48, color=None, font="", weight=NORMAL, slant=NORMAL,
                 line_spacing: float = -1, letter_spacing: float = 0, align: str | None = None, gradient=None,
                 disable_ligatures: bool = False, tab_width: int = 4, z_index: float = 0, key: str | None = None,
                 glyph_trim_mode: str = "proportion",
                 justify: bool = False, shadow=None, glow=None, blend: str = "normal", brightness=1, **manim):
        if justify:
            manim["justify"] = justify
        for name in ("t2c", "t2w", "t2s", "t2f", "t2g"):
            if name in manim:
                raise TypeError(f'MarkupText takes no {name}=: its tags say it, <span foreground="yellow">words</span>')
        font_size = number_now(font_size, "a text's size")
        if not (isinstance(font_size, (int, float)) and font_size > 0):
            raise ValueError("font_size must be greater than 0")
        self.markup = _expanded(text, tab_width)
        words, said = read(self.markup, font_size, disable_ligatures)
        paints = ([Paint(0, len(words), gradient=_gradient("gradient", gradient))] if gradient is not None and words else [])
        self._make(words, said.styles(), paints + said.paints(), said.marks(), font_size=font_size, color=color, font=font,
                   weight=weight, slant=slant, line_spacing=line_spacing, letter_spacing=letter_spacing, align=align,
                   disable_ligatures=disable_ligatures, z_index=z_index, key=key, glyph_trim_mode=glyph_trim_mode,
                   effects=(shadow, glow, blend, brightness), manim=manim)
