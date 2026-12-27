"""The parts of an imported picture by what the file calls them (C2): by id and name, by a selector, and as a tree to read.

A part of a picture has the element it comes from (`Mobject._element`, a `client.vector.SvgElement`). One the import added
has none, and stands for nothing an author could ask for: a selector sees through it to what is in it."""

from __future__ import annotations

import difflib
import re

import numpy as np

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


def selected(part, css: str | None, inside=None):
    from .collection import VGroup
    from .vmobject import VMobject

    if css is None:
        if inside is None:
            raise TypeError("select takes a selector, `fox.select('.fur')`, or a place, `fox.select(inside=shape)`")
        found = [m for m, _ in walk(part) if isinstance(m, VMobject) and not m._submobjects and len(m.points)
                 and m.node.group_part == fb.Part.Content]
    else:
        choices = _parsed(css)
        found = [m for m, above in walk(part) if any(_fits(m, above, steps) for steps in choices)]
        if not found:
            classes = sorted({"." + c for m, _ in walk(part) if element(m) is not None for c in element(m).classes if not c.startswith("beside-")})
            raise KeyError(f"{part!r}: nothing in it fits {css!r}; " + (f"it has {', '.join(classes[:20])}; " if classes else "")
                           + "`print(picture.parts())` shows its ids and classes")
    if inside is not None:
        area = [_outline(m) for m in _drawn(inside)]
        if not area:
            raise ValueError(f"select(inside=...): {inside!r} is no shape, nor has any")
        found = [m for m in found if _within(m, area)]
        if not found:
            raise KeyError(f"{part!r}: nothing {'' if css is None else f'that fits {css!r} '}lies inside {inside!r}, which is "
                           f"{_Sizes()(inside)}; it is {_Sizes()(part)}")
    return VGroup(*dict.fromkeys(found))


def _drawn(of) -> list:
    """The shapes of an object, or of several."""
    from .vmobject import VMobject

    members = [m for o in (of if isinstance(of, (list, tuple)) else (of,)) for m in (o, *(m for m, _ in walk(o)))]
    return [m for m in members if isinstance(m, VMobject) and len(m.points)]


def _curves(m, at) -> np.ndarray:
    """Points of each curve of a shape, in the scene: curves by the places `at` by x and y."""
    points = m.points
    if points.dtype == object:
        raise ValueError(f"select(inside=...): {m!r} moves with a value: where it lies is not known before the scene")
    curves = np.asarray(points, float)[:, :2].reshape(-1, 4, 2)
    t = np.asarray(at, float)[:, None]
    weights = np.hstack([(1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3])
    return np.einsum("tk,ckx->ctx", weights, curves)


def _outline(m) -> np.ndarray:
    """A shape's edge as straight pieces, (x, y, x', y') each, its open parts closed."""
    p = _curves(m, np.linspace(0, 1, 9))
    out = [np.concatenate([p[:, :-1], p[:, 1:]], axis=2).reshape(-1, 4)]
    first = np.array([True, *np.any(np.abs(p[1:, 0] - p[:-1, -1]) > 1e-6, axis=1)])
    starts, ends = p[first, 0], p[np.append(first[1:], True), -1]
    return np.vstack([*out, np.hstack([ends, starts])])


def _within(m, area: list) -> bool:
    """Whether most of what `m` draws lies in one of the outlines: points spread over it, or along it if it is a line."""
    shapes = _drawn(m)
    if not shapes:
        return False
    edge = np.concatenate([_curves(s, (0, .25, .5, .75)).reshape(-1, 2) for s in shapes])
    own = [_outline(s) for s in shapes if not (s.node.fill_opacity == 0 and s.node.stroke_width != 0)]
    at = edge
    if own:
        low, high = edge.min(0), edge.max(0)
        net = np.stack(np.meshgrid(*(low + (high - low) * (np.arange(24) + .5) / 24 for low, high in zip(low, high))), -1).reshape(-1, 2)
        inner = net[np.any([_in(net, o) for o in own], axis=0)]
        at = inner if len(inner) >= 8 else edge
    return bool(np.mean(np.any([_in(at, o) for o in area], axis=0)) > .5)


def _in(points: np.ndarray, outline: np.ndarray) -> np.ndarray:
    """Which points the outline goes round (the non-zero rule)."""
    x0, y0, x1, y1 = outline.T
    x, y = points[:, 0, None], points[:, 1, None]
    side = (x1 - x0) * (y - y0) - (x - x0) * (y1 - y0)
    up, down = (y0 <= y) & (y < y1) & (side > 0), (y1 <= y) & (y < y0) & (side < 0)
    return (up.sum(1) - down.sum(1)) != 0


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
        size = _Sizes()
        out = [f"{self.part!r}  {size(self.part)}"]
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
            out.append("  " * (depth + 1) + " ".join(said) + f"  {size(m)}")
        return "\n".join(out)

    __repr__ = __str__


class _Sizes:
    """The size and the middle of each part of one tree, as its own `width`, `height` and `get_center()` say them. Those
    read every point a layer holds; here each shape is read once, and a layer is as large as what it holds."""

    def __init__(self):
        self.of: dict = {}

    def __call__(self, m) -> str:
        try:
            box = self.box(m)
            if box is None:
                w, h = float(m.width), float(m.height)
                x, y = (float(v) for v in m.get_center()[:2])
            else:
                (w, h), (x, y) = box[0, 1] - box[0, 0], (box[1, 0] + box[1, 1]) / 2
        except (TypeError, ValueError):
            return ""
        return f"{w:.3g} x {h:.3g} at ({x:.3g}, {y:.3g})"

    def box(self, m) -> np.ndarray | None:
        """The least and the largest x and y of its points, then of its anchors; `None` for what has to be asked itself:
        what moves by a value, holds nothing, or is a group of another kind."""
        if id(m) not in self.of:
            self.of[id(m)] = self._box(m)
        return self.of[id(m)]

    def _box(self, m) -> np.ndarray | None:
        from .layer import Layer

        if isinstance(m, Layer):
            if "_own_time" in m.__dict__ or any(m._base_box(k) is not None for k in ("points", "anchor")):
                return None
            inner = [self.box(k) for k in m._submobjects]
            if not inner or any(b is None for b in inner):
                return None
            every = np.array(inner)
            return np.stack([every[:, :, 0].min(0), every[:, :, 1].max(0)], axis=1)
        if m._submobjects or m._owns_members():
            return None
        out = []
        for anchors in (False, True):
            groups = [g for g in m._placed_groups(anchors) if len(g[0])]
            if not groups or any(a.dtype == object or any(o is not None for o in off) for a, off in groups):
                return None
            every = np.concatenate([a[:, :2] for a, _ in groups])
            out.append([every.min(0), every.max(0)])
        return np.array(out)


__all__ = ["Parts", "named", "selected", "walk"]
