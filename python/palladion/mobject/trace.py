"""`trace`: a drawn or painted picture as shapes (C2).

The engine makes an SVG file of the picture (rust/palladion_vector/src/trace), which stands beside it and is read as any
SVG file is. So an author can open the drawing, move a point and name a part, and what they did stays: a file that is not
as it was written is never written again.
"""

from __future__ import annotations

import hashlib
import os
import re
import warnings
from pathlib import Path

import numpy as np

from palladion.expr import call_site

from .layer import _down
from .svg import SVGMobject, _file

# Counts up when the tracing of the same picture comes out otherwise: files nobody edited are then made anew.
VERSION = 1

_HEAD = re.compile(rb"\A(?:\s*<\?xml.*?\?>)?\s*<!-- traced from .*? \((\d+) by (\d+) pixels\): (\w+) (\w+)\..*?-->(?:\r?\n)?", re.DOTALL)
_KEY = re.compile(rb'<svg [^>]*?data-traced="(\w+)"')
_made: dict[Path, tuple] = {}  # what this process traced: the picture, the key, and where it was asked for


class TraceWarning(UserWarning):
    """An edited drawing is older than what it was traced from, or could not be written."""


def trace(picture, *, height: float | None = None, width: float | None = None, colors=None, lines: bool | None = None,
          tolerance: float = .6, ground=None, crop=None, parts=None, labels=None, svg=None, **options) -> SVGMobject:
    """A picture as shapes: `head = P.trace("art/head.png", height=4)`, a PNG, JPEG, WebP or GIF file beside the script. Its
    areas are closed shapes and its drawn lines strokes along their middle, in a layer of parts as `P.SVGMobject` gives. It
    lies where `P.ImageMobject` of the picture with that height would.

    `head["areas"]` holds the areas from the back, `head["lines"]` the lines over them. An area has its colour's name as its
    class and is numbered within it: `head.select(".cream")`, `head["cream-2"]`. A line has the areas it runs beside:
    `head.select(".beside-cream-2")`. `head.select(inside=P.Circle(1))` takes what lies in a place, and
    `head.at_pixel(x, y)` is where a pixel of the picture is.

    `colors` is how many colours it has at most, or a list of them; without it as many as can be told apart. `lines=False`
    makes thin dark shapes areas too, `lines=True` strokes; without it the look of the picture decides. `tolerance` is how
    far a curve may be from what is drawn, in the picture's pixels: more of it gives fewer points. `ground="white"` is the
    paper's colour, which goes where it reaches the picture's edge. `crop=(x, y, width, height)`, in pixels from the upper left, takes that much
    as if it were the whole picture: one drawing of a sheet.

    `parts={"arm": (x, y, width, height)}` puts what lies in a box into a layer of that name, `head["arm"]`; later ones lie
    over earlier ones. With `labels="head-parts.png"`, a picture of the same size painted flat, a part is a colour of it:
    `parts={"arm": "#ff0000"}`.

    The drawing is written beside the picture as `head.png.trace.svg`, or where `svg=` says, and `svg=False` writes none. Edit it
    in any drawing program: an edited file is used as it is, and never written over. Remove it to trace the picture anew."""
    from .typeset import measure_provider

    name, data = _file(picture)
    if data.lstrip()[:5] in (b"<?xml", b"<svg ", b"<!DOC"):
        raise ValueError(f"{name} is made of shapes already: `P.SVGMobject({name!r})`")
    label_data = None if labels is None else _file(labels)[1]
    how = _how(name, colors, lines, tolerance, ground, crop, parts, labels)
    key = hashlib.blake2b(repr((VERSION, sorted(how.items()))).encode() + b"\0" + hashlib.sha256(data).digest()
                          + hashlib.sha256(label_data or b"").digest(), digest_size=8).hexdigest()
    path = _beside(picture, crop) if svg is None or svg is True else None if svg is False else _place(svg)
    kept = path.read_bytes() if path is not None and path.is_file() else None
    size, use = None, kept
    if kept is not None:
        head = _HEAD.match(kept)
        if head is None or head[4].decode() != _sum(kept[head.end():]):  # someone's own work by now
            of = _KEY.search(kept)
            if of and of[1].decode() != key:
                _say(f"{path} was edited, so it is used as it is; {name} or what `trace` is told has changed since it was "
                     "traced. Remove or rename the file to trace the picture anew")
            elif not of and (source := _source(picture)) is not None and source.stat().st_mtime_ns > path.stat().st_mtime_ns:
                _say(f"{path} is used as it is; it does not say what it was traced from, and {name} is newer. Remove or rename the "
                     "file to trace the picture anew")
        elif head[3].decode() != key:
            use = None
            was = _made.get(path)
            if was is not None and was[0] == name and was[1] != key and was[2] != call_site()[:2]:
                _say(f"{path} was traced in another way at line {was[2][1]}, so each run traces both anew, and neither keeps an "
                     "edit: name a file for each with `svg=`")
        size = head and (int(head[1]), int(head[2]))
    if use is None:
        body = measure_provider().trace_picture(data, label_data, name=name, **how)
        body = body.replace(b"<svg ", f'<svg data-traced="{key}" '.encode(), 1)  # programs that drop comments keep it
        size = tuple(int(v) for v in re.search(rb'width="(\d+)" height="(\d+)"', body).groups())
        use = (f"<!-- traced from {Path(name).name.replace('--', '-')} ({size[0]} by {size[1]} pixels): {key} {_sum(body)}. Edit this file "
               "as you like: palladion uses an edited one as it is and does not write over it. -->\n").encode() + body
        if path is not None:
            now = path.read_bytes() if path.is_file() else None
            if now is not None and now != kept:  # saved in a drawing program meanwhile
                _say(f"{path} was saved while {name} was being traced: the saved drawing is used and stays")
                use = now
            else:
                _write(path, use)
    if height is None and width is None:
        height = 8 * (size or _size(use))[1] / 1080  # as `ImageMobject`
    if path is not None:
        _made[path] = (name, key, call_site()[:2])
    made = SVGMobject.__new__(SVGMobject)
    made._read(str(path) if path is not None else name, use, height=height, width=width, page=True, **options)
    wide, high = size or _size(use)
    each = height / high if width is None else width / wide
    left, top = (0, 0) if crop is None else how["crop"][:2]
    # From a pixel (x, y, 1) to the layer's own coordinates, which go with it.
    drawn = np.array([[each, 0, 0], [0, -each, 0], [-(left + wide / 2) * each, (top + high / 2) * each, 0]])
    into, at = _down(made, made)
    drawn[2] -= np.array(at, float)
    made._pixels = drawn @ np.linalg.inv(into).T
    return made


def _how(name, colors, lines, tolerance, ground, crop, parts, labels) -> dict:
    if colors is not None and not isinstance(colors, int):
        colors = tuple(_rgb(c) for c in ([colors] if isinstance(colors, str) else colors))
    if colors is not None and (not colors or isinstance(colors, int) and not 0 < colors <= 256):
        raise ValueError(f"colors={colors!r}: how many colours the picture has, up to 256, or a list of them")
    if not 0 < tolerance < 1000:
        raise ValueError(f"tolerance={tolerance!r}: how many pixels a curve may be off, above 0")
    if crop is not None:
        crop = tuple(int(round(v)) for v in crop)
        if len(crop) != 4 or min(crop) < 0 or 0 in crop[2:]:
            raise ValueError(f"crop={crop!r}: x, y, width and height in pixels, from the picture's upper left corner")
    told = []
    for part, at in (parts or {}).items():
        if not re.fullmatch(r"[A-Za-z_][\w-]*", part):
            raise ValueError(f"parts: a part's name is one word of letters, digits, - and _, not {part!r}")
        if part in ("areas", "lines"):
            raise ValueError(f"parts: {part!r} is what every tracing has; give the part another name")
        if isinstance(at, (tuple, list)) and len(at) == 4 and not isinstance(at[0], str):
            told.append((part, tuple(float(v) for v in at)))
        elif labels is None:
            raise ValueError(f"parts: {part!r} is a box in pixels, (x, y, width, height), not {at!r}; a colour is looked up in "
                             "`labels=`, a picture of the same size painted flat")
        else:
            told.append((part, _rgb(at)))
    if labels is not None and not any(len(at) == 3 for _, at in told):
        raise ValueError(f'labels={labels!r} is for parts told by their colour in it: parts={{"arm": "#ff0000"}}')
    return {"colors": colors, "lines": None if lines is None else bool(lines), "tolerance": float(tolerance),
            "ground": None if ground is None else _rgb(ground), "crop": crop, "parts": tuple(told)}


def _rgb(color) -> tuple[int, int, int]:
    from .style import _paint_color

    return tuple(min(255, max(0, round(255 * float(v)))) for v in tuple(_paint_color(color))[:3])


def _sum(body: bytes) -> str:
    # A file checked out where lines end in two characters is the same file.
    return hashlib.blake2b(body.replace(b"\r\n", b"\n"), digest_size=8).hexdigest()


def _place(given) -> Path:
    """The drawing's file: one that is there, here or beside the script, as files are looked for, else a new one beside the
    script."""
    path = Path(os.fspath(given)).expanduser()
    return path if path.is_absolute() or path.is_file() else Path(call_site()[0]).parent / path


def _source(picture) -> Path | None:
    path = Path(os.fspath(picture)).expanduser()
    return next((p for p in (path, Path(call_site()[0]).parent / path) if p.is_file()), None)


def _beside(picture, crop) -> Path:
    path = _source(picture)
    which = "" if crop is None else "." + "-".join(str(int(round(v))) for v in crop)
    return path.with_name(f"{path.name}{which}.trace.svg")


def _write(path: Path, data: bytes) -> None:
    part = path.with_name(f".{path.name}.{os.getpid()}")
    try:
        part.write_bytes(data)
        os.replace(part, path)
    except OSError as e:
        part.unlink(missing_ok=True)
        _say(f"the traced drawing could not be written to {path} ({e.strerror or e}): it is used all the same, and traced again "
             "each time. `svg=` names another place, `svg=False` asks for no file")


def _size(svg: bytes) -> tuple[float, float]:
    page = re.search(rb'<svg [^>]*?viewBox="\s*[\d.eE+-]+[\s,]+[\d.eE+-]+[\s,]+([\d.eE+]+)[\s,]+([\d.eE+]+)\s*"', svg)
    if page is None:
        raise ValueError("the edited drawing has no viewBox, which says how many pixels the picture has: "
                         "save it with one, or remove the file to trace the picture anew")
    return float(page[1]), float(page[2])


def _say(text: str) -> None:
    warnings.warn_explicit(TraceWarning(text), TraceWarning, *call_site())


__all__ = ["trace"]
