"""Typefaces: the families linked into the typesetting library, and an author's own from font files (`Font`).

A text's face is chosen here, for its weight and slant, from what the font files' own tables say. The node, the
measurements and the build then carry one string, `TextStyle.font_family`: a linked family's name, or declarations
that name each file by its digest (rust/palladion_typeset/include/palladion_typeset.h, Fonts). The bytes go into the
blob store when a font is first named (`palladion.files`); a render reads outlines, never a font."""

from __future__ import annotations

import difflib
import functools
import os
import struct
from pathlib import Path
from typing import NamedTuple

from palladion import files
from palladion.expr import call_site

from .text import BOLD, ITALIC, NORMAL, OBLIQUE, WEIGHTS

SUFFIXES = (".ttf", ".otf", ".ttc", ".otc")
_WEB = (".woff", ".woff2")


class Axis(NamedTuple):
    """How far a variable font goes along one of its axes."""

    least: float
    normal: float
    most: float


class Face(NamedTuple):
    """One face, as its file's tables state it."""

    file: str  # as its author names it, for a message
    digest: str  # the file's SHA-256, in hex; "" for a linked family's
    index: int
    family: str
    weights: tuple[float, float]  # the least and the most
    slants: tuple[str, ...]  # of NORMAL, ITALIC and OBLIQUE, those it is drawn in
    width: int  # 1 to 9; 5 is a normal one
    axes: dict[str, Axis]
    features: frozenset[str]


_LATIN = "aalt c2sc ccmp frac kern liga lnum locl mark mkmk numr dnom onum ordn pnum smcp subs sups tnum zero"
_MONO = "aalt c2sc ccmp dnom frac locl mark mkmk numr onum ordn smcp ss01 ss03 subs sups"
_TEXT = "aalt cpsp dlig frac kern liga lnum locl onum pnum tnum zero"
_BOTH, _LEANS = (WEIGHTS[NORMAL], WEIGHTS[BOLD]), (NORMAL, ITALIC)


def _linked(weights: tuple, slants: tuple, features: str) -> tuple[Face, ...]:
    return tuple(Face("", "", 0, "", (w, w), slants, 5, {}, frozenset(features.split())) for w in weights)


# The families linked into the typesetting library (`FACES`, rust/palladion_typeset/src/world.rs) that a text can
# be set in. Two more, Noto Sans Symbols 2 and Noto Sans Math, only lend them characters.
FAMILIES = {"Noto Serif": _linked(_BOTH, _LEANS, _LATIN), "Noto Sans": _linked(_BOTH, _LEANS, _LATIN),
            "Noto Sans Mono": _linked(_BOTH, (NORMAL,), _MONO), "Palladion Text": _linked(_BOTH, _LEANS, _TEXT),
            "Palladion Math": _linked(_BOTH[:1], (NORMAL,), "aalt kern")}
GENERIC = {"serif": "Noto Serif", "sans-serif": "Noto Sans", "sans": "Noto Sans", "monospace": "Noto Sans Mono"}
_LINKED = GENERIC | {name.casefold(): name for name in FAMILIES}
_BUILT_IN = ('"serif", "sans-serif" or "monospace" (Noto\'s three), "Palladion Text" (the look of LaTeX), each in '
             "NORMAL and BOLD")


class Font:
    """A typeface from font files, or a linked family with features.

        P.Text("Vol de nuit", font="fonts/Recoleta.otf")   # a file beside the script is a typeface by itself
        P.Text("Vol de nuit", font="fonts/Recoleta", weight=P.BOLD, slant=P.ITALIC)   # a folder of its files

        title = P.Font("fonts/Fraunces.ttf", axes={"SOFT": 80}, features=("ss01",), fallback="fonts/Pretendard")
        P.Text("별 헤는 밤, 1941", font=title, weight=650)

    `files` are the typeface's font files (TrueType, OpenType, variable or not), or one folder of them, or the name of
    a linked family. `weight=` and `slant=` choose among them by what the files' own tables say; a variable font has
    every weight on its axis. Paths start from the script's directory.

    `features` are OpenType features by name, `("tnum", "ss01")`; `{"liga": 0}` turns one off. `axes` places a
    variable font on its other axes; its optical size, `opsz`, follows the text's `font_size` unless given.
    `fallback`, one font or a list, is where a character is looked for that the typeface lacks, before the linked faces:
    a Korean face for a Latin one. It is drawn as heavy as the typeface is. `family` names one of several that a folder or
    a collection (.ttc) holds."""

    __slots__ = ("family", "faces", "features", "axes", "fallback", "_key")

    def __init__(self, *files, family: str | None = None, features=(), axes=None, fallback=()):
        if not files:
            raise TypeError('P.Font needs a typeface: P.Font("fonts/Recoleta.otf"), a folder, or a linked family\'s name')
        self.family, self.faces = _typeface(files, family)
        asked = {features: 1} if isinstance(features, str) else dict(features) if isinstance(features, dict) else \
            dict.fromkeys(features, 1)
        there = frozenset.intersection(*(f.features for f in self.faces)) | {"kern"}
        for tag, value in asked.items():
            if tag not in there:
                raise ValueError(f"{self.family} has no feature {tag!r}: it has {', '.join(sorted(there))}")
            if isinstance(value, bool) or not isinstance(value, int) or value < 0:
                raise ValueError(f"{self.family}: a feature is on (1), off (0) or the number of a variant, not {tag}={value!r}")
        axes = dict(axes or {})
        if "wght" in axes:
            raise ValueError(f"{self.family}: a text's weight= places it on the axis wght, weight={axes['wght']}")
        has: dict[str, Axis] = {}
        for f in self.faces:
            for tag, a in f.axes.items():
                b = has.setdefault(tag, a)
                has[tag] = Axis(min(a.least, b.least), a.normal, max(a.most, b.most))
        for tag, value in axes.items():
            if tag not in has:
                raise ValueError(f"{self.family} has no axis {tag!r}: " + (
                    "it has " + ", ".join(f"{t} from {a.least:g} to {a.most:g}" for t, a in sorted(has.items())
                                          if t != "wght") if has.keys() - {"wght"} else "it varies in nothing" if not has
                    else "it varies in weight alone, a text's weight="))
            if not has[tag].least <= value <= has[tag].most:
                raise ValueError(f"{self.family}: its axis {tag} goes from {has[tag].least:g} to {has[tag].most:g}, not to {value!r}")
        self.features, self.axes = tuple(sorted(asked.items())), tuple(sorted((t, float(v)) for t, v in axes.items()))
        given = fallback if isinstance(fallback, (list, tuple)) else (fallback,)
        self.fallback = tuple(font_of(f) for f in given)
        self._set()

    def _set(self) -> None:
        faces = tuple((f.digest, f.index, f.file) for f in self.faces)
        self._key = (self.family, faces, self.features, self.axes, self.fallback)

    def __eq__(self, other):
        return isinstance(other, Font) and self._key == other._key

    def __hash__(self):
        return hash(self._key)

    def __repr__(self) -> str:
        return f"<Font {self.family}>"

    def __copy__(self):
        return self

    def __deepcopy__(self, memo):
        return self  # nothing changes one

    @property
    def is_linked(self) -> bool:
        return not self.faces[0].digest

    def with_features(self, tags: dict[str, int], *, over: bool = False) -> Font:
        """This font with those of `tags` that all its faces have and that it states nothing of; with `over`, its
        own places given up for them."""
        more = {t: v for t, v in tags.items() if (over or t not in dict(self.features)) and all(t in f.features for f in self.faces)}
        if not more:
            return self
        new = object.__new__(Font)
        for name in ("family", "faces", "axes", "fallback"):
            setattr(new, name, getattr(self, name))
        new.features = tuple(sorted({**dict(self.features), **more}.items()))
        new._set()
        return new

    # -- one text's face --------------------------------------------------------------------
    def face(self, weight: float, slant: str) -> tuple[Face, float]:
        """The face nearest to a weight and slant, and the weight it is drawn in: first by slant, then by how near
        its width is to a normal one's, then by weight, the lighter of two as near."""
        lean = {NORMAL: (NORMAL, OBLIQUE, ITALIC), ITALIC: (ITALIC, OBLIQUE, NORMAL), OBLIQUE: (OBLIQUE, ITALIC, NORMAL)}[slant]

        def far(f: Face):
            drawn = min(max(weight, f.weights[0]), f.weights[1])
            return min(lean.index(s) for s in f.slants), abs(f.width - 5), abs(drawn - weight), drawn

        best = min(self.faces, key=far)
        return best, far(best)[3]

    def setting(self, weight: float, slant: str, size: float, line_height: float | None = None,
                letter_spacing: float = 0.0) -> tuple[str, int, bool, str]:
        """What a node's style says of a text's face, with `size` its `font_size`: the family, weight and italic of
        `TextStyle`. And what it cannot have of what was asked, for a warning, or ""."""
        face, drawn = self.face(weight, slant)
        leans = slant if slant in face.slants or slant == NORMAL else next((s for s in (ITALIC, OBLIQUE) if s in face.slants), NORMAL)
        if leans == NORMAL and NORMAL not in face.slants:
            leans = face.slants[0]
        lacks = []
        if abs(drawn - weight) >= 1 and not (weight == WEIGHTS[NORMAL] and len(self.faces) == 1):
            there = sorted({w for f in self.faces for w in f.weights})
            lacks.append(f"{_weight(weight)} is drawn as {_weight(drawn)}: {self.family} is there in " + (
                f"weights from {there[0]:g} to {there[-1]:g}" if any("wght" in f.axes for f in self.faces) else
                " and ".join([", ".join(map(_weight, there[:-1]))] * (len(there) > 1) + [_weight(there[-1])])) + " only")
        if slant != NORMAL and leans == NORMAL:
            lacks.append(f"{slant} is drawn upright: {self.family} has no slanted face")
        plain = self.is_linked and not (self.features or self.fallback)
        if plain and line_height is None and not letter_spacing:
            return self.family, round(min(weight, 900)), leans != NORMAL, "; ".join(lacks)
        # what is lent is as heavy and as upright as what it stands beside
        stack = [(self, face, drawn)] + [(f, *f.face(drawn, leans)) for f in _flat(self.fallback)]
        axes = dict(self.axes)
        if "opsz" not in axes and any("opsz" in f.axes for _, f, _ in stack):
            axes["opsz"] = float(size)
        if not 100 <= drawn <= 900 and any("wght" in f.axes for _, f, _ in stack):
            axes["wght"] = float(drawn)
        says = ["font-family: " + ", ".join(
            f'"{f.family}"' if f.is_linked else f'"{_label(a.file)}" sha256:{a.digest} {a.index}' for f, a, _ in stack)]
        if axes:
            says.append("font-variation-settings: " + ", ".join(f'"{t}" {v:g}' for t, v in sorted(axes.items())))
        if self.features:
            says.append("font-feature-settings: " + ", ".join(f'"{t}" {v}' for t, v in self.features))
        if letter_spacing:
            says.append(f"letter-spacing: {letter_spacing:.6g}")
        if line_height is not None:
            says.append(f"line-height: {line_height:.6g}")
        return "; ".join(says), round(min(max(drawn, 1), 1000)), leans != NORMAL, "; ".join(lacks)


def _flat(fonts) -> list[Font]:
    return [g for f in fonts for g in (f, *_flat(f.fallback))]


def _label(file: str) -> str:
    """The name a message gives a file, which is the same wherever its folder stands."""
    return "".join("'" if c == '"' else c for c in os.path.basename(file) if c.isprintable())


def _weight(w: float) -> str:
    """A weight by Manim's name for it, or its number."""
    return next((name for name, v in WEIGHTS.items() if v == w), f"{w:g}")


def weight_number(weight) -> float:
    """A weight as a name (P.BOLD) or a number from 1 to 1000."""
    if isinstance(weight, str) and weight in WEIGHTS:
        return WEIGHTS[weight]
    if isinstance(weight, (int, float)) and not isinstance(weight, bool) and 1 <= weight <= 1000:
        return weight
    raise ValueError(f"weight is one of {', '.join(WEIGHTS)}, or a number from 1 to 1000, not {weight!r}")


def font_of(font) -> Font:
    """What `font=` takes: a linked family's name, a font file, a folder or a list of files, or a `Font`."""
    if isinstance(font, Font):
        return font
    if isinstance(font, str) and (name := font.casefold()) in _NAMED:
        return _NAMED[name]
    if isinstance(font, (list, tuple)) and font:
        return Font(*font)
    if not isinstance(font, (str, os.PathLike)) or not os.fspath(font):
        raise TypeError("font is a family's name, a font file or a folder of them beside the script, or P.Font(...), "
                        f"not {font!r}")
    return Font(font)


# -- where a typeface's faces come from --------------------------------------------------------
def _typeface(given: tuple, family: str | None) -> tuple[str, tuple[Face, ...]]:
    """The typeface's name for a message, and its faces: those of `family`, where it is named."""
    names = [os.fspath(g) if isinstance(g, (str, os.PathLike)) else None for g in given]
    if None in names or "" in names:
        raise TypeError(f"P.Font takes font files, a folder of them, or one linked family's name, not {given[names.index(None if None in names else '')]!r}")
    if len(names) == 1 and (linked := _LINKED.get(names[0].casefold())) is not None:
        if family is not None:
            raise ValueError(f"P.Font({names[0]!r}, family={family!r}): a linked family is one typeface: leave out family=")
        return linked, FAMILIES[linked]
    script = files.beside(call_site()[0])
    name = names[0]
    if len(names) == 1:
        place = script.parent / os.path.expanduser(name)
        if place.is_dir():
            return _of_one(name, _folder(name, place, script), family)
        if "/" not in name and os.sep not in name and Path(name).suffix.lower() not in SUFFIXES + _WEB:
            raise ValueError(_no_family(name, script.parent))
        return _of_one(name, _file(name, script), family)
    parts = [_file(n, script) for n in names]
    whole = f"{name} (and {len(names) - 1} more)"
    if family is not None:
        return _of_one(whole, tuple(f for p in parts for f in p), family)
    return whole, tuple(f for n, p in zip(names, parts) for f in _of_one(n, p, None)[1])  # their author lists them as one


def _of_one(name: str, faces: tuple[Face, ...], family: str | None) -> tuple[str, tuple[Face, ...]]:
    """The faces of one typeface, of what a folder or a collection holds."""
    there = list({f.family.casefold(): f.family for f in reversed(faces)}.values())[::-1]
    says = ", ".join(map(repr, there[:8])) + (f" and {len(there) - 8} more" if len(there) > 8 else "")
    if family is None:
        if len(there) > 1:
            raise ValueError(f"{name!r} holds more than one typeface, {says}: name the one, P.Font({name!r}, family={there[0]!r})")
        return name, faces
    chosen = tuple(f for f in faces if f.family.casefold() == family.casefold())
    if not chosen:
        raise ValueError(f"{name!r} holds no typeface {family!r}: it has {says}")
    return f"{chosen[0].family} of {name}", chosen


def _no_family(name: str, directory: Path) -> str:
    near = sorted(str(p.relative_to(directory)) for sub in ("", "fonts", "font", "assets/fonts") for p in _fonts_in(directory / sub)
                  if name.replace(" ", "").casefold() in p.stem.replace(" ", "").replace("-", "").casefold())
    says = f'no font family "{name}" here: a text names {_BUILT_IN}, or a font file of its own. '
    if near:
        return says + f'{near[0]} is beside the script: write font="{near[0]}"'
    return says + (f'Copy the file beside the script and write font="{name.replace(" ", "")}.ttf": a family that only this '
                   "machine has would be another face on the next")


def _fonts_in(directory: Path, suffixes=SUFFIXES) -> list[Path]:
    try:
        return sorted(p for p in directory.iterdir() if p.suffix.lower() in suffixes and not p.name.startswith(".") and p.is_file())
    except OSError:
        return []


def _folder(name: str, place: Path, script: Path) -> tuple[Face, ...]:
    found = _fonts_in(place)
    if not found:
        web, below = _fonts_in(place, _WEB), [d.name for d in sorted(place.iterdir()) if d.is_dir() and _fonts_in(d)]
        raise ValueError(f"no font files in {name!r} ({place})" + (
            f": those of {', '.join(below)} in it are a typeface, font={os.path.join(name, below[0])!r}" if below else
            f": {web[0].name} is a web font; a typeface's .ttf or .otf files are what a text is set from" if web else ""))
    return tuple(f for p in found for f in _file(os.path.join(name, p.name), script))


def _file(name: str, script: Path) -> tuple[Face, ...]:
    try:
        blob = files.kept(name, script)
    except files.FileUnread as e:
        place = script.parent / os.path.expanduser(name)
        says = str(e)
        if place.exists() and "ASSET_NOT_IMPORTED" in says:
            says = (f"it is outside the project of {script}: copy it beside the script, or bring it in with "
                    f"`palladion-materializer import {place}`")
        if not place.exists() and (there := _fonts_in(place.parent)):
            like = difflib.get_close_matches(place.name, [p.name for p in there], 3, .75) or [p.name for p in there[:3]]
            says += f". Beside it {'is' if len(like) == 1 else 'are'} {', '.join(like)}"
        raise ValueError(f"no font {name!r}: {says}") from None
    try:
        return tuple(f._replace(file=name) for f in _faces(blob))
    except _Unfit as e:
        raise ValueError(f"{name!r} {e}") from None


# -- what a font file says of itself -------------------------------------------------------------
class _Unfit(Exception):
    pass


@functools.lru_cache(maxsize=512)
def _faces(blob: Path) -> tuple[Face, ...]:
    """The faces of the file kept as `blob`, whose name is its digest."""
    data = blob.read_bytes()
    kind = data[:4]
    if kind in (b"wOFF", b"wOF2"):
        raise _Unfit("is a web font, packed for a browser: save it as .ttf or .otf (fontTools: `fonttools ttLib.woff2 decompress`), or take "
                     "the desktop file its maker gives")
    try:
        starts = struct.unpack_from(f">{struct.unpack_from('>I', data, 8)[0]}I", data, 12) if kind == b"ttcf" else (0,)
        if kind not in (b"ttcf", b"\0\1\0\0", b"OTTO", b"true"):
            raise _Unfit("is no TrueType or OpenType font")
        if faces := tuple(_read(data, at, i, blob.name) for i, at in enumerate(starts)):
            return faces
    except (struct.error, IndexError, UnicodeError):
        pass
    raise _Unfit("cannot be read as a font: it is cut short or damaged, so fetch it again")


def _read(data: bytes, at: int, index: int, digest: str) -> Face:
    def u16(o: int) -> int:
        return struct.unpack_from(">H", data, o)[0]

    tables = {}
    for o in range(at + 12, at + 12 + 16 * u16(at + 4), 16):
        start, length = struct.unpack_from(">2I", data, o + 8)
        if start + length > len(data):
            raise IndexError
        tables[data[o:o + 4]] = start
    if not tables.keys() & {b"glyf", b"CFF ", b"CFF2"}:
        raise _Unfit("has no outlines, only pictures of its characters, and a text is drawn from outlines")
    if missing := {b"head", b"cmap", b"hmtx", b"maxp"} - tables.keys():
        raise _Unfit(f"cannot be read as a font: it has no {min(missing).decode()} table")
    style = u16(tables[b"head"] + 44)
    weight, width, italic, oblique = 700 if style & 1 else 400, 5, bool(style & 2), False
    if (os2 := tables.get(b"OS/2")) is not None:
        weight, width, flags = u16(os2 + 4), u16(os2 + 6), u16(os2 + 62)
        italic, oblique = bool(flags & 1), bool(flags & 512)
    axes = {}
    if (fvar := tables.get(b"fvar")) is not None:
        for k in range(u16(fvar + 8)):
            o = fvar + u16(fvar + 4) + k * u16(fvar + 10)
            axes[data[o:o + 4].decode("latin-1").strip()] = Axis(*(v / 65536 for v in struct.unpack_from(">3i", data, o + 4)))
    names = _names(data, tables[b"name"], u16) if b"name" in tables else {}
    said = " ".join(names.get(k, "") for k in (2, 4, 17)).casefold()  # some lack the flags and say it in their name
    italic, oblique = italic or "italic" in said, oblique or "oblique" in said or "slanted" in said
    slants = (OBLIQUE,) if oblique else (ITALIC,) if italic else (NORMAL,)
    if slants == (NORMAL,):
        slants += (ITALIC,) if "ital" in axes else (OBLIQUE,) if "slnt" in axes else ()
    features = set()
    for tag in (b"GSUB", b"GPOS"):
        if tag in tables:
            o = tables[tag] + u16(tables[tag] + 6)
            features |= {data[p:p + 4].decode("latin-1") for p in range(o + 2, o + 2 + 6 * u16(o), 6)}
    least, _, most = axes.get("wght", (weight,) * 3)
    return Face("", digest, index, names.get(16) or _without_style(names.get(1, "")), (least, most), slants,
                width if 1 <= width <= 9 else 5, axes, frozenset(features))


def _names(data: bytes, at: int, u16) -> dict[int, str]:
    """The file's names in English, or in what language it has them, by their number."""
    out: dict[int, tuple] = {}
    for o in range(at + 6, at + 6 + 12 * u16(at + 2), 12):
        platform, encoding, language, name, length, start = struct.unpack_from(">6H", data, o)
        if platform not in (0, 1, 3) or platform == 1 and encoding:
            continue
        text = data[at + u16(at + 4) + start:][:length].decode("mac-roman" if platform == 1 else "utf-16-be", "replace")
        rank = 3 if platform == 3 and language == 0x409 else 2 if platform == 0 else 1
        if rank > out.get(name, (0,))[0]:
            out[name] = rank, text
    return {name: text for name, (_, text) in out.items()}


_STYLES = {"thin", "hairline", "extralight", "ultralight", "light", "semilight", "book", "regular", "normal", "roman", "medium",
           "semibold", "demibold", "demi", "bold", "extrabold", "ultrabold", "black", "heavy", "extrablack", "ultrablack",
           "italic", "oblique", "extra", "ultra", "semi", "condensed", "expanded", "narrow", "wide"}


def _without_style(family: str) -> str:
    """An old file names a family for every four styles, "Recoleta Black": the typeface's own name."""
    words = family.replace("-", " ").split()
    while len(words) > 1 and words[-1].casefold() in _STYLES:
        words.pop()
    return " ".join(words)


_NAMED = {name: Font(name) for name in _LINKED}

__all__ = ["Font"]
