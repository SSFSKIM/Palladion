"""Deterministic small programs. Cross each applicable carrier/verb, rotate bindings and
arguments over that grid, then add targeted triples for interactions and replacements.
Only literals in this file are executed; an external report never supplies Python.
"""

from __future__ import annotations

from dataclasses import dataclass

CARRIERS = {
    "dot": "P.Dot()",
    "square": "P.Square()",
    "line": "P.Line(P.LEFT, P.RIGHT)",
    "expr_line": "P.Line(P.LEFT, P.RIGHT, expression_points=True)",
    "text": "P.Text('X')",
    "math": "P.MathTex('x')",
    "number": "P.Integer(4)",
    "group": "P.VGroup(old, mate)",
    "nested": "P.VGroup(P.VGroup(old, mate), P.Dot(P.UP))",
    "row": "P.MobjectMatrix([[old, mate]])",
    # Same sample grid, straight segments: Manim control points and the drawn
    # polyline are otherwise deliberately different representations.
    "plot": "P.Axes().plot(lambda x: x / 2, x_range=[-1, 1, .5], samples=5, use_smoothing=False)",
}
GROUPS = ("group", "nested", "row")
TYPES = ("text", "math", "number")
LINES = ("line", "expr_line")

# v is either a literal or a read of t. A constant x/y argument
# differs from the initial position even in the bound-position cases.
VERBS = {
    "shift": "a.animate.shift(P.UP)",
    "move_to": "a.animate.move_to((1., v, 0.))",
    "set_y": "a.animate.set_y(v)",
    "next_to": "a.animate.next_to(peer, P.UP, buff=v)",
    "scale": "a.animate.scale(v)",
    "edge": "a.animate.scale(v, about_edge=P.UP)",
    "rotate": "a.animate.rotate(v)",
    "stretch": "a.animate.stretch(v, 0)",
    "scale_to_fit_width": "a.animate.scale_to_fit_width(v)",
    "set_angle": "a.animate.set_angle(v)",
    "put_start_and_end_on": "a.animate.put_start_and_end_on(P.ORIGIN, (v, 1., 0.))",
    "apply_matrix": "a.animate.apply_matrix([[v, 0.], [0., 1.]])",
    "set_fill": "a.animate.set_fill(opacity=v)",
    "set_stroke": "a.animate.set_stroke(width=v)",
    "set_color": "a.animate.set_color(P.BLUE)",
    "fade": "a.animate.fade(v)",
    "Rotate": "P.Rotate(a, angle=v)",
    "ScaleInPlace": "P.ScaleInPlace(a, v)",
    "FadeToColor": "P.FadeToColor(a, P.RED)",
    "Transform": "P.Transform(a, target)",
    "ReplacementTransform": "P.ReplacementTransform(a, target)",
    "FadeIn": "P.FadeIn(a, shift=(0., v, 0.))",
    "FadeOut": "P.FadeOut(a, shift=(0., v, 0.))",
    "Indicate": "P.Indicate(a, scale_factor=v)",
    "Create": "P.Create(a)",
}


@dataclass(frozen=True)
class Case:
    carrier: str
    verb: str
    binding: str = "none"
    argument: str = "constant"
    composition: str = "single"

    @property
    def name(self):
        return "/".join((self.carrier, self.verb, self.binding, self.argument, self.composition))

    def program(self):
        """Return the common setup and play argument lists, also used by the repro printer."""
        kind, shape = self.carrier, CARRIERS[self.carrier]
        setup = ["import palladion as P", "s = P.Scene(fps=2)", "t = P.ValueTracker(.25)",
                 "peer = P.Dot(2 * P.RIGHT)"]
        if kind in GROUPS:
            setup.append("old, mate = P.Dot(P.LEFT), P.Dot(P.RIGHT)")
        if self.binding == "points":
            shape = ("P.Dot(radius=t.value)" if kind == "dot" else
                     "P.Line(P.LEFT, (t.value, 1., 0.), expression_points=True)")
        if kind == "dot" and self.binding == "position":
            shape = "P.Dot((t.value, 0., 0.))"
        setup.append("owner = " + shape)
        setup.append("a = owner.get_rows()[0]" if kind == "row" else "a = owner")
        if kind in TYPES:
            setup.append("a[0][0]" if kind == "math" else "a[0]")
        bound = "old" if kind in GROUPS else "a"
        if self.binding == "position" and kind != "dot":
            setup.append(bound + ".shift((t.value, 0., 0.))")
        if self.binding == "opacity":
            setup.append(bound + ".set_fill(opacity=t.value)")
        if self.binding == "stroke":
            setup.append(bound + ".set_stroke(width=t.value)")
        setup.append("v = " + ("t.value" if self.argument == "tracker" else ".65"))
        if self.binding == "stroke" and self.verb not in ("ReplacementTransform", "Transform"):
            setup.append(bound + ".set_z_index(3)")
        setup.append("s.add(owner, peer, t)")
        verb = VERBS[self.verb]
        if self.verb == "shift" and self.argument == "tracker":
            verb = "a.animate.shift((0., v, 0.))"
        if "target" in verb or self.composition in ("replace", "live_owner"):
            setup.append("target = P.Dot(P.DOWN, color=P.RED)")
        if self.composition in ("replace", "live_owner"):
            plays = [("P.ReplacementTransform(old, target)",), (verb,)]
        elif self.composition == "sequence":
            plays = [(verb,), ("a.animate.shift(P.RIGHT)",)]
        elif self.composition == "channels":
            plays = [(verb,), ("a.animate.set_fill(opacity=.4)", "a.animate.set_stroke(opacity=.6)")]
        elif self.composition == "repaint":
            plays = [(verb,), ("a.animate.set_color(P.RED)", "a.animate.set_stroke(width=2.)")]
        elif self.composition == "after_fill":
            plays = [("a.animate.set_fill(opacity=t.value)",), (verb,)]
        elif self.composition == "after_position":
            plays = [("a.animate.shift((t.value, 0., 0.))",), (verb,)]
        elif self.composition == "same":
            plays = [(verb, "a.animate.set_stroke(opacity=.6)")]
        elif self.composition == "siblings":
            plays = [(verb.replace("a.animate", "old.animate"), "mate.animate.shift(P.UP)")]
        elif self.composition in ("LaggedStart", "Succession"):
            plays = [(f"P.{self.composition}({verb}, peer.animate.shift(P.DOWN))",)]
        else:
            plays = [(verb,)]
        return setup, plays


SMOKE = (
    Case("dot", "shift", "position"),
    Case("dot", "set_stroke", "none", "tracker", "channels"),
    Case("expr_line", "ScaleInPlace", "none", "tracker"),
    Case("square", "edge"),
    Case("line", "set_angle"),
    Case("nested", "shift", composition="replace"),
    Case("group", "set_fill", "stroke", composition="siblings"),
    Case("square", "set_y", "opacity", composition="Succession"),
    Case("square", "move_to", "stroke", "tracker"),
    Case("line", "put_start_and_end_on"),
    Case("dot", "Transform"),
    Case("dot", "set_fill", "opacity", composition="same"),
    Case("expr_line", "scale", "points", composition="LaggedStart"),
    Case("plot", "shift", composition="sequence"),
    Case("square", "set_fill", "none", "tracker", "repaint"),
)


# These also check *reuse*: a value saved at the named cut is observed
# again after a later tracker edit. See boundary_script in pose_matrix.py.
BOUNDARIES = (
    *(Case("dot", verb, "boundary") for verb in
      ("dependent", "implicit", "later", "selection", "foreign_updater", "background", "set_opacity", "fade")),
    Case("dot", "foreign_updater", "boundary", composition="replacement"),
    *(Case(kind, verb, "boundary") for kind in ("flex", "grid") for verb in ("follow", "join")),
    Case("table", "alias", "boundary"),
    Case("nested", "edit_selection", "boundary"),
)


def cases():
    yield from BOUNDARIES
    yield from SMOKE
    for i, kind in enumerate(CARRIERS):
        bindings = ["none", "position", "opacity", "stroke"]
        if kind in ("expr_line", "dot"):
            bindings.append("points")
        for j, name in enumerate(VERBS):
            if name in ("set_angle", "put_start_and_end_on") and kind not in LINES:
                continue
            if name in ("Transform", "ReplacementTransform") and kind not in ("dot", "square", *LINES):
                continue
            yield Case(kind, name)
            binding = bindings[1 + (i + j) % (len(bindings) - 1)]
            arg = "tracker" if (i + j) % 2 and name not in (
                "Create", "set_color", "FadeToColor", "Transform", "ReplacementTransform") else "constant"
            yield Case(kind, name, binding, arg)
            if name not in ("ReplacementTransform", "Transform", "FadeOut", "FadeIn", "Create", "Indicate"):
                comp = ("same", "sequence", "LaggedStart", "Succession", "after_fill", "after_position")[(i+j) % 6]
                if comp == "same" and name == "fade":
                    comp = "sequence"  # no coincident writers of stroke opacity
                yield Case(kind, name, bindings[(i + j + 2) % len(bindings)], "constant", comp)
        # Probe neighbouring channels: one uncertain write followed by two
        # disjoint absolute paint writes. The old value must not reappear.
        for op in ("set_fill", "set_stroke", "shift"):
            yield Case(kind, op, "none", "tracker", "repaint")
        for comp in ("sequence", "same", "LaggedStart", "Succession", "channels"):
            name = "set_stroke" if comp == "channels" else "shift"
            yield Case(kind, name, "none" if comp == "channels" else "position",
                       "tracker" if comp == "channels" else "constant", comp)
        if kind in GROUPS:
            yield Case(kind, "shift", composition="live_owner")
            for name in ("shift", "scale", "set_fill", "rotate"):
                yield Case(kind, name, composition="replace")
                yield Case(kind, name, "opacity", composition="siblings")
    for name in ("shift", "move_to", "set_y", "next_to", "scale", "edge", "stretch", "scale_to_fit_width",
                 "apply_matrix", "ScaleInPlace", "rotate", "Rotate", "set_angle", "put_start_and_end_on",
                 "set_fill", "set_stroke", "fade", "Indicate", "FadeIn", "FadeOut"):
        yield Case("expr_line", name, "none", "tracker")
