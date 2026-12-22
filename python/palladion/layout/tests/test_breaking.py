"""Where an equation may break, which breaks a width takes, and where the lines go."""

from __future__ import annotations

import itertools
import math
import random

import pytest

import palladion as P
from palladion.glyphs.structure import TypesetToolProvider, typeset_tool
from palladion.layout import breaking as B

needs_tool = pytest.mark.skipif(typeset_tool() is None, reason="no pld-measure built")


@pytest.fixture(scope="module")
def tool():
    return TypesetToolProvider()


def atoms_of(tool, tex):
    from palladion.mobject import using_measure_provider

    with using_measure_provider(tool):
        m = P.MathTex(tex)
        return B.atoms_of(m._ask_structure(), m.node.source), m.node.source


def pieces(tool, tex) -> str:
    """The source with each break's rank written where a line may begin."""
    atoms, source = atoms_of(tool, tex)
    out, src, at = "", source.encode(), 0
    for a in atoms:
        if a.rank is not None:
            out += src[at:a.start].decode() + f"<{a.rank}>"
            at = a.start
    return out + src[at:].decode()


@needs_tool
@pytest.mark.parametrize("marked", [
    "a<1>=b<2>+c<1>=d",
    r"x<1>=\frac{a=b}{2}<2>-(c=d)<2>+\sqrt{e+f}<1>\le-3",  # nothing inside a fraction, brackets or a root
    r"\left(a=b\right)\cdot-c<1>\to0",  # a sign with nothing on its left is no sum's
    r"\{a=b\}<1>=[c,d+e]<1>=(e,f)",
    r"(a+b)^2<1>=c",
    r"|x+1|^2<1>=1",
    r"P(A|B)<1>=1<2>-|x|<2>\pm|y|",  # a conditional's bar encloses nothing after it
    r"[0,1)<1>=I",
    r"a<1>:=b", r"a<1>\not\in b<1>\neq c",
    r"a<1>\stackrel{def}{=}b<1>\overset{!}{=}c",
    r"\color{red}a<1>=b<2>+c",
    r"{a=b}<2>+c",
    r"\text{a = b}<1>=c",
    r"a=b \over c",  # the whole equation is one fraction
    r"a &= b \\ &= c",  # rows of its author's
    r"a<1>=b,\quad <0>c<1>=d",  # a statement of its own
    r"x<1>=1,2,3", r"f(x,y)<1>=3",
    r"2x<1>=4<0>\Rightarrow x<1>=2",
    r"\sum_{i=1}^{n}i<1>=\int_0^1f(x)\,dx",
    r"e<1>=1<2>+\cdots<2>+x+\cdots",  # the dots that end a sum are not a line
])
def test_an_equation_breaks_only_at_its_top_level(tool, marked):
    tex = marked
    for r in "012":
        tex = tex.replace(f"<{r}>", "")
    assert pieces(tool, tex) == marked


@needs_tool
@pytest.mark.parametrize("tex, width, first", [
    ("y=a+b+c+d", 5., "y=a+b"),  # not `y` alone
    (r"\frac{\text{after }n+1}{\text{after }n}=1+\frac{r}{n}+\frac{r^2}{2n^2}", 6., r"\frac{\text{after }n+1}{\text{after }n}"),
    ("y=a+b+c=d+e+f", 6., "y=a+b+c"),
])
def test_a_short_left_side_does_not_stand_alone(tool, tex, width, first):
    atoms, source = atoms_of(tool, tex)
    starts = B.choose(atoms, width)
    assert source[:atoms[starts[0]].start] == first


@needs_tool
def test_an_equation_in_parts_breaks_as_one_string_does(tool):
    from palladion.mobject import using_measure_provider

    with using_measure_provider(tool):
        m = P.MathTex("a", "=b", "+c", r"\frac{x}{y}=d")
        ranks = [a.rank for a in B.atoms_of(m._ask_structure(), m.node.source)]
    assert ranks == [None, 1, None, 2, None, None, 1, None]


@needs_tool
def test_stated_breaks_are_found_in_order_at_the_top_level(tool):
    atoms, source = atoms_of(tool, r"\frac{a=1}{b} = c + d = e")
    starts = B.stated(atoms, source, ["=", "+d", "="])
    assert [source[atoms[i].start:].strip() for i in starts] == ["= c + d = e", "+ d = e", "= e"]
    assert B.stated(atoms, source, ["= c", "=1"]) == "=1"
    assert B.stated(atoms, source, ["= c", "= c"]) == "= c"


def made(rng, n, tall=0.0):
    """An equation of `n` atoms side by side, with breaks before some; `tall`: how much some rise above others."""
    atoms, x = [], 0.0
    for i in range(n):
        w = rng.uniform(0.2, 2.0)
        rank = rng.choice([None, None, B.STATEMENT, B.RELATION, B.RELATION, B.SIGN]) if i else None
        top = rng.random() + 0.1 + (tall if tall and rng.random() < 0.3 else 0.0)
        atoms.append(B.Atom([i], i, None, "", rank=rank, box=(x, -rng.random(), x + w, top),
                            strands=rank == B.RELATION and rng.random() < 0.3))
        x += w + rng.choice([0.0, 0.3])
    return atoms


def widths(atoms, starts):
    edges = [0, *starts, len(atoms)]
    return [atoms[b - 1].box[2] - atoms[a].box[0] + (B.INDENT if a and atoms[a].rank != B.STATEMENT else 0.0)
            for a, b in zip(edges, edges[1:])]


@pytest.mark.parametrize("low", [False, True])
def test_the_breaks_chosen_are_the_best_of_all_that_fit(low):
    """In `width`, and where `low` in a height too, by trying every set of breaks."""
    rng = random.Random(4)
    none = differs = 0
    for _ in range(400):
        atoms = made(rng, rng.randint(6, 11), 3.0) if low else made(rng, rng.randint(1, 9))
        width = rng.uniform(3.0, 9.0) if low else rng.uniform(1.5, 9.0)
        places = [i for i, a in enumerate(atoms) if a.rank is not None]
        narrow = [s for k in range(len(places) + 1) for s in itertools.combinations(places, k)
                  if max(widths(atoms, s)) <= width]
        height = rng.choice([B.set_lines(atoms, s).height for s in narrow] or [1.0]) * rng.choice([0.9, 1.0, 1.1]) \
            if low else math.inf
        fitting = [s for s in narrow if B.set_lines(atoms, s).height <= height + 1e-9]
        got = B.choose(atoms, width, height)
        least = B.least_height(atoms, width)
        assert least == (pytest.approx(min(B.set_lines(atoms, s).height for s in narrow)) if narrow else None)
        if not fitting:
            assert got is None
            none += 1
            continue

        def cost(starts):
            """Weak breaks, lines, breaks at a relation; then the fullest first lines."""
            return (sum(atoms[i].weak for i in starts), len(starts), sum(atoms[i].rank == B.RELATION for i in starts),
                    [-i for i in starts])

        assert tuple(got) == min(fitting, key=cost)
        differs += tuple(got) != min(narrow, key=cost)
    assert 20 < none < 300 and (differs > 5) == low


def test_lines_never_touch_and_keep_what_is_on_them_together():
    rng = random.Random(5)
    for _ in range(200):
        atoms = made(rng, rng.randint(2, 9))
        starts = [i for i, a in enumerate(atoms) if a.rank is not None]
        got = B.set_lines(atoms, starts)
        assert sorted(i for line in got.lines for i in line.items) == list(range(len(atoms)))
        boxes = [(min(atoms[i].box[0] for i in items) + dx, min(atoms[i].box[1] for i in items) + dy,
                  max(atoms[i].box[2] for i in items) + dx, max(atoms[i].box[3] for i in items) + dy)
                 for items, dx, dy in got.lines]
        assert got.lines[0][1:] == (0.0, 0.0)
        for above, below in zip(boxes, boxes[1:]):
            assert above[1] - below[3] >= B.LEADING - 1e-9
        assert got.width == pytest.approx(max(b[2] for b in boxes) - min(b[0] for b in boxes))
        assert got.height == pytest.approx(boxes[0][3] - boxes[-1][1])
        assert got.width == pytest.approx(max(widths(atoms, starts)))
