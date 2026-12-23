"""The parts of an imported picture by what the file calls them (C2): by id and name, by a selector, and as a tree to read.

A part of a picture has the element it comes from (`Mobject._element`, a `client.vector.SvgElement`). One the import added
has none, and stands for nothing an author could ask for: a selector sees through it to what is in it."""

from __future__ import annotations

import difflib
import re

from palladion.ir import schema_fb as fb

_SIMPLE = re.compile(r"\s*(>)?\s*((?:[\w-]+|\*)?(?:[#.][\w-]+|\[[\w:-]+(?:=[^\]]*)?\])*)")


def walk(part, above: tuple = ()):
    """Each part under `part` in the file's order, clips and masks after what they act on, with those above it."""
    for m in [*part._submobjects, *(part._parts() if hasattr(part, "_parts") else ())]:
        yield m, above
        yield from walk(m, (*above, m))


def element(m):
    return m.__dict__.get("_element")


def named(part, name: str):
    by_id = by_label = by_class = None
    every = {}
    for m, _ in walk(part):
        e = element(m)
        if e is None:
            continue
        for said in (e.id, e.label):
            if said:
                every.setdefault(said, m)
        if e.id == name and by_id is None:
            by_id = m
        if e.label == name and (by_label is None or e.layer and not element(by_label).layer):
            by_label = m
        if name in e.classes:
            by_class = True
    found = by_id if by_id is not None else by_label
    if found is not None:
        return found
    near = difflib.get_close_matches(name, every, 3, .5)
    raise KeyError(f"{part!r} has no part {name!r}" + (f"; near it: {', '.join(map(repr, near))}" if near else "")
                   + (f". It is a class: `select('.{name}')` gives all that have it" if by_class else "")
                   + ("" if near or by_class else ". `print(picture.parts())` shows all of them" if every else
                      ": the file names none"))


def _parsed(css: str) -> list:
    """The selectors of `css`, each its steps from the last: `(directly under the one before, tag, id, classes, attributes)`."""
    out = []
    for one in css.split(","):
        steps, at, one = [], 0, one.strip()
        while at < len(one):
            m = _SIMPLE.match(one, at)
            if m is None or not m[2]:
                raise ValueError(f"select({css!r}): a selector is made of tags, `#id`, `.class` and `[name=...]`, one inside "
                                 "another by a space or `>`")
            if m[1] and not steps:
                raise ValueError(f"select({css!r}): `>` stands between two parts, `\"g > path\"`; what lies directly in a part "
                                 "is in its `.submobjects`")
            tag = re.match(r"[\w-]+|\*", m[2])
            rest = m[2][tag.end():] if tag else m[2]
            steps.append((bool(m[1]), tag[0] if tag and tag[0] != "*" else None, re.findall(r"#([\w-]+)", rest),
                          re.findall(r"\.([\w-]+)", rest), re.findall(r"\[([\w:-]+)(?:=[\"']?([^\]\"']*)[\"']?)?\]", rest)))
            at = m.end()
        if not steps:
            raise ValueError(f"select({css!r}): an empty selector")
        out.append(steps[::-1])
    return out


def _is(m, step) -> bool:
    e = element(m)
    _, tag, ids, classes, attributes = step
    if e is None or tag is not None and tag != e.name or any(i != e.id for i in ids) or not set(classes) <= set(e.classes):
        return False
    for name, value in attributes:
        said = {"id": e.id, "label": e.label, "inkscape:label": e.label, "data-name": e.label, "class": " ".join(e.classes)}
        if name not in said:
            raise ValueError(f"select: [{name}] is not kept of a part; id, class and label are")
        if said[name] is None or value and said[name] != value:
            return False
    return True


def _fits(m, above: tuple, steps: list) -> bool:
    if not _is(m, steps[0]):
        return False
    if len(steps) == 1:
        return True
    seen = [a for a in above if element(a) is not None][::-1]
    for k, a in enumerate(seen[:1] if steps[0][0] else seen):
        if _fits(a, tuple(seen[k + 1:][::-1]), steps[1:]):
            return True
    return False


def selected(part, css: str):
    from .collection import VGroup

    choices = _parsed(css)
    found = [m for m, above in walk(part) if any(_fits(m, above, steps) for steps in choices)]
    if not found:
        raise KeyError(f"{part!r}: nothing in it fits {css!r}; `print(picture.parts())` shows its ids and classes")
    return VGroup(*dict.fromkeys(found))


class Parts:
    """The tree of a picture's parts, as text and as `(part, depth)` pairs."""

    def __init__(self, part):
        self.part = part
        self.rows = [(m, len([a for a in above if element(a) is not None])) for m, above in walk(part) if element(m) is not None]

    def __iter__(self):
        return iter(m for m, _ in self.rows)

    def __len__(self) -> int:
        return len(self.rows)

    def __str__(self) -> str:
        out = [f"{self.part!r}  {_size(self.part)}"]
        for m, depth in self.rows:
            e = element(m)
            said = [e.name]
            if e.id:
                said.append("#" + e.id)
            said += ["." + c for c in e.classes]
            if e.label and e.label != e.id:
                said.append(("layer " if e.layer else "") + repr(e.label))
            if e.text:
                said.append(f"says {e.text!r}")
            part = m.node.group_part
            said += ["clips what it is in"] * (part == fb.Part.Clip) + ["masks what it is in"] * (part == fb.Part.Mask)
            said += ["hidden"] * (m.visible is False)
            out.append("  " * (depth + 1) + " ".join(said) + f"  {_size(m)}")
        return "\n".join(out)

    __repr__ = __str__


def _size(m) -> str:
    try:
        w, h = float(m.width), float(m.height)
        x, y = (float(v) for v in m.get_center()[:2])
    except (TypeError, ValueError):
        return ""
    return f"{w:.3g} x {h:.3g} at ({x:.3g}, {y:.3g})"


__all__ = ["Parts", "named", "selected", "walk"]
