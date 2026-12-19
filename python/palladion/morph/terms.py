"""Equation correspondence for a persistent Transform, resolved at hand-over."""

from __future__ import annotations

from palladion.compat import idioms
from palladion.tex.matching import MatchSide, match_tex
from palladion.tex.mathtex import SingleStringMathTex

from .family import End, _Mob
from .results import Result
from .transform import Transform, _walk


def _equation(tree):
    eq = tree.handle
    if not isinstance(eq, SingleStringMathTex):
        raise TypeError("TransformMatchingTex needs two equations")
    if {id(m.handle) for m in _walk(tree) if m.points} != {id(g) for g in eq._glyphs}:
        raise ValueError("TransformMatchingTex needs the equation's own glyphs and no extra drawings")
    return eq


def _current(tree):
    """A second edit reads the last displayed formula. Match using its
    syntax but move the actual held paths, including intervening motion."""
    if isinstance(tree.handle, SingleStringMathTex):
        eq = _equation(tree)
        return eq, eq._glyphs

    leaves = [m.handle for m in _walk(tree) if m.points]
    if leaves and all(isinstance(h, Result) for h in leaves):
        prior = leaves[0].transform
        if isinstance(prior, TransformMatchingTex) and all(h.transform is prior for h in leaves):
            pairs = prior._ready()
            eq = prior.target_mobject
            if all(prior._progress(1., h.index, len(pairs)) == 1. for h in leaves):
                drawn = {id(pairs[h.index].target.handle): h for h in leaves}
                if len(drawn) == len(leaves) and drawn.keys() == {id(g) for g in eq._glyphs}:
                    return eq, [drawn[id(g)] for g in eq._glyphs]
    raise NotImplementedError("TransformMatchingTex needs a complete equation or a finished equation rewrite")


class TransformMatchingTex(Transform):
    """Morph an equation by structure, keeping the source role addressable.

    Equal parts match in reading order, with repeated atoms splitting or
    merging. To disambiguate occurrences, supply pairs of zero-based part
    indices, e.g. term_pairs=[(0, 4)] sends the first part to the fifth.
    Unmatched glyphs fade in place. The target is a template, as in Transform.
    """

    def __new__(cls, *args, **kwargs):
        if kwargs.get("replace_mobject_with_target_in_scene"):
            raise ValueError("TransformMatchingTex keeps its source role; use ReplacementTransform to replace it")
        return object.__new__(cls)

    def __init__(self, source, target, *, term_pairs=(), **options):
        if not all(isinstance(eq, SingleStringMathTex) for eq in (source, target)):
            raise TypeError("TransformMatchingTex needs two equations")
        super().__init__(source, target, **options)
        pins = []
        for i, j in term_pairs:
            if not (type(i) is int and i >= 0 and type(j) is int and 0 <= j < len(target.tex_strings)):
                raise ValueError(f"term_pairs: {(i, j)} must index an existing part on each side")
            if any(i == a or j == b for a, b in pins):
                raise ValueError("term_pairs cannot assign a part twice")
            pins.append((i, j))
        self.term_pairs = tuple(pins)

    def _pair_ends(self, source, target):
        # Keep source roles in place. Expand split leaves within their
        # source term; unmatched arrivals belong only to the equation.
        a, glyphs = _current(source)
        b = _equation(target)
        if any(i >= len(a.tex_strings) for i, _ in self.term_pairs):
            raise ValueError("term_pairs: source index outside the currently displayed equation")
        left, right = MatchSide.of(a), MatchSide.of(b)
        plan = match_tex(left, right, part_pairs=self.term_pairs, many=None,
                         trees=bool(left.structure.syntax and right.structure.syntax))
        outgoing = {id(g): [] for g in glyphs}
        arrivals = list(plan.fade_in)
        for pair in plan.pairs:
            i, j = pair.source, pair.target
            if i is None:
                if j is not None:
                    arrivals.append(j)
                continue
            old = glyphs[i]
            new = old if j is None else b._glyphs[j]
            outgoing[id(old)].append((End(old, pair.appears), End(new, pair.vanishes or j is None)))
        for i in plan.fade_out:
            old = glyphs[i]
            outgoing[id(old)].append((End(old), End(old, faded=True)))

        pairs = []

        def expand(branch):
            if branch.points:
                arms = outgoing.pop(id(branch.handle), None)
                if not arms or branch.kids:
                    raise ValueError("TransformMatchingTex: only the equation's own glyphs may be in the source")
                pairs.extend(arms)
                return [_Mob(s.handle, True, faded=s.faded) for s, _ in arms]
            branch.kids = [part for child in branch.kids for part in expand(child)]
            return [branch]

        expand(source)
        if outgoing:
            raise ValueError("TransformMatchingTex: the source must still hold every glyph")
        for j in arrivals:
            new = b._glyphs[j]
            source.kids.append(_Mob(new, True, faded=True))
            pairs.append((End(new, faded=True), End(new)))
        if not pairs:
            raise ValueError("TransformMatchingTex needs at least one drawable glyph")
        return pairs


idioms.install(TransformMatchingTex, "class:TransformMatchingTex")
