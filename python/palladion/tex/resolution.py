"""Manim's group markers, resolved once (K3 2b's root invariant, "One resolution").

`MathTex._join_tex_strings_with_unique_deliminters` (Manim CE 0.20.1,
`manim/mobject/text/tex_mobject.py`) wraps each part in a `\\special` group and, inside
it, each first match of `substrings_to_isolate` (the `tex_to_color_map` keys among them)
in a nested one; `_locate_first_match` takes the earliest match and, at one place, the
longest. `resolve` computes that once, at construction, as `Resolution`: each part's
span and each isolated group's string and span, in Manim's order
(`matched_strings_and_ids`). Everything downstream comes from it: the markers a `Tex`
paragraph is set with (`Resolution.markers`, the only producer of markers), constructor
painting (`groups`), and glyph ownership (`ship_parts`, the part rule). Nothing that
crosses a process re-derives a marker from the source string.

**The part rule** (`ship_parts`). An item goes to the part whose group is open when TeX
ships it. The markers are placed in the structure's shipping order (`Structure.order`):
a marker sits in the innermost syntax node that holds its offset, just after that
node's last item ending at or before the marker or, if there is none, just before its
first item starting at or after it (a node with neither hands the marker to its
parent), and an item takes the group the last part marker before it opened. With
`contained=True` an item whose range lies inside one part's span belongs to that part
whatever its place, and only an item spanning a boundary, or with no range, goes by
shipping order. The two rules are one switch (`PART_RULE_CONTAINED`): Manim's groups
follow pure DVI order, which the uniform rule mirrors.
"""

from __future__ import annotations

import re
from dataclasses import dataclass

from .source import Source, Span

# The part rule's switch (the module docstring): False is the uniform rule, every item in
# the group open when it ships, as Manim's DVI-order groups are; True keeps an item whose
# range lies inside one part in that part. Pinned against Manim's own groups by
# test_tex_paragraph.py's spanning-mark cases.
PART_RULE_CONTAINED = False


@dataclass(frozen=True)
class Resolution:
    """Manim's groups of one equation: `part_spans[i]` the source span of part i (its
    separator included), `isolated[i]` the isolated groups inside part i as (string, span),
    in the order Manim matches them."""

    parts: tuple[str, ...]
    part_spans: tuple[Span, ...]
    isolated: tuple[tuple[tuple[str, Span], ...], ...]

    def groups(self, tex: str) -> list:
        """What Manim's string key `tex` names, in `matched_strings_and_ids`' order: each
        part equal to it (its index), then the isolated groups of that part equal to it
        (their spans)."""
        out: list = []
        for i, s in enumerate(self.parts):
            if s == tex:
                out.append(i)
            out.extend(sp for t, sp in self.isolated[i] if t == tex)
        return out

    @property
    def markers(self) -> tuple[int, ...]:
        """The sorted set of group boundaries: each part's start and end (after its
        separator), each isolated group's start and end, as byte offsets in the source."""
        got: set[int] = set()
        for sp in self.part_spans:
            got.update((sp.start, sp.end))
        for per_part in self.isolated:
            for _, sp in per_part:
                got.update((sp.start, sp.end))
        return tuple(sorted(got))


def _first_match(substrings, rest: str):
    """`MathTex._locate_first_match`: the earliest match of any of `substrings`, at one
    place the longest."""
    best = None
    for sub in substrings:
        m = re.match(f"(.*?)({re.escape(sub)})(.*)", rest, flags=re.DOTALL)
        if m and (best is None or len(m.group(1)) < len(best.group(1))
                  or (len(m.group(1)) == len(best.group(1)) and len(m.group(2)) > len(best.group(2)))):
            best = m
    return best


def resolve(source: Source, isolate) -> Resolution:
    """Manim's resolution of `source`'s parts against the substrings `isolate` (the
    `substrings_to_isolate`, then the `tex_to_color_map` keys): each part's string is cut
    at the first match, then again in the rest (`_handle_match`)."""
    isolated = []
    for p, (a0, _) in zip(source.parts, source.author_spans, strict=True):
        found, rest, consumed = [], p, 0
        while rest and isolate:
            best = _first_match(isolate, rest)
            if best is None:
                break
            at = consumed + len(best.group(1))
            b0 = a0 + len(p[:at].encode())
            found.append((best.group(2), source.to_source(b0, b0 + len(best.group(2).encode()))))
            consumed = at + len(best.group(2))
            rest = best.group(3)
        isolated.append(tuple(found))
    return Resolution(tuple(source.parts), tuple(source.part_spans), tuple(isolated))


def _marker_place(structure, marker: int, rank) -> float:
    """Where `marker` ships among the items, as a place in `structure.order` (between two
    ranks): in the innermost syntax node strictly holding its offset, just after that
    node's last item (in order) ending at or before it, else just before its first item
    starting at or after it; a node with neither defers to its parent, and at the top the
    items in no node count too."""
    syntax = structure.syntax
    items = structure.items
    holders = [i for i, n in enumerate(syntax) if n.start < marker < n.end and n.end != 0xFFFFFFFF]
    # innermost first: the node holding it with the smallest range, the deeper on a tie
    chain: list[int | None] = []
    if holders:
        node = min(holders, key=lambda i: (syntax[i].end - syntax[i].start, -i))
        while node is not None:
            chain.append(node)
            node = syntax[node].parent
    chain.append(None)
    for node in chain:
        under = None if node is None else structure.subtree(node)
        cand = [k for k, it in enumerate(items)
                if it.source is not None and (under is None or (it.node is not None and it.node in under))]
        before = [k for k in cand if items[k].source[1] <= marker]
        if before:
            return max(rank[k] for k in before) + 0.5
        after = [k for k in cand if items[k].source[0] >= marker]
        if after:
            return min(rank[k] for k in after) - 0.5
    return len(items)  # every item spans it: after all of them


def ship_parts(structure, part_spans, *, contained: bool = PART_RULE_CONTAINED) -> list[list[int]]:
    """Each part's items by the part rule (the module docstring), each item in exactly one
    part, in the typesetter's order within a part."""
    n = len(part_spans)
    out: list[list[int]] = [[] for _ in range(n)]
    if n == 0:
        return out
    rank = structure.rank
    # each part's opening marker, placed; ties in place open in part order, so the later
    # part is the one open after them
    opens = sorted((_marker_place(structure, sp.start, rank), k) for k, sp in enumerate(part_spans)
                   if k > 0)
    for i, it in enumerate(structure.items):
        if contained and it.source is not None:
            inside = [k for k, sp in enumerate(part_spans) if sp.holds(it.source)]
            if len(inside) == 1:
                out[inside[0]].append(i)
                continue
        r = rank[i]
        part = 0
        for place, k in opens:
            if place < r:
                part = k
            else:
                break
        out[part].append(i)
    return out


__all__ = ["Resolution", "resolve", "ship_parts", "PART_RULE_CONTAINED"]
