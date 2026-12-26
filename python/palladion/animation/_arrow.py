"""An arrow edited by its own `scale` in a Manim animation (C3 V5; V4's
`Arrow._scale_parts`): `GrowFromCenter`, `GrowFromEdge` (and `GrowFromPoint` from a
point given as numbers) and `Indicate` of an `Arrow`.

Manim's `Arrow.scale` scales the line and keeps the tips at their size, putting them back
at the line's ends; the line's stroke is set from its length (`initial_stroke_width`, at
most the ratio times the length). Each of these animations is a point-wise interpolation
between the arrow as it stands when the animation starts and a copy of it edited by
that `scale` (a grower's start is then moved to its point). V4 gives, for each part (the
line, the tip, the start tip) of the arrow as authored, the map of the screen's plane
`z -> a z + c` (complex) that takes it to the copy's part. The point-wise blend of two
similarity images of one part is, at every instant, one similarity `S = (1 - w) + w M`,
`w` the weight of the copy's end. Each part's node is written directly: its translation,
its angle turned by `atan2(Im A, Re A)` about OUT (`A` the blend's turn and scale; at
`A = 0`, a grower's line at its start or a tip a half turn from its start at the middle,
`atan2(0, 0) = 0`, at scale 0, every point at Manim's point), its scale in the plane
times `|A|`, and the line's stroke blended to the copy's.

**The arrow as it stands when the animation starts** may be the authored one moved by
animations before (`.animate.shift`, `.rotate`, a group's scale): every part by one
similarity `D` of the plane. A part's node `N` (read captured at the start) draws its
geometry `g`, which the authored arrow holds at `G g` (`G`, fitted from the part's points
and its node's own, holds an owner's place too); `D = F N G^-1`, `F` the frame the node is
drawn in (`_direct.Frame`).

- `Indicate`'s copy, `scale(k)` about the line's centre, commutes with any similarity
  (every step of Manim's `scale` is built from the arrow's own points and tips), so its
  map at the start is `D S D^-1`, and the node goes to `N G^-1 S G`: no frame term.
- A grower's copy, `scale(0)`, does not commute with a turn: the line is then a point,
  whose angle Manim reads as 0, so the tip of the copy points at angle π whatever the
  arrow's turn; and its point is the arrow's box's (its centre, a critical point), read
  captured at the start. So the start's map from the arrow at the start is
  `z -> a e^{-iθ} (z - D(0)) + P + |d| (c0 - b0)` (`d = e^{iθ} |d|` the linear part of
  `D`, `P` the point, `c0`, `b0` the unmoved copy's map's move and its box's centre), and
  the node goes to `F^-1 S F N`.

What cannot be known when the scene is written is refused, by name: the arrow's pose,
its line's stroke or its geometry changed while the animation plays (another animation
of the same arrow, or of an owner it is drawn inside), its geometry changed before it
(the maps are the authored geometry's), a pose that follows an expression, parts left in
different poses (no one `D`), a scale or turn left that is not known as numbers or not a
turn about OUT and an even scale in the plane, and drawn members the maps do not reach.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from palladion import expr as X
from palladion.core import PLACING
from palladion.expr import Expr
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.style import STROKE_WIDTH_UNIT
from palladion.mobject.values import fold, is_expr
from palladion.timeline.animation import Change

from . import _direct as D

_IDENTITY_ROTATION = (0.0, 0.0, 0.0, 1.0)
_TOL = 1e-9


@dataclass(frozen=True)
class Part:
    """A part's node, its index among the arrow's family (Manim's lag order), the frame it
    is drawn in, its map to the copy's part (`a`, and `c`: for a grower the unmoved copy's
    move less that copy's box centre, `c0 - b0`), the authored place of its geometry
    (`gamma`, `tau`: `G z = gamma z + tau`), and, for the line, how the copy's stroke is
    set from its length (the initial width, and the ratio times the authored copy's
    length); None for a tip, whose stroke Manim's `scale` leaves."""

    node: object
    index: int
    count: int
    frame: D.Frame
    a: complex
    c: complex
    gamma: complex
    tau: complex
    stroke: tuple | None


def _head(anim, arrow) -> str:
    what = type(anim).__name__
    where = f" at {anim.site[0]}:{anim.site[1]}" if getattr(anim, "site", None) is not None else ""
    return f"{what}{where} of {arrow!r}: Manim's {what} blends the arrow as it stands when it starts with a copy " \
           f"edited by its own `scale` (the line scaled, the tips kept at their size)"


def _name(node) -> str:
    return f"{node.type_name} {node.key or ''}".rstrip()


def _mapped(arrow) -> list:
    """The parts V4 maps: the line, its tip, its start tip."""
    return [arrow, *([arrow.tip] if arrow.has_tip() else []), *([arrow.start_tip] if arrow.has_start_tip() else [])]


def _following(anim, arrow, node, prop: str):
    return NotImplementedError(
        f"{_head(anim, arrow)}, and the {prop} of its {_name(node)} follows an expression, so the arrow it starts "
        "from is not known when the scene is written. Give the arrow's place as numbers"
        + ("" if type(anim).__name__ == "Indicate" else ", or write `GrowArrow(arrow)`, which grows an arrow that "
           "follows a value from its start"))


def refuse_unknown(anim, arrow, factor) -> None:
    """At the hand-over, before the copy is made: refuses what no map here draws, by
    name. A pose of a drawn member that follows an expression (the arrow then is not
    known when the scene is written); a drawn member the parts' maps do not reach (Manim
    moves it with the family); a double arrow scaled by 0, whose second tip Manim puts
    by a rounding that differs between machines."""
    head = _head(anim, arrow)
    for m in arrow.family_members_with_points():
        for prop in PLACING:
            v = m.node.base(prop)
            if any(is_expr(fold(x)) for x in (tuple(v) if isinstance(v, tuple) else (v,))):
                raise _following(anim, arrow, m.node, prop)
    mapped = {id(m) for m in _mapped(arrow)}
    others = [m for m in arrow.family_members_with_points() if id(m) not in mapped]
    if others:
        raise NotImplementedError(
            f"{head}, and it holds {', '.join(repr(m) for m in others)} beside its line and tips: Manim moves "
            "them with the family, and the arrow's own `scale` maps only its line and tips here. Animate them apart "
            "(a VGroup of the arrow and them scales its family's points)")
    k = fold(factor)
    if not is_expr(k) and float(k) == 0 and arrow.has_tip() and arrow.has_start_tip():
        what = type(anim).__name__
        end = "starts from" if what != "Indicate" else "goes to"
        site = getattr(anim, "site", None)
        file, line = site if site is not None and site[1] > 0 else X.call_site()
        raise DoubleArrowAtZero(
            "MANIM_FORM_UNSUPPORTED",
            f"{what} of {arrow!r}: Manim's {what} {end} a copy of the double arrow scaled by 0, where its second "
            "tip finds the length of the point its line became 0 or a rounding of its numbers, and on a rounding "
            "pulls the line out to that tip's base: which of the two Manim draws differs between machines. "
            + (f"Write `GrowArrow(arrow)` in place of `{what}(arrow, ...)` (it grows the arrow from its start, "
               "scaling the tips with the line), or `FadeIn(arrow)`" if end == "starts from"
               else "Indicate it by a factor other than 0, as Manim's default: `Indicate(arrow)`"), file, line)


class DoubleArrowAtZero(DiagnosticError, NotImplementedError):
    """A double arrow scaled by 0 at an animation's end (MANIM_FORM_UNSUPPORTED)."""


def _placed_by(part, frame) -> tuple[complex, complex]:
    """`G z = gamma z + tau`: where the authored arrow holds the part's node geometry (its
    points over the node's own), a similarity of the plane; the node's base where the
    points vary (at the scene's root only)."""
    head = None
    pts, own = part.points, part._local_points(False)
    if not _varies(pts) and not _varies(own):
        P, g = np.asarray(pts, dtype=float).reshape(-1, 3), np.asarray(own, dtype=float).reshape(-1, 3)
        far = int(np.argmax(np.abs(g - g[0]).sum(axis=1)))
        dg = complex(*g[far, :2]) - complex(*g[0, :2])
        if abs(dg) > 0:
            gamma = (complex(*P[far, :2]) - complex(*P[0, :2])) / dg
            tau = complex(*P[0, :2]) - gamma * complex(*g[0, :2])
            mapped = gamma * (g[:, 0] + 1j * g[:, 1]) + tau
            size = max(1.0, float(np.ptp(P[:, :2], axis=0).max()))
            if float(np.abs(mapped - (P[:, 0] + 1j * P[:, 1])).max()) <= _TOL * size:
                return gamma, tau
        head = "its points are no turn, scale and move of its node's own in the screen's plane"
    if head is None:
        node = part.node
        s, angle, t = float(fold(node.base("scale")[0])), float(fold(node.base("angle"))), node.base("translation")
        if frame is D.ROOT:
            return complex(s * math.cos(angle), s * math.sin(angle)), complex(float(fold(t[0])), float(fold(t[1])))
        head = "its ends vary and it is drawn inside an owner's node"
    raise NotImplementedError(f"{part!r}: {head}, so its parts' maps have no place here")


def _varies(v) -> bool:
    from palladion.geometry.line import varies

    return bool(varies(v))


def parts(anim, arrow, copy, factor, *, moved: complex | None = None) -> list[Part]:
    """Each part of `arrow` with its map to `copy`'s (`Arrow._scale_parts`), at the
    hand-over. `moved`: for a grower, the unmoved copy's box centre, taken from each map's
    move (the point it is moved to is read when the animation starts)."""
    head = _head(anim, arrow)
    what = type(anim).__name__
    framed = {id(n): f for n, _, _, f in D.placed(arrow, what, None, turns=True)}
    family = arrow.get_family()
    # The ratio times the length `scale` sets the copy's stroke from: the copy's stroke
    # with no initial width to cap it (a probe edited by the same `scale`).
    probe = arrow.copy()
    probe.initial_stroke_width = math.inf
    per_length = fold(probe._scaled_copy(factor).get_stroke_width())
    initial = float(arrow.initial_stroke_width)
    out = []
    for part, other, a, c in arrow._scale_parts(copy):
        if a is None:
            raise NotImplementedError(
                f"{head}, and that copy's {type(part).__name__} is no turn, scale and move of the arrow's (a line "
                "that bends as it grows, a point made a segment): Manim blends it point by point, and no form here "
                "blends a part's points yet. Scale it by another factor, or fade the arrow in")
        frame = framed.get(id(part.node))
        if frame is None:
            raise NotImplementedError(f"{head}, and its {type(part).__name__} is drawn inside another node of the "
                                      "arrow: each part moves by its own map here")
        if not is_expr(fold(c[2])) and abs(float(fold(c[2]))) > _TOL:
            raise NotImplementedError(f"{head}, and the copy is moved off the arrow's plane (by {c[2]} along OUT): "
                                      "the parts' maps here are in that plane. Grow it from a point in its plane")
        gamma, tau = _placed_by(part, frame)
        stroke = None
        if part is arrow:
            stroke = (initial, per_length)
            if not is_expr(per_length) and not _varies(copy.get_stroke_width()):
                want = float(copy.get_stroke_width())
                assert abs(min(initial, float(per_length)) - want) <= _TOL * max(1.0, want), (initial, per_length)
        a_c = complex(a[0], a[1]) if not any(isinstance(x, Expr) for x in a) else tuple(a)
        c_c = (c[0], c[1])
        if moved is not None:
            c_c = (c[0] - moved.real, c[1] - moved.imag)
        index = next(i for i, m in enumerate(family) if m is part)
        out.append(Part(part.node, index, len(family), frame, a_c, c_c, gamma, tau, stroke))
    return out


def _re_im(z):
    return (z[0], z[1]) if isinstance(z, tuple) else (z.real, z.imag)


def _identity(part: Part) -> bool:
    """Whether the part's map to the copy is the identity (as numbers): Manim's `scale(1)`
    moves no point of it. It may move some: it pops the tips and puts them back, which
    pulls the line's end to a tip's base where the tip is not where `add_tip` puts it."""
    (a_re, a_im), (c_re, c_im) = _re_im(part.a), part.c
    values = (a_re - 1, a_im, c_re, c_im)
    return not any(isinstance(v, Expr) for v in values) and max(abs(float(v)) for v in values) <= _TOL


def _zero(w) -> bool:
    return not isinstance(w, Expr) and float(w) == 0.0


@dataclass(frozen=True)
class Shaft:
    """The arrow's line with its tips popped, as authored (what Manim's `scale` scales,
    about its box's centre): the points that bound it (its anchors) as complex numbers,
    and that centre. A straight
    shaft's box centre is its midpoint, which every similarity keeps; a curved one's is
    not (`posed_centre`)."""

    points: tuple
    centre: complex
    straight: bool


def shaft(arrow) -> Shaft | None:
    """The authored shaft (`Shaft`), or None where its points vary."""
    popped = arrow.copy()
    popped.pop_tips()
    if _varies(popped.points):
        return None
    # Manim bounds a path by its anchors (`get_points_defining_boundary`), not its handles.
    pts = np.asarray(popped.get_points_defining_boundary(), dtype=float).reshape(-1, 3)
    z = pts[:, 0] + 1j * pts[:, 1]
    centre = complex(*np.asarray(popped.get_center(), dtype=float)[:2])
    chord = z[-1] - z[0]
    straight = abs(chord) > 0 and float(np.abs(((z - z[0]) * np.conj(chord)).imag).max()) <= _TOL * abs(chord) ** 2
    return Shaft(tuple(complex(v) for v in z), centre, straight)


def _posed_centre(sh: Shaft, d_re, d_im) -> tuple:
    """The centre of the box of `d` times the shaft's points (no move): where Manim's
    `scale` of the arrow as it stands, a similarity `D` of the authored one, scales
    about, less `D(0)`."""
    if sh.straight:
        c = sh.centre
        return d_re * c.real - d_im * c.imag, d_re * c.imag + d_im * c.real
    xs = [d_re * q.real - d_im * q.imag for q in sh.points]
    ys = [d_re * q.imag + d_im * q.real for q in sh.points]
    return (_mid(xs), _mid(ys))


def _mid(vs) -> object:
    lo = hi = vs[0]
    for v in vs[1:]:
        lo, hi = X.minimum(lo, v), X.maximum(hi, v)
    return (lo + hi) / 2


def changes(anim, made: list[Part], weight, *, point=None, depth=0.0, sh: Shaft | None = None,
            factor=None) -> list[Change]:
    """The changes of each part's node at progress `p`: `weight(p, index, count)` is the
    weight of the copy's end in Manim's blend (1 - progress where the copy is the start,
    the progress where it is the target). Where the weight is a known 0 (a blend at the
    arrow's own end) each value is the node's own.

    - A grower: `point`, read when it starts, which its start is moved to, and `depth`, the
      move along OUT that takes the arrow's box centre there.
    - Indicate (`factor`, `sh` the authored shaft): its copy is `scale(factor)` about the
      centre of the shaft's box as the arrow stands then. By 0, the copy is a grower's
      start without the move (its point that centre); by 1, it moves nothing, and only
      the line's stroke goes to the width Manim's `scale` sets."""
    k = None if factor is None else fold(factor)
    known = k is not None and not is_expr(k)
    zero, one = known and float(k) == 0, known and float(k) == 1
    absolute = point is not None or zero
    out = []
    for part in made:
        node, frame = part.node, part.frame
        a_re, a_im = _re_im(part.a)
        c_re, c_im = part.c
        tau, ginv = part.tau, 1.0 / part.gamma

        def start(node=node):
            """The node's turn and scale in the plane at the start, `n = s e^{iθ}` (captured)."""
            s, th = node.read("scale", 0, captured=True), node.read("angle", 0, captured=True)
            return s * X.cos(th), s * X.sin(th)

        def linear(start=start, frame=frame, ginv=ginv):
            """`d = f n / gamma`, the linear part of `D`, and `f`, the frame's."""
            n_re, n_im = start()
            f_re, f_im = (1.0, 0.0) if frame.W is None else (frame.W[0][0], frame.W[0][1])  # W's first column
            fn_re, fn_im = f_re * n_re - f_im * n_im, f_re * n_im + f_im * n_re
            return (fn_re * ginv.real - fn_im * ginv.imag, fn_re * ginv.imag + fn_im * ginv.real), (f_re, f_im)

        def origin(cur, start=start, frame=frame, ginv=ginv, tau=tau):
            """`D(0) = F(N(G^-1 0)) = f (n (-tau / gamma) + T) + t_F`, and `t_F`."""
            (_, _), (f_re, f_im) = linear()
            t = [0.0, 0.0, 0.0] if frame.W is None else frame._t()
            n_re, n_im = start()
            m_re = -(tau.real * ginv.real - tau.imag * ginv.imag)
            m_im = -(tau.real * ginv.imag + tau.imag * ginv.real)
            y_re, y_im = n_re * m_re - n_im * m_im + cur[0], n_re * m_im + n_im * m_re + cur[1]
            return (f_re * y_re - f_im * y_im + t[0], f_re * y_im + f_im * y_re + t[1]), t

        if not absolute:
            def blend(p, part=part, a_re=a_re, a_im=a_im):
                """`(w, A)`: the copy's weight and the blend's turn and scale."""
                w = weight(p, part.index, part.count)
                return w, (1 + w * (a_re - 1), w * a_im)

            def moved(p, cur, blend=blend, start=start, linear=linear, c_re=c_re, c_im=c_im, ginv=ginv, tau=tau):
                """`T + (n / gamma)(w c + (A - 1) tau) + w v / f`: `N G^-1 S G` on the node,
                then the move `v = (1 - k)(p_X - D(p_A))` by which scaling about the posed
                shaft's box centre differs from scaling about the authored one's image."""
                w, (re, im) = blend(p)
                vx = w * c_re + (re - 1) * tau.real - im * tau.imag
                vy = w * c_im + im * tau.real + (re - 1) * tau.imag
                n_re, n_im = start()
                q_re, q_im = n_re * ginv.real - n_im * ginv.imag, n_re * ginv.imag + n_im * ginv.real
                x, y = cur[0] + q_re * vx - q_im * vy, cur[1] + q_im * vx + q_re * vy
                if sh is not None and not sh.straight:
                    (d_re, d_im), (f_re, f_im) = linear()
                    px, py = _posed_centre(sh, d_re, d_im)
                    c = sh.centre
                    ux = (1 - k) * (px - (d_re * c.real - d_im * c.imag))
                    uy = (1 - k) * (py - (d_re * c.imag + d_im * c.real))
                    fi = f_re * f_re + f_im * f_im
                    x = x + w * (ux * f_re + uy * f_im) / fi
                    y = y + w * (uy * f_re - ux * f_im) / fi
                return (x, y, cur[2])
        else:
            def blend(p, part=part, a_re=a_re, a_im=a_im, linear=linear):
                """`(w, A)`, `A = (1 - w) + w a e^{-iθ}`: the copy's tip is turned by `a`
                from the authored arrow's, whatever the arrow's turn at the start."""
                w = weight(p, part.index, part.count)
                if _zero(w):
                    return w, (1.0, 0.0)
                (d_re, d_im), _ = linear()
                r = X.sqrt(d_re * d_re + d_im * d_im)
                u_re, u_im = d_re / r, -d_im / r  # e^{-iθ}
                return w, (1 - w + w * (a_re * u_re - a_im * u_im), w * (a_re * u_im + a_im * u_re))

            def moved(p, cur, blend=blend, linear=linear, origin=origin, frame=frame, c_re=c_re, c_im=c_im,
                      a_re=a_re, a_im=a_im):
                """`A T + (K + (A - 1) t_F) / f`: `F^-1 S F N` on the node, with
                `K = w (P + |d| (c0 - b0) - a e^{-iθ} D(0))`, `P` the point the copy is
                centred at (a grower's; Indicate's by 0: the posed shaft's box centre)."""
                w, (re, im) = blend(p)
                (d_re, d_im), (f_re, f_im) = linear()
                r = X.sqrt(d_re * d_re + d_im * d_im)
                al_re, al_im = (a_re * d_re + a_im * d_im) / r, (a_im * d_re - a_re * d_im) / r  # a e^{-iθ}
                (e_re, e_im), t = origin(cur)
                if point is not None:
                    p_re, p_im = point[0], point[1]
                else:
                    cx, cy = _posed_centre(sh, d_re, d_im)
                    p_re, p_im = cx + e_re, cy + e_im
                k_re = w * (p_re + r * c_re - (al_re * e_re - al_im * e_im))
                k_im = w * (p_im + r * c_im - (al_re * e_im + al_im * e_re))
                v_re = k_re + (re - 1) * t[0] - im * t[1]
                v_im = k_im + im * t[0] + (re - 1) * t[1]
                fi = f_re * f_re + f_im * f_im
                x_re, x_im = (v_re * f_re + v_im * f_im) / fi, (v_im * f_re - v_re * f_im) / fi
                fz = 1.0 if frame.W is None else frame.W[2][2]
                z = cur[2] if _zero(depth) else cur[2] + w * depth / fz
                return (re * cur[0] - im * cur[1] + x_re, im * cur[0] + re * cur[1] + x_im, z)

        def translation(p, cur, blend=blend, moved=moved):
            if _zero(blend(p)[0]):
                return tuple(cur)
            return moved(p, cur)

        def angle(p, cur, blend=blend):
            w, (re, im) = blend(p)
            return (cur[0],) if _zero(w) else (cur[0] + _atan2(im, re),)

        def scale(p, cur, blend=blend):
            w, (re, im) = blend(p)
            if _zero(w):
                return tuple(cur)
            h = _hypot(re, im)
            return (h * cur[0], h * cur[1], cur[2])

        if not (one and _identity(part)):  # by 1, where `scale` moves no point, only the line's stroke changes
            out += [Change(node, "translation", translation), Change(node, "angle", angle, from_scene=True),
                    Change(node, "scale", scale)]
        if part.stroke is not None:
            initial, per_length = part.stroke

            def stroke_width(p, cur, part=part, start=start, initial=initial, per_length=per_length, frame=frame):
                w = weight(p, part.index, part.count)
                if _zero(w):
                    return tuple(cur)
                n_re, n_im = start()
                f2 = 1.0 if frame.W is None else frame.W[0][0] * frame.W[0][0] + frame.W[0][1] * frame.W[0][1]
                d = X.sqrt((n_re * n_re + n_im * n_im) * f2) / abs(part.gamma)  # |D|: the line's length ratio
                return ((1 - w) * cur[0] + w * X.minimum(initial, per_length * d) * STROKE_WIDTH_UNIT,)

            out.append(Change(node, "stroke_width", stroke_width))
    return out


def check(anim, compiler, made: list[Part]) -> None:
    """After emission: refused where what the animation starts from cannot be known when
    the scene is written (the module's docstring)."""
    arrow = anim.mobjects[0]
    head = _head(anim, arrow)
    poses = []
    for part in made:
        node = part.node
        for prop in compiler.followed(node, anim):  # from a line on
            if prop in PLACING:
                raise _following(anim, arrow, node, prop)
        for w in compiler.writers(node, "geometry"):
            if w is not anim and not compiler.before(anim, w):
                when = "before it" if compiler.before(w, anim) else "while it plays"
                raise NotImplementedError(
                    f"{head}, and {_who(w)} changes the geometry of its {_name(node)} {when}: the parts' maps are "
                    "the authored arrow's, and that arrow's own `scale` of the changed one is not known here. "
                    "Play it on an arrow built in that shape")
        moving = D.owner_moving(compiler, node, anim)
        if moving is not None:
            owner, by = moving
            raise NotImplementedError(
                f"{head}, and {by} changes the place of {_name(owner)}, which it is drawn inside, while it plays, so "
                "that arrow is not one pose. Play the two one after the other (in a Sequential)")
        pose, moved = {}, {}
        for prop in (*PLACING, *(("stroke_width",) if part.stroke is not None else ())):
            others = [w for w in compiler.writers(node, prop) if w is not anim and not compiler.before(anim, w)]
            beside = [w for w in others if not compiler.before(w, anim)]
            if beside:
                raise NotImplementedError(
                    f"{head}, and {_who(beside[0])} changes the {prop} of its {_name(node)} while it plays, so that "
                    "arrow is not one pose. Play the two one after the other (in a Sequential)")
            if prop not in PLACING:
                continue
            moved[prop] = frozenset(id(w) for w in others)
            if others:
                held = compiler.held(node, prop, at=anim)
                if held is None and prop in ("scale", "rotation", "skew"):
                    raise NotImplementedError(
                        f"{head}, and the {prop} of its {_name(node)} when it starts, left by {_who(others[-1])}, is "
                        "not a number known when the scene is written, so whether the arrow is then a turn and an "
                        "even scale of the one authored is not known. Give the animation before it numbers to end on")
                pose[prop] = None if held is None else tuple(float(v) for v in held)
            else:
                base = node.base(prop)
                pose[prop] = tuple(float(fold(v)) for v in (tuple(base) if isinstance(base, tuple) else (base,)))
        sx, sy, _ = pose["scale"]
        if abs(sx - sy) > _TOL * max(1.0, abs(sx)) or sx == 0 or \
                any(abs(x - y) > _TOL for x, y in zip(pose["rotation"], _IDENTITY_ROTATION, strict=True)) or \
                any(abs(v) > _TOL for v in pose["skew"]):
            raise NotImplementedError(
                f"{head}, and when it starts the node of its {_name(node)} is not a turn about OUT and an even scale "
                f"in the screen's plane (scale {pose['scale']}, rotation {pose['rotation']}, lean {pose['skew']}): the arrow is then no "
                "similarity of the one authored. Leave it unstretched before this animation")
        poses.append((part, pose, moved))
    _refuse_apart(head, poses)


def _refuse_apart(head, poses) -> None:
    """Every part in the same pose relative to the authored arrow (`D`): the same
    animations before this one moved each, and where their poses are numbers, one `D`."""
    def apart(part):
        raise NotImplementedError(
            f"{head}, and an animation before it left its parts in different poses (its {_name(part.node)} apart "
            "from its line): that arrow is no one similarity of the authored one. Move the arrow as a whole "
            "before it")

    first = None
    for part, pose, moved in poses:
        if first is None:
            first = (part, pose, moved)
            continue
        if moved != first[2]:
            apart(part)
        rel = []
        for q, pt in ((pose, part), (first[1], first[0])):
            if q["angle"] is None:
                break
            s, th = q["scale"][0], q["angle"][0]
            d = complex(s * math.cos(th), s * math.sin(th)) / pt.gamma
            e = None if q["translation"] is None else complex(*q["translation"][:2]) + d * (-pt.tau)
            rel.append((d, e))
        if len(rel) < 2:
            continue
        (d, e), (d0, e0) = rel
        if abs(d - d0) > _TOL * max(1.0, abs(d)) or (e is not None and e0 is not None
                                                     and abs(e - e0) > _TOL * max(1.0, abs(e))):
            apart(part)


def _who(item) -> str:
    key = getattr(item, "key", None)
    return type(item).__name__ + (f" {key!r}" if key else "")


def _atan2(y, x):
    if isinstance(y, Expr) or isinstance(x, Expr):
        return X.arctan2(y, x)
    return math.atan2(float(y), float(x))


def _hypot(x, y):
    if isinstance(x, Expr) or isinstance(y, Expr):
        return X.sqrt(x * x + y * y)
    return math.hypot(float(x), float(y))
