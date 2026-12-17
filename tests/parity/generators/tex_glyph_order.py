"""Golden: the order of Manim CE 0.20.1's glyphs in `MathTex(tex)[0]` (C3 V6: an
equation's glyphs in TeX's output order).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/tex_glyph_order.py

Run it from a scratch directory: Manim writes `media/` into its working directory
(this script points it at a temporary one, but LaTeX still runs where it is told).
Needs LaTeX and dvisvgm, as the pinned release uses them.

Each case records, for each of Manim's glyphs in Manim's order, its box
`(left, bottom, right, top)` in Manim's units (`boxes`, shape `(n, 4)`), or the
error Manim raised (`error`). The order is recorded as boxes rather than as a
permutation against some canonical geometric ordering because the two typesetters
set different fonts with different metrics: a canonical ordering (by centre, say)
of glyphs that sit side by side or overlap can come out differently on the two
sides for reasons that have nothing to do with order, while the boxes, each
normalised by the equation's ink box, still match glyph to glyph by position. The
test (`python/palladion/tex/tests/test_glyph_order_parity.py`) matches our glyphs to these
by an optimal assignment on the normalised boxes and compares the orders.

Cases are written here, never taken from anyone's material: the 36 constructs of the
first measurement, then a wider set covering the constructs commonest in public Manim
code (a public corpus ranked them; none of its strings is here). `family` groups them
for reading; `preamble` adds packages a case needs that Manim's default template
lacks (an author of such a scene adds them the same way).
"""

from __future__ import annotations

import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import manim  # noqa: E402
from _golden import f64, write  # noqa: E402

# (family, tex[, packages])
CASES = [
    # The first measurement's 36.
    ("fraction", r"\frac{a}{b}"), ("fraction", r"\dfrac{a}{b}"), ("radical", r"\sqrt{x}"),
    ("radical", r"\sqrt[3]{x}"), ("limits", r"\sum_{i=1}^{n} x"), ("scripts", r"\int_a^b f"),
    ("limits", r"\prod_{k}^{m} y"), ("limits", r"\lim_{x \to 0} f"), ("scripts", r"x_i^2"), ("scripts", r"x^2_i"),
    ("scripts", r"a^{b^c}"), ("fraction", r"\binom{n}{k}"), ("accent", r"\overline{x}"),
    ("accent", r"\underline{x}"), ("accent", r"\hat{x}"), ("accent", r"\vec{v}"), ("accent", r"\bar{z}"),
    ("delimiters", r"\left(\frac{a}{b}\right)"), ("cells", r"\begin{pmatrix} a & b \\ c & d \end{pmatrix}"),
    ("assembly", r"\underbrace{a+b}_{c}"), ("assembly", r"\overbrace{a+b}^{c}"), ("overset", r"\overset{a}{b}"),
    ("overset", r"\stackrel{a}{=}"), ("prime", r"f'(x)"), ("fraction", r"\frac{\partial f}{\partial x}"),
    ("fraction", r"e^{-\frac{x}{2}}"), ("radical", r"\sqrt{\frac{a}{b}}"), ("limits", r"\bigcup_{i} A"),
    ("limits", r"\max_{x} f"), ("accent", r"\tilde{y}"), ("accent", r"\dot{q}"), ("accent", r"\widehat{ab}"),
    ("fraction", r"\frac{1}{\sqrt{2}}"), ("scripts", r"\oint_C g"), ("assembly", r"x \xrightarrow{f} y"),
    ("overlay", r"\cancel{x}", "cancel"),
    # The wider set: fractions in their other spellings.
    ("fraction", r"{a \over b}"), ("fraction", r"{n \choose k}"), ("fraction", r"\tfrac{5}{8} k"),
    ("fraction", r"\frac{a+b}{c+d}"), ("fraction", r"\frac{dv}{du}"), ("fraction", r"\frac{\frac{1}{x}}{y}"),
    ("fraction", r"\frac{d}{ds} \phi"),
    # Scripts on one base, both orders, on letters and on operators with side limits.
    ("scripts", r"y_{n+1}^{2}"), ("scripts", r"a^{k}_{ij}"), ("scripts", r"e^{i\pi} + 1 = 0"),
    ("scripts", r"x^2 + y^2 = r^2"), ("scripts", r"\int_0^1 x \, dx"), ("scripts", r"\int^1_0 x"),
    ("scripts", r"\iint_D f \, dA"), ("scripts", r"\int_{-\infty}^{\infty} e^{-x^2} dx"),
    ("scripts", r"\log_2 n"), ("scripts", r"\cos^2 x"), ("scripts", r"\mathbb{Z}^k"), ("scripts", r"e^{-x^2}"),
    ("scripts", r"\partial_t u = \nabla^2 u"), ("scripts", r"a_{n}"),
    # Scripts that could tell a reading of a nucleus's scripts as one column wrong.
    ("scripts", r"b_k + c"), ("scripts", r"z^3"), ("scripts", r"f'_0"), ("scripts", r"f_0'"), ("scripts", r"x_0'"),
    ("scripts", r"f''_0"), ("scripts", r"(a+b)_i^2"), ("scripts", r"x_{i_j}^2"), ("scripts", r"T^{ab}_{cd}"),
    ("scripts", r"{}_a^b X"), ("scripts", r"A_{ij}^{T}"), ("scripts", r"\int_0^{2\pi} g"),
    ("limits", r"\int\limits_a^b f"), ("limits", r"\sum\nolimits_{i}^{n} x"), ("limits", r"\lim_{x\to 0}"),
    ("limits", r"\sum''_a"),
    # Operators with limits above and below.
    ("limits", r"\sum_{k=0}^{\infty} a_k x^k"), ("limits", r"\lim_{n \to \infty} a_n"),
    ("limits", r"\prod_{i=1}^{n} p_i"), ("limits", r"\bigcup_{i=1}^{\infty} A_i"),
    ("limits", r"\displaystyle\sum_{i=1}^n i"), ("limits", r"\min_{y} g"),
    # Accents and over-constructs.
    ("accent", r"\vec{F} = m \vec{a}"), ("accent", r"\overrightarrow{AB}"), ("accent", r"\ddot{x}"),
    ("accent", r"\overline{AB}"), ("accent", r"\bar{x}_i"), ("accent", r"\hat{x}^2"), ("accent", r"\dot{\theta}"),
    ("accent", r"\tilde{f}"), ("accent", r"\hat{\imath}"), ("accent", r"\vec{v} \cdot \vec{w}"),
    ("overset", r"\overset{\text{def}}{=}"), ("overset", r"\underset{x}{\arg\max}"), ("overset", r"\stackrel{?}{=}"),
    # Delimiters.
    ("delimiters", r"\left[ \frac{a}{b} \right]"), ("delimiters", r"\left| x \right|"),
    ("delimiters", r"\left\langle u, v \right\rangle"), ("delimiters", r"\big( x \big)"),
    ("delimiters", r"\left( \sum_{i=1}^{n} x_i \right)^2"),
    # Environments of cells, and a MathTex's own rows (Manim sets it in align*).
    ("cells", r"\begin{bmatrix} 2 & 5 \\ 7 & 3 \end{bmatrix}"), ("cells", r"\begin{bmatrix} x \\ y \end{bmatrix}"),
    ("cells", r"\begin{array}{cc} a & b \\ c & d \end{array}"),
    ("cells", r"f(x) = \begin{cases} 1 & x > 0 \\ 0 & x \le 0 \end{cases}"),
    ("cells", r"\begin{aligned} a &= b \\ c &= d \end{aligned}"), ("cells", r"\begin{matrix} a & b \end{matrix}"),
    ("cells", r"\begin{vmatrix} a & b \\ c & d \end{vmatrix}"),
    ("cells", r"\begin{bmatrix} \frac{1}{2} & x^2 \\ \sqrt{y} & \hat{z} \end{bmatrix}"),
    ("cells", r"a = b \\ c = d"), ("cells", r"x &= 1 \\ y &= 2"),
    # Radicals.
    ("radical", r"\sqrt{x^2 + y^2}"), ("radical", r"\sqrt[n]{x}"), ("radical", r"\sqrt{\pi}"),
    # Relations overlaid by a stroke, and other overlays.
    ("overlay", r"a \neq b"), ("overlay", r"x \not\in A"), ("overlay", r"x \not= y"), ("overlay", r"\boxed{x}"),
    ("overlay", r"a\hspace{-.18em}B\hspace{-.76em}i"), ("overlay", r"a \ne b"),
    # Text and names in math.
    ("text", r"\text{if } x > 0"), ("text", r"\text{mass} = \rho V^3"), ("text", r"\sin \theta"),
    ("text", r"\sin^2 \theta + \cos^2 \theta = 1"), ("text", r"\ln x"), ("text", r"\mathbf{v}"),
    ("text", r"\mathcal{L}"), ("text", r"\boldsymbol{\mu}"), ("text", r"\mathrm{d}x"),
    # Primes and the rest of the commonest symbols.
    ("prime", r"f''(x)"), ("prime", r"y'"), ("symbols", r"\nabla \cdot \vec{E} = \frac{\rho}{\epsilon_0}"),
    ("symbols", r"a \pm b"), ("symbols", r"x \in \mathbb{R}"), ("symbols", r"1, 2, \cdots, n"),
    ("symbols", r"\langle \psi | \phi \rangle"), ("symbols", r"x \approx 3.14"), ("symbols", r"\vdots"),
    # Assemblies whose pieces differ in number.
    ("assembly", r"\underbrace{x + y}_{n}"), ("assembly", r"a \xleftarrow{g} b"),
    # Where Manim's own output loses glyphs that LaTeX sets: \choose at the top of the
    # equation, and a degree sign typed as its character.
    ("fraction", r"n \choose k"), ("symbols", "90°"),
    # Negations as LaTeX builds them: \ne is \not=, \notin cmmi's slash centred over \in,
    # \not before any relation and before an ordinary atom, in a script too; and a cancel's
    # strokes, which LaTeX sets before what they cross.
    ("overlay", r"x \ne y"), ("overlay", r"x \notin A"), ("overlay", r"x \not\equiv y"),
    ("overlay", r"\not\exists x"), ("overlay", r"\sum_{i \neq j} a_{ij}"),
    ("overlay", r"\cancel{y} + \bcancel{z}", "cancel"),
]


def boxes(tex: str, packages: tuple[str, ...]) -> list:
    kw = {}
    if packages:
        template = manim.TexTemplate()
        for p in packages:
            template.add_to_preamble(rf"\usepackage{{{p}}}")
        kw["tex_template"] = template
    eq = manim.MathTex(tex, **kw)
    return [[float(g.get_left()[0]), float(g.get_bottom()[1]), float(g.get_right()[0]), float(g.get_top()[1])]
            for g in eq[0].submobjects]


def main() -> None:
    with tempfile.TemporaryDirectory() as media:
        manim.config.media_dir = media
        cases = []
        for family, tex, *packages in CASES:
            case = {"family": family, "tex": tex}
            if packages:
                case["preamble"] = list(packages)
            try:
                case["boxes"] = f64(boxes(tex, tuple(packages)))
            except Exception as e:  # noqa: BLE001 - what Manim cannot set is recorded, not fatal
                case["error"] = f"{type(e).__name__}: {str(e).splitlines()[0][:120]}"
            cases.append(case)
    print(write("tex_glyph_order", cases, __file__))


if __name__ == "__main__":
    main()
