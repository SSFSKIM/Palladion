"""`clear=`: a solid that is seen through its bending faces, glass, water, ice or a gem (C12; package.fbs ClearBody). What an author
says of it is a `Clear`, or the name of one; what its mesh has to be is in `closing.py`."""

from __future__ import annotations

import difflib
import math
from dataclasses import dataclass

import numpy as np

from palladion import expr as X
from palladion.core import ClearBody
from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.values import fold, is_expr
from palladion.theme.colors import LiveColor, _computed, linear_to_srgb, srgb_to_linear
from palladion.theme.colors import color as _color

from .closing import closed

# By name: the index, what white light has become after the body's own mean thickness (linear Rec. 709), and the roughness of its
# faces. Chosen on pictures (docs/doperpowers/ledgers/2026-12-25-3d-picture-study-14-clear-solids.md, 7).
KINDS = {
    "glass": (1.5, (0.96, 0.985, 0.97), 0.0),
    "water": (1.333, (0.93, 0.975, 0.985), 0.0),
    "ice": (1.31, (0.88, 0.95, 0.97), 0.22),
    "frosted glass": (1.5, (0.93, 0.97, 0.95), 0.42),
    "diamond": (2.42, (0.99, 0.99, 0.98), 0.0),
    "ruby": (1.77, (0.5, 0.008, 0.03), 0.0),
    "sapphire": (1.77, (0.015, 0.06, 0.45), 0.0),
    "emerald": (1.58, (0.02, 0.38, 0.12), 0.0),
    "amber": (1.54, (0.72, 0.26, 0.02), 0.0),
    "whisky": (1.36, (0.8, 0.4, 0.07), 0.0),
    "air": (1.0, (1.0, 1.0, 1.0), 0.0),
}
_LISTED = ", ".join(f'"{k}"' for k in KINDS if k != "air") + ', and "air" for a bubble in another'

# The roughness of a surface that says none. The very object: `roughness=0.5` written beside `clear=` is another one, and refused.
ROUGHNESS = float("0.5")


def encoded(light):
    """Linear light, from 0 to 1, as a colour; all of it is white to the last bit."""
    return linear_to_srgb(light) if any(map(is_expr, light)) else _computed([1.0 if c == 1 else x for c, x in zip(light, linear_to_srgb(light), strict=True)])


def refuse(message: str, fix: str | None = None):
    raise DiagnosticError("SURFACE_CLEAR_INVALID", message, *call_site(), fix=fix)


def _number(name: str, value, low: float, high: float, what: str, *, open_low: bool = False, follows: bool = False):
    v = fold(value)
    if is_expr(v):
        if follows:
            return v
        refuse(f"Clear({name}=...) follows a value, which it can't yet: it is one for the whole film",
               "Its tint, its roughness and the solid's opacity may follow a value.")
    if isinstance(v, (bool, np.bool_)) or not isinstance(v, (int, float, np.integer, np.floating)) or not math.isfinite(v) or not (
            low < v <= high if open_low else low <= v <= high):
        refuse(f"Clear({name}={value!r}): {what}")
    return float(v)


@dataclass(frozen=True, init=False, repr=False)
class Clear:
    """What a clear solid is: `P.Clear("ruby")`, one of these changed, `P.Clear("ruby", after=2)`, or one of your own,
    `P.Clear(ior=1.77, tint="#c8102e", after=.4)`. A name alone is enough where nothing is changed: `P.Sphere(clear="glass")`.
    There are "glass", "water", "ice", "frosted glass", "diamond", "ruby", "sapphire", "emerald", "amber", "whisky", and "air"
    for a bubble in another.

    `ior`, its index of refraction from 1 to 4, is how much it bends what is seen through it, and how much its faces mirror:
    water 1.33, glass 1.5, diamond 2.4. `tint` is what white light has become `after` so long a way inside, in units of the
    scene. So a thick piece is darker than a thin one. Without `after` it is the body's own mean thickness (four times its
    volume over its area), and a bead and a boulder of one stuff have one colour. `roughness` is that of its faces, 0 for polished: above
    it, what is seen through them is blurred, the more the further away it stands. `thin=True` is for one sheet that stands
    for a wall, a pane or a soap bubble: it bends nothing, and `tint` is what light has become behind it.

    Solids and surfaces are seen through it. Lines, flat drawings, text and what is itself see-through aren't yet, and end at its
    edge: put no graph behind a glass. A `thin=True` sheet shows them all."""

    ior: float
    tint: object
    after: float | None
    roughness: object
    thin: bool

    def __init__(self, name: str | Clear | None = None, /, *, ior=None, tint=None, after=None, roughness=None, thin=None, **others):
        for theirs, ours in (("color", "tint"), ("depth", "after"), ("distance", "after"), ("thickness", "after"), ("index", "ior")):
            if theirs in others:
                refuse(f"Clear({theirs}={others[theirs]!r}): the word is {ours}=", "tint= is what white light has become, and "
                       "after= the length of the way after which it has, in units of the scene: P.Clear(tint=\"#c8102e\", after=.4).")
        if others:
            raise TypeError(f"Clear() has no {next(iter(others))}=: it takes ior=, tint=, after=, roughness= and thin=")
        if name is None:
            of = 1.5, (1.0, 1.0, 1.0), 0.0
        elif isinstance(name, Clear):
            of = None
        elif isinstance(name, str) and name in KINDS:
            of = KINDS[name]
        elif isinstance(name, str):
            near = difflib.get_close_matches(name.lower().replace("_", " "), KINDS, 1, 0.6)
            refuse(f"there is no clear {name!r}" + (f": {near[0]!r}?" if near else ""), f"There are {_LISTED}. One of your own is "
                   'P.Clear(ior=1.5, tint="#d8f0e4", after=2).')
        else:
            refuse(f"clear={name!r} doesn't say what a clear solid is", f'Give a name, clear="glass", or a P.Clear(...). There are {_LISTED}.')
        put = lambda k, v: object.__setattr__(self, k, v)  # noqa: E731
        if of is None:
            for k in ("ior", "tint", "after", "roughness", "thin", "_name"):
                put(k, getattr(name, k))
        else:
            for k, v in (("ior", of[0]), ("tint", encoded(of[1])), ("after", None), ("roughness", of[2]), ("thin", False), ("_name", name)):
                put(k, v)
        if ior is not None:
            put("ior", _number("ior", ior, 1, 4, "an index of refraction, from 1, air's, to 4; water has 1.33 and glass 1.5"))
        if tint is not None:
            put("tint", _tint(tint))
        if after is not None:
            put("after", _number("after", after, 0, math.inf, "a length above 0, in units of the scene, after which white light has become the tint",
                                 open_low=True))
        if roughness is not None:
            put("roughness", _number("roughness", roughness, 0, 1, "how dull its faces are, from 0, polished, to 1", follows=True))
        if thin is not None:
            if not isinstance(thin, (bool, np.bool_)):
                raise TypeError(f"Clear(thin={thin!r}): True where one sheet stands for a wall, or False")
            put("thin", bool(thin))
        if self.thin and self.after is not None:
            refuse(f"Clear(after={self.after:g}, thin=True): a sheet has no way inside it, so its tint is what light has become behind it",
                   "Leave after= out, or thin=True where the mesh is a closed body.")

    def __repr__(self) -> str:
        of, said = (Clear(self._name), [f'"{self._name}"']) if self._name else (Clear(), [])
        for k in ("ior", "tint", "after", "roughness", "thin"):
            v = getattr(self, k)
            if is_expr(v) or isinstance(v, LiveColor):
                said.append(f"{k}=...")
            elif v != getattr(of, k):
                said.append(f'{k}="{v.to_hex()}"' if k == "tint" else f"{k}={v:g}" if k != "thin" else f"{k}={v}")
        return f"P.Clear({', '.join(said)})"


def _tint(value):
    from palladion.paint.gradients import Paint

    if isinstance(value, Paint) or isinstance(value, (list, tuple)) and value and not isinstance(value, str) and isinstance(value[0], (str, tuple, list)):
        refuse("Clear(tint=...): one colour, and here an image or several: light takes on one colour all through a body",
               "Lay the picture on a thing of its own, behind the clear one or in it.")
    return _color(value)


def clear_of(value) -> Clear:
    """What an author gives as `clear=`."""
    return value if isinstance(value, Clear) else Clear(value)


# ------------------------------------------------------------------------------- beside the other words of a look

def refuse_beside(what: str, name: str, clear=None) -> None:
    """Refuses `name`, a part of its look that `what` states beside `clear=`."""
    first = _first(clear._name if isinstance(clear, Clear) else clear if isinstance(clear, str) else None)
    if name == "roughness":
        fix = f"Say it of the clear solid: clear=P.Clear({first}roughness=.3)."
    elif name == "metalness":
        fix = "Leave metalness= out: a metal lets no light in. How much a clear face mirrors goes with its index, P.Clear(ior=1.5)."
    elif name == "specular" or name.startswith(("coat", "sheen", "anisotropy")):
        fix = f"Leave {name}= out: how much a clear face mirrors goes with its index, P.Clear(ior=1.5), and nothing lies on it."
    elif name in ("emission", "emission_strength", "unlit"):
        fix = f"Leave {name}= out: what shines is a thing of its own, a P.Lamp or a solid with emission=, in the clear one or behind it."
    elif name in ("normal", "occlusion"):
        fix = f"Leave {name}= out, or give the mesh the shape itself: what is seen through it bends by that."
    elif name == "material":
        fix = "Leave one of the two out; what a clear solid is made of is what clear= says."
    else:
        fix = f'Give the body its one colour in it, clear=P.Clear({first}tint="#c8102e"); something printed on it is a thing of its own, just outside.'
    refuse(f"{what}: {name}= beside clear=, which says what it is made of", fix)


def _first(name: str | None) -> str:
    return f'"{name}", ' if name else ""


def refuse_look(what: str, clear, beside: dict) -> None:
    """Refuses the first word of `beside` that is stated."""
    for name, stated in beside.items():
        if stated:
            refuse_beside(what, name, clear)


# -------------------------------------------------------------------------------------------------- on a surface

def make_clear(node, what: str, clear: Clear, *, plain=None, own: float | None = None) -> None:
    """Makes `node` a clear solid. `plain`: the colour, metalness and roughness it has when it is none any more, its own as they
    stand unless given. `own`: the mean thickness of a formula's surface, where who makes it knows it."""
    from .emission import clear as darken
    from .images import tidy

    if node.mesh is not None:
        if not clear.thin:
            _close(node, what)
    else:
        node.components = node.components[:3]
        if not clear.thin and own is None:
            own = _as_a_body(node, what, clear)
    if node.clear is None:
        node._was_plain = plain or (tuple(node.base("base_color")), node.base("metalness"), node.base("roughness"))
    node.color_by, node.color_scale, node.maps, node.cut, node.lines, node.shader, node.values, node.colors = None, None, (), 0.0, None, None, None, None
    tidy(node)
    darken(node)
    by_itself = not clear.thin and clear.after is None and own is not None
    node.clear, node._clear_said = ClearBody(clear.ior, own if by_itself else clear.after or 0.0, clear.thin, own=by_itself), clear
    node.base_color, node.metalness, node.roughness = srgb_to_linear(clear.tint), 0.0, clear.roughness


def _close(node, what: str) -> None:
    """Gives `node` its mesh as a closed body, and what its vertices have beside where more of them were needed. One given over time is asked at its
    first moment and stays as it is, and a liquid is closed at each."""
    if node.__dict__.get("liquid") is not None or node.__dict__.get("_of_liquid"):
        return
    body = closed(node.mesh)
    if body.open:
        in_ = f", round {body.holes} hole{'s' if body.holes != 1 else ''}" if body.holes else ""
        refuse(f"{what}: its mesh is open at {body.open} edge{'s' if body.open != 1 else ''}{in_}, so there is no inside that light could go "
               "through. Small holes are closed for you, and these are larger",
               'Close it, or say that it is one sheet that stands for a wall, a pane or a bubble: clear=P.Clear("glass", thin=True).')
    if not body.thickness:
        refuse(f"{what}: its mesh has no volume, so there is no inside that light could go through",
               'A flat pane is one sheet, clear=P.Clear("glass", thin=True), or a P.Box with a thickness.')
    if node.shape is not None:
        if body.turned:
            refuse(f"{what}: its faces look inwards at the first moment, so its inside is outside", "Turn them round, faces[:, ::-1].")
        return
    if body.source is not None:
        node.uvs, node.uvs2, node.tangents = (None if a is None else a.reshape(len(node.mesh[0]) // 3, -1)[body.source].reshape(-1)
                                              for a in (node.uvs, node.uvs2, node.tangents))
    node.mesh = body.mesh


def closed_again(node) -> None:
    """Of a clear solid whose mesh was made again, finer (`roundness.py`)."""
    if not node.clear.thin:
        _close(node, node.type_name)


def _as_a_body(node, what: str, clear: Clear) -> float | None:
    """Turns a formula's surface with its outside out where it is closed, and gives its mean thickness, both as its grid says
    them when the scene starts."""
    from . import shapes
    from .curve import _at_start

    nu, nv = node.samples
    u, v = np.repeat(np.linspace(*node.u_range, nu), nv), np.tile(np.linspace(*node.v_range, nv), nu)
    points, body = _at_start(node.components, u, v), None
    if points is not None and np.isfinite(points).all():
        # A lattice shows its back to where dp/du x dp/dv points, which is a formula's outside.
        faces = shapes.lattice(nu, nv)[:, ::-1].astype(np.uint32).reshape(-1)
        body = closed((points.reshape(-1), faces, np.zeros(0)))
    if body is not None and not body.open and body.thickness:
        if body.turned:  # its u goes the other way along
            low, high = node.u_range
            node.components = tuple(X.substitute(node.components, {0: low + high - X.param(0)}))
        return body.thickness
    if clear.after is None:
        why = "its shape follows what isn't known here" if body is None else "it isn't closed" if body.open else "it holds nothing as the scene starts"
        refuse(f"{what}: {why}, so there is no thickness of its own after which light could have the tint",
               f"Say a length, in units of the scene, clear=P.Clear({_first(clear._name)}after=2); or thin=True, where one sheet stands for a wall.")
    return None


def said_clear(node) -> Clear | None:
    """What `node` is as a clear solid, or None where it is none: as it was said, with the tint and the roughness that it has."""
    if getattr(node, "clear", None) is None:
        return None
    said, tint, rough = node._clear_said, tuple(node.base("base_color")), node.base("roughness")
    new = {}
    if any(a is not b and (is_expr(a) or is_expr(b) or a != b) for a, b in zip(tint, srgb_to_linear(said.tint), strict=True)):
        new["tint"] = encoded(tint)
    if rough is not said.roughness and (is_expr(rough) or is_expr(said.roughness) or rough != said.roughness):
        new["roughness"] = rough
    if not new:
        return said
    now = Clear(said, **new)
    return next((c for c in map(Clear, KINDS) if _alike(c, now)), now)


def _alike(one: Clear, other: Clear) -> bool:
    if isinstance(other.tint, LiveColor) or is_expr(other.roughness):
        return False
    return (one.ior, one.after, one.thin) == (other.ior, other.after, other.thin) and math.isclose(one.roughness, other.roughness) and all(
        math.isclose(a, b, abs_tol=1e-9) for a, b in zip(one.tint, other.tint, strict=True))


def make_plain(node, what: str) -> None:
    """Takes `clear` off `node`: it has the colour, the metalness and the roughness that it had before."""
    if node.clear is None:
        return
    color, metalness, roughness = node._was_plain
    node.clear = node._clear_said = node._was_plain = None
    node.metalness, node.roughness = metalness, roughness
    if color == "height":
        from .coloring import surface_color

        surface_color(node, what, color=None, default="height", color_by=None, palette=None, color_range=None)
    else:
        node.base_color = color


def toward(real, value) -> dict:
    """What an animation of `real`, a surface, to `clear=value` changes: its tint and its roughness."""
    from palladion.mobject.at_line import FilmHolds

    now = real.node._clear_said if real.node.clear is not None else None
    to = None if value is None else clear_of(value)
    if now is None and to is None:
        return {}
    if now is None or to is None:
        raise FilmHolds(f"`.animate` makes {real!r} {'clear' if now is None else 'matte'}, and a solid doesn't go from one to the other: lay one "
                        "over the other, a second solid with the other look in the same place, `P.FadeTransform(it, other)`")
    for name, of in (("ior", "its index"), ("after", "the length after= says"), ("thin", "whether it is thin")):
        if getattr(now, name) != getattr(to, name):
            raise FilmHolds(f"`.animate` changes the {name} of {real!r}: {of} doesn't animate yet, and holds for the whole film. Its tint, its "
                            f"roughness and its opacity do: from {now!r}, `clear=P.Clear(it.clear, tint=...)`")
    rough = fold(to.roughness)
    return {"base_color": tuple(map(fold, srgb_to_linear(to.tint))), "roughness": (rough,)}


# ------------------------------------------------------------------------------------- on what holds several surfaces

def _parts(handle) -> list:
    """Those of a collection's or an owner's members that are solids, or hold some."""
    from .coloring import SurfaceHandle

    return [m for m in handle._submobjects if isinstance(getattr(type(m), "clear", None), property) and (isinstance(m, SurfaceHandle) or _parts(m))]


def holds_solids(handle) -> bool:
    return bool(_parts(handle))


def clear_of_parts(handle) -> Clear | None:
    """The one `clear` that all the solids of `handle` have, or None."""
    said = [m.clear for m in _parts(handle)]
    return said[0] if said and all(c == said[0] for c in said) else None


def set_clear_of_parts(handle, value) -> None:
    parts = _parts(handle)
    if not parts:
        raise TypeError(f"{handle!r} holds no solid that could be clear")
    value = None if value is None else clear_of(value)
    for m in parts:
        m.clear = value


class ClearParts:
    """`clear` of an object that is made of several solids."""

    @property
    def clear(self) -> Clear | None:
        """What its solids are as clear ones (`P.Clear`), or None. Set, it is said of all of them."""
        return clear_of_parts(self)

    @clear.setter
    def clear(self, value) -> None:
        set_clear_of_parts(self, value)
