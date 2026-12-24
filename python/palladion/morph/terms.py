"""Equation correspondence for a persistent Transform, resolved at hand-over."""

from __future__ import annotations

from math import ulp

from palladion import expr as X
from palladion.compat import idioms
from palladion.tex.matching import MatchSide, match_tex
from palladion.tex.mathtex import SingleStringMathTex

from .family import End, _Mob
from .results import Result
from .transform import Transform, _walk


def _current(tree):
    """Syntax and the actual paths in syntax-item order, on either side.

    A rewrite may have used a rewritten template itself. Its destination
    records the formula and handles it *read*, not the Python template's
    original glyphs. Only a complete set of finished paths carries it on.
    """
    leaves = [m.handle for m in _walk(tree) if m.points]
    eq = tree.handle
    if isinstance(eq, SingleStringMathTex):
        if {id(h) for h in leaves} != {id(g) for g in eq._glyphs}:
            raise ValueError("TransformMatchingTex needs the equation's own glyphs and no extra drawings")
        return MatchSide.of(eq), tuple(eq._glyphs)

    if leaves and all(isinstance(h, Result) for h in leaves):
        prior = leaves[0].transform
        if isinstance(prior, TransformMatchingTex) and all(h.transform is prior for h in leaves):
            pairs = prior._ready()
            side, glyphs = prior._destination
            drawn = {id(pairs[h.index].target.handle): h for h in leaves}
            if (len(drawn) == len(leaves) and drawn.keys() == {id(g) for g in glyphs}
                    and all(prior._progress(1., i, len(pairs)) == 1. for i in range(len(pairs)))):
                return side, tuple(drawn[id(g)] for g in glyphs)
    raise NotImplementedError("TransformMatchingTex needs a complete equation or a finished equation rewrite")


class TransformMatchingTex(Transform):
    """Morph an equation by structure, keeping the source role addressable.

    Equal parts match in reading order, with repeated atoms splitting or
    merging. To disambiguate occurrences, supply pairs of zero-based part
    indices, e.g. term_pairs=[(0, 4)] sends the first part to the fifth.
    A part in several pairs splits, [(0, 0), (0, 2)], and several with one target merge. A sum
    sent to an integral goes sign to sign and limit to limit.
    None in place of an index keeps a part out of the match: (6, None) fades the
    source's seventh part out where it is, (None, 4) fades the target's fifth in.
    Indices refer to the formulas displayed when this rewrite begins.
    A part with no equal goes whole into one part that holds all of it, and letters
    of text pair only between texts that share most of them. Unmatched glyphs fade in place. The target is a template, as in Transform.
    """

    _positional_alignment = False  # expand preserves roles; new arms never displace them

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
            if i is None and j is None or not all(k is None or type(k) is int and k >= 0 for k in (i, j)):
                raise ValueError(f"term_pairs: {(i, j)} must index an existing part on each side, or hold None for "
                                 "one of them, which fades the other")
            of_i, of_j = ([b for a, b in pins if a == i] if i is not None else [],
                          [a for a, b in pins if b == j] if j is not None else [])
            if of_i and None in (j, *of_i) or of_j and None in (i, *of_j):
                raise ValueError(f"term_pairs: {(i, j)} and an earlier pair both fade a part and send it on: keep one")
            if of_i and of_j:
                raise ValueError(f"term_pairs: {(i, j)} adds nothing. A part may go to several, or several to one, and "
                                 "these two parts both have a pair already")
            pins.append((i, j))
        self.term_pairs = tuple(pins)

    def _progress(self, p, index, count):
        # Lag arithmetic and transcendental rates can miss an endpoint by
        # a few ulps. Snap at the shared source of membership, held paint,
        # opacity and the live morph_progress read, not just in _current.
        value = super()._progress(p, index, count)
        tol = 4 * ulp(1.)
        if isinstance(value, X.Expr):
            return X.where(abs(value - 1.) <= tol, 1., X.where(abs(value) <= tol, 0., value))
        return 1. if abs(value - 1.) <= tol else 0. if abs(value) <= tol else value

    def _pair_ends(self, source, target):
        # Keep source roles in place. Expand split leaves within their
        # source term; unmatched arrivals belong only to the equation.
        left, glyphs = _current(source)
        right, targets = _current(target)
        self._destination = right, targets
        if any(i is not None and i >= len(left.parts) or j is not None and j >= len(right.parts)
               for i, j in self.term_pairs):
            raise ValueError("term_pairs: index outside the currently displayed equations")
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
            new = old if j is None else targets[j]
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
            new = targets[j]
            source.kids.append(_Mob(new, True, faded=True))
            pairs.append((End(new, faded=True), End(new)))
        if not pairs:
            raise ValueError("TransformMatchingTex needs at least one drawable glyph")
        return pairs


idioms.install(TransformMatchingTex, "class:TransformMatchingTex")
