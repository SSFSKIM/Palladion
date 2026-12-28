"""Light of its own: `emission=`, a colour or an `ImagePaint`, times `emission_strength=`, and `unlit=True` (C5).

The package has the product, three numbers (`Surface.emission`). An author changes the two apart, one play the colour while
another changes the strength, so from when something animates them or follows a value they are three values below the surface
(`LightPart`), and what the package has is their product, an expression. While both are numbers, or go by the row of a copy, the
node holds the product itself and beside it, for Python, what it is the product of."""

from __future__ import annotations

import math
import numbers

from palladion import expr as X
from palladion.core import Lines, Strands, Tracker
from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import stepping
from palladion.mobject.values import fold, is_expr
from palladion.paint.images import ImagePaint
from palladion.paint.node import LightPart, lights
from palladion.theme.colors import exact_srgb
from palladion.theme.light_colors import light_of

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
stepping.register(globals())

WORDS = "emission", "emission_strength", "unlit"
SMEAR = 3.0  # how far motion smears a drawn line at most, in its own widths, so that it stays readable; light goes as far as it goes
_SHOWN = Tracker.DOMAINS["display"]
_DARK, _ALL = (0.0, 0.0, 0.0), (1.0, 1.0, 1.0)
_ONLY_LIGHT = "A thing that is only light, with no lamp on it: color=P.BLACK, metalness=1 and its emission=, without unlit."


def _refuse(message: str, fix: str):
    raise DiagnosticError("EMISSION_INVALID", message, *call_site(), fix=fix)


def _same(some, others) -> bool:
    return all(a is b or not is_expr(a) and not is_expr(b) and a == b for a, b in zip(some, others, strict=True))


def own(node) -> tuple:
    """The light of `node` as it is without what a glow adds to it (`with_glow`)."""
    now, glowing = node.base("emission"), node.__dict__.get("_glowing")
    return glowing[0] if glowing is not None and _same(glowing[1], now) else now


def with_glow(node, light) -> None:
    """Has `node` shine as `light`, its own (`own`) and what its glow adds."""
    before = own(node)
    node.emission = tuple(light)
    node._glowing = before, node.base("emission")


def light(node) -> tuple:
    """`((red, green, blue), strength)`, linear, as `node` was given them."""
    if held := lights(node):
        (r, g), (b, _), (s, _) = (t.base("value") for t in held)
        return (r, g, b), s
    kept, now = node.__dict__.get("_light"), own(node)
    if kept is not None and _same(kept[2], now):
        return kept[:2]
    top = 1.0 if any(map(is_expr, now)) else max(1.0, *now)
    return tuple(v / top for v in now), top


def shines(color) -> bool:
    return any(is_expr(v) or v != 0 for v in color)


def _of_a_row(*values) -> bool:
    return any(x.op == X.Op.Column for v in values if is_expr(v) for x in X.leaves(v))


def apart(node, what: str) -> list:
    """`lights`, made where there are none yet: each may be animated and read by itself from here on."""
    if held := lights(node):
        return held
    color, strength = light(node)
    if _of_a_row(*color, strength):
        _refuse(f"{what}: its light goes by the row of each copy, and an animation would give all of them one",
                "Put the change into the column: a power that grows, say `emission_strength=r.power * grown.value`, with "
                "`grown = P.ValueTracker(0)` to animate.")
    held = [LightPart(type_name="Light") for _ in range(3)]
    node.add(*held)
    put(node, color, strength)
    renew(node)
    return held


def renew(node) -> None:
    """Has `node`, which may be a copy, shine by its own three values, or as it did before a glow added to it."""
    if "_glowing" in node.__dict__:
        node.emission = own(node)
        del node._glowing
    if held := lights(node):
        r, g, b, s = held[0].read("value", 0), held[0].read("value", 1), held[1].read("value"), held[2].read("value")
        node.emission = r * s, g * s, b * s


def like(node, other) -> None:
    """Gives `node`, a copy of `other` made before the three values of its light were, its own."""
    if lights(other):
        apart(node, node.type_name)


def put(node, color, strength) -> None:
    held = lights(node)
    if not held and any(is_expr(v) for v in (*color, strength)) and not _of_a_row(*color, strength):
        held = apart(node, node.type_name)
    if held:
        held[0].value, held[1].value, held[2].value = tuple(color[:2]), (color[2], 0.0), (strength, 0.0)
        return
    node.emission = product = tuple(fold(c * strength) for c in color)
    node._light = tuple(color), strength, product


def _image(node):
    on = next((m.paint.node for m in getattr(node, "maps", ()) if m.kind == "emission"), None)
    if on is None:
        return None
    if "_from" not in on.__dict__ and "_as_paint" not in on.__dict__:  # a model's
        on._as_paint = ImagePaint(on.pixels, pixelated=on.pixelated)
    return on.__dict__.get("_from") or on._as_paint


def _strength(value, what: str):
    v = fold(value)
    if is_expr(v):
        return v
    if isinstance(v, bool) or not isinstance(v, numbers.Real) or not math.isfinite(v) or v < 0:
        _refuse(f"{what}(emission_strength={value!r}): how much light it gives, a number from 0 up, or one that follows a value",
                "1 is as bright as white paper in full light; 4 is a lamp seen in a lit room.")
    return float(v)


def _linear(value) -> tuple:
    return _DARK if value is None else tuple(map(fold, light_of(value)))


def _dark(what: str, strength):
    _refuse(f"{what}(emission_strength={strength if is_expr(strength) else format(strength, 'g')}): it gives no light, so there "
            "is nothing to be stronger", "Say the colour of its light too: emission=P.YELLOW, or an image.")


def _drawn_by_a_shader(node, what: str, said) -> None:
    from .materials import refuse_beside

    if node.shader.matter and not said.get("unlit") and not isinstance(said.get("emission"), ImagePaint):
        return  # what a Matter leaves unsaid is as its body states it
    refuse_beside(what, next(iter(said)), node.shader)


def _both(what: str):
    _refuse(f"{what}(unlit=True, emission=...): what is unlit is seen in its color=, as it is written, and takes no light and gives "
            "none", f"Leave one of the two out; emission=None takes away the light it has. {_ONLY_LIGHT}")


def refuse_colour_beside(h) -> None:
    _refuse(f"{h!r}: a colour beside its emission=. It is a line of light, and the lamps, for which the colour would be, don't light "
            "lines yet", "Its own light is emission=, which .set(...) and .animate.set(...) change too. A thing that is lit and shines is "
            "a round tube: thickness= in place of stroke_width=.")


def clear(node) -> None:
    """Leaves `node` with no light of its own, for one that a shader draws."""
    if shines(light(node)[0]):
        put(node, _DARK, 1.0)
    node.domain = Tracker.DOMAINS["inherit"]


def give(node, what: str, closes=(False, False), **said) -> None:
    """Gives `node` what is `said` of `WORDS`; the rest stays as it is."""
    from .images import lay, tidy

    if isinstance(node, Strands):
        if said.get("emission") is not None or said.get("unlit"):
            _refuse(f"{what}({next(w for w in ('emission', 'unlit') if said.get(w))}=...): strands have no light of their own, and are seen "
                    "by the scene's", "Give the scene a lamp, or a brighter color=.")
        return
    if isinstance(node, Lines):
        _give_a_line(node, what, **said)
        return
    if node.clear is not None:
        from .clear import refuse_beside

        refuse_beside(what, next(iter(said)), node._clear_said)
    if node.shader is not None:
        _drawn_by_a_shader(node, what, said)
    if _ends_a_line(node):
        if "emission" in said:
            said["unlit"] = said["emission"] is None
            _drawn_or_light(node, said["unlit"])
        elif not said.get("unlit", True):
            _refuse_lamps(what)
    color, strength = light(node) if hasattr(type(node), "emission") else (_DARK, 1.0)
    image = kept = _image(node)
    unlit = bool(said.get("unlit", node.domain == _SHOWN))
    if "emission" in said:
        value = said["emission"]
        image = value if isinstance(value, ImagePaint) else None
        if image is None:
            color = _linear(value)
        elif image is not kept:
            color = _ALL
    if "emission_strength" in said:
        strength = _strength(said["emission_strength"], what)
        if not shines(color) and strength != 1 and "emission" not in said:
            _dark(what, strength)
    if unlit and shines(color):
        _both(what)
    if image is not kept:
        if image is not None:
            lay(node, what, image, "emission", closes=closes)
        else:
            node.maps = tuple(m for m in node.maps if m.kind != "emission")
        tidy(node)
    if "unlit" in said:
        node.domain = _SHOWN if unlit else Tracker.DOMAINS["inherit"]
    if said.keys() & {"emission", "emission_strength"}:
        put(node, color, strength)


def smear(node, shines_itself: bool) -> float:
    """How far motion smears a line at most, in its own widths (`Lines.most_smear`): as its author said (`smears=`), or else a light
    as far as it goes."""
    said = vars(node).get("smears")
    return 0.0 if (shines_itself if said is None else said) else SMEAR


def _ends_a_line(node) -> bool:
    return getattr(node, "ends_a_line", False)


def _drawn_or_light(node, drawn: bool) -> None:
    """A line and its tip are a drawing in their colour, which they keep (`drawn_in`), or nothing but light."""
    colour, *black = (("stroke_color", _DARK),) if isinstance(node, Lines) else (("base_color", _DARK), ("metalness", 1.0))
    if drawn and "drawn_in" in vars(node):
        for (prop, _), value in zip((colour, *black), vars(node).pop("drawn_in"), strict=True):
            setattr(node, prop, value)
    elif not drawn and "drawn_in" not in vars(node):
        node.drawn_in = tuple(node.base(prop) for prop, _ in (colour, *black))
        for prop, value in (colour, *black):
            setattr(node, prop, value)


def _refuse_lamps(what: str):
    _refuse(f"{what}(unlit=False): it is drawn as a line, and no lamp shines on one", "Give it thickness=, the radius of a round "
            "tube, in place of stroke_width=, or a light of its own, emission=.")


def _give_a_line(node, what: str, **said) -> None:
    """A line is light where it has an `emission`, and else a drawing."""
    (color, strength), shines_itself = light(node), node.domain != _SHOWN
    if "emission" in said:
        if isinstance(said["emission"], ImagePaint):
            _refuse(f"{what}(emission=<an image>): a line has no places across it for an image", "Give one colour, or a round tube the "
                    "image: thickness= in place of stroke_width=.")
        color, shines_itself = _linear(said["emission"]), said["emission"] is not None
    if "emission_strength" in said:
        strength = _strength(said["emission_strength"], what)
        if not shines_itself and strength != 1:
            _dark(what, strength)
    if shines_itself and said.get("unlit"):
        _both(what)
    if not shines_itself and not said.get("unlit", True):
        _refuse_lamps(what)
    _drawn_or_light(node, not shines_itself)
    node.domain, node.most_smear = Tracker.DOMAINS["inherit"] if shines_itself else _SHOWN, smear(node, shines_itself)
    put(node, color, strength if shines_itself else 1.0)


# -- the words on objects ---------------------------------------------------------------------------------------------------
def _gives(h) -> bool:
    """Whether what `h` draws may have a light of its own; what is light itself, a `P.Halo`, has none beside."""
    return hasattr(type(h.node), "emission")


def _of_a_line(h) -> bool:
    """Whether what `h` draws is a line in space or its tip, on which no lamp shines."""
    return h._is_line() or _ends_a_line(h.node)


def surfaces(h) -> list:
    """What of `h` stands in the light: itself, or the surfaces it holds."""
    if h._material() or h.node is not None and _gives(h):
        return [h]
    return [s for m in h.submobjects for s in surfaces(m)]


def _flat(h):
    """The first thing in `h` that is drawn flat."""
    if h._paints():
        return h
    return None if h._has_own_points() else next((f for m in h.submobjects if (f := _flat(m)) is not None), None)


def _own(h, said: dict) -> list:
    """What of `h`, an object or a view of one, takes what is `said`."""
    named, own, flat = " and ".join(f"{w}=" for w in said), surfaces(h), _flat(h)
    if flat is not None and said.keys() - {"unlit"}:
        _refuse(f"{named} on {getattr(flat, '_real', flat)!r}, which is drawn flat and in its own colours", "How bright a drawing "
                "is says brightness=, or .set_brightness(...); emission= is for what stands in the light: P.Sphere, P.Mesh, P.Model.")
    if not own:
        _refuse(f"{named} on {getattr(h, '_real', h)!r}, which holds nothing that stands in the light", "It is for a P.Sphere, a "
                "P.Mesh, a P.Model and what else is a solid or a surface, or a group of them.")
    if said.keys() - {"unlit"}:
        if not any(map(_gives, own)):
            _refuse(f"{named} on {getattr(own[0], '_real', own[0])!r}, which is light in the air itself", "Its color= is the colour of that "
                    "light, and strength= says how much there is.")
        own = [s for s in own if _gives(s)]
    return own if said.keys() - {"unlit"} else [s for s in own if not _of_a_line(s)] or own


def say(h, said: dict) -> None:
    """`h.set(emission=..., emission_strength=..., unlit=...)`."""
    from palladion.mobject.handle import _guard_edit

    own = _own(h, said)
    for s in own:
        if _IN_CALL and (call := stepping.CALL.get()) is not None:
            call.refuse_edit(s, " and ".join(f"its {w}" for w in said), "Have its light follow a value, `emission_strength=t.value` "
                             "with `t = P.ValueTracker(1)`, and change that.")
        _guard_edit(s)
    if "emission" not in said and "emission_strength" in said:  # of a group: of those in it that shine
        own = [s for s in own if shines(light(s.node)[0])] or own
    for s in own:
        give(s.node, type(s).__name__, getattr(s, "_closes", (False, False)), **said)


def record(view, said: dict) -> None:
    """What `.animate` has the light end at."""
    from palladion.mobject.at_line import FilmHolds

    own = _own(view, said)
    if "unlit" in said:
        raise FilmHolds(f"{own[0]._real!r}: whether it is unlit holds for the whole film: say unlit= where it is made, or show a "
                        "copy that says otherwise in its place")
    strength = _strength(said["emission_strength"], ".animate.set") if "emission_strength" in said else None
    if "emission" not in said:
        own = [v for v in own if lights(v._real.node) or shines(light(v._real.node)[0])]
        if not own:
            _dark(".animate.set", strength)
    for v in own:
        real, ends = v._real, v.__dict__.setdefault("_cast_ends", {})
        what = type(real).__name__
        if getattr(real.node, "shader", None) is not None:
            _drawn_by_a_shader(real.node, what, said)
        if real.node.domain == _SHOWN and said.get("emission") is not None and real._is_line():
            _refuse(f".animate.set(emission=...) of {real!r}, a drawing, which becomes no light while the scene plays",
                    "Make it with a light of its own, emission=P.BLACK, or cross-fade to a copy that has one.")
        if real.node.domain == _SHOWN and said.get("emission") is not None:
            _both(what)
        if "emission" in said and said["emission"] is None and _of_a_line(real) and real.node.domain != _SHOWN:
            raise FilmHolds(f"{real!r}: whether it is light or a drawing holds for the whole film, so a line of light doesn't lose "
                            "its light while the scene plays. Take it away, P.FadeOut(line), or bring on a drawing in its place, "
                            "P.FadeIn(line.copy().set(emission=None, color=...))")
        if "emission" in said and said["emission"] is not None and (
                isinstance(said["emission"], ImagePaint) or _image(real.node) is not None):
            raise NotImplementedError(f"`.animate` sets the emission of {real!r}: from a colour to a colour, not from or to an image "
                                      "yet. Give it the image before the timeline, `it.set(emission=...)`; its strength changes")
        held = apart(real.node, what)
        targets = []
        if "emission" in said:
            r, g, b = _linear(said["emission"])
            targets += [(held[0], (r, g)), (held[1], (b, 0.0))]
        if strength is not None:
            targets.append((held[2], (strength, 0.0)))
        for part, value in targets:
            ends[id(part), "value"] = part, "value", value


def recorded(view) -> tuple:
    """`light` of a view of a surface: what its chain has said, else what the engine has, at each moment or as the chain
    starts."""
    node, ends = view._real.node, view.__dict__.get("_cast_ends", {})
    color, strength = light(node)
    if _of_a_row(*color, strength):
        return color, strength
    (r, g), (b, _), (k, _) = ((ends[id(t), "value"][2] if (id(t), "value") in ends else
                              tuple(t.read("value", i, captured=view._vs.captured) for i in range(2)))
                             for t in apart(node, type(view._real).__name__))
    return (r, g, b), k


def _common(h, name: str, values: list):
    first = values[0]
    if any(v is not first and (is_expr(v) or is_expr(first) or v != first) for v in values[1:]):
        raise ValueError(f"{getattr(h, '_real', h)!r}.{name}: what it holds is not all alike: read it of one of them")
    return first


def emission(h):
    from palladion.mobject.handle import is_view

    found = []
    for s in filter(_gives, surfaces(h)):
        color = s._get_light()[0]
        found.append(None if not shines(color) else _image((s._real if is_view(s) else s).node) or exact_srgb(color))
    return _common(h, "emission", found) if found else None


def emission_strength(h):
    own = [*filter(_gives, surfaces(h))]
    bright = [s for s in own if len(own) == 1 or shines(s._get_light()[0])]
    return _common(h, "emission_strength", [s._get_light()[1] for s in bright]) if bright else 1.0


def unlit(h) -> bool:
    own = surfaces(h)
    return _common(h, "unlit", [(getattr(s, "_real", s)).node.domain == _SHOWN for s in own]) if own else False


def finish(h, name: str, *value):
    """The roughness or the metalness of what `h` holds; with a value, sets it."""
    own = [s for s in surfaces(h) if not _of_a_line(s)]
    if not value:
        if not own:
            raise AttributeError(f"{h!r} has no {name}: it holds nothing that stands in the light")
        return _common(h, name, [getattr(s, name) for s in own])
    if not own:
        _refuse(f"{name}= on {getattr(h, '_real', h)!r}, which holds nothing that stands in the light", "It is for a P.Sphere, a "
                "P.Mesh, a P.Model and what else is a solid or a surface, or a group of them.")
    for s in own:
        setattr(s, name, *value)
