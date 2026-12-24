"""What a film presents as true, and on what grounds (root H5; package.fbs Claim): `Scene.claim`, and the `source=` and
`unit=` of what brings numbers and pictures in.

For people and agents: nothing drawn depends on a claim, no key holds one, and none is refused for what it says. Whether it
is true is judged by whoever reviews the film, from the storyboard's list."""

from __future__ import annotations

import difflib
from collections.abc import Iterable
from dataclasses import dataclass

from palladion.expr import Expr, SampledTable, call_site
from palladion.ir.schema_fb import Grounds

WHOLE = 0xFFFFFFFF  # in place of a column: all of the node
GROUNDS = {"measured": Grounds.Measured, "computed": Grounds.Computed, "interpolated": Grounds.Between, "staged": Grounds.Staged,
           "not established": Grounds.NotEstablished, "left out": Grounds.LeftOut}


@dataclass(frozen=True)
class Source:
    """Where something is from: `P.Source("ERA5, ECMWF", version="read 2026-12-01", address="https://...", licence="CC BY 4.0")`.
    It goes wherever a `source=` does, as a string does that is only the name."""

    name: str
    version: str = ""
    address: str = ""
    licence: str = ""

    def __init__(self, name: str, *, version="", address: str = "", licence: str = ""):
        for word, v in (("name", name), ("version", version), ("address", address), ("licence", licence)):
            object.__setattr__(self, word, _words(v, f"Source({word}=...)"))
        if not self.name:
            raise ValueError("a Source has a name")


@dataclass(frozen=True)
class Claim:
    """One claim, without what shows it."""

    says: str = ""
    grounds: int = Grounds.NotSaid
    sources: tuple[Source, ...] = ()
    model: str = ""
    valid_for: str = ""
    outside: str = ""
    value: str = ""
    unit: str = ""
    checked: str = ""
    changed: tuple[str, ...] = ()
    site: tuple = ("<unknown>", 0)


_read: dict[Source, None] = {}  # those of what brought numbers and pictures in, in the order the script made it
_tables: dict[SampledTable, Claim] = {}  # equal tables are one resource, whichever of them said where its samples are from


def _words(v, what: str) -> str:
    if v is None:
        return ""
    if isinstance(v, (int, float)) and not isinstance(v, bool):
        return f"{v:g}" if isinstance(v, float) else str(v)
    if not isinstance(v, str):
        raise TypeError(f"{what} is words, not {v!r}")
    return v.strip()


def _sources(source, what: str) -> tuple[Source, ...]:
    if source is None:
        return ()
    given = [source] if isinstance(source, (str, Source)) or not isinstance(source, Iterable) else list(source)
    if bad := [s for s in given if not isinstance(s, (str, Source))]:
        raise TypeError(f"{what}: a source is its name or a P.Source, or a list of them, not {bad[0]!r}")
    return tuple(s if isinstance(s, Source) else Source(s) for s in given)


def stated(what: str, source=None, unit=None) -> Claim | None:
    """What the `source=` and `unit=` of `what` say, a claim without a sentence; None where neither is given."""
    if source is None and unit is None:
        return None
    sources = _sources(source, what)
    _read.update(dict.fromkeys(sources))
    return Claim(sources=sources, unit=_words(unit, f"{what}: unit="), site=call_site())


def whole(what: str, source=None, unit=None) -> tuple[tuple[Claim, int], ...]:
    """The same, for the `claims` of a node that is all of it."""
    said = stated(what, source, unit)
    return () if said is None else ((said, WHOLE),)


def of_columns(what: str, source, unit, columns: dict[str, int], numbers: list[str]) -> tuple[tuple[Claim, int], ...]:
    """The same of a table, for its columns by name and place, `numbers` those a unit without a name may be of: a claim for
    each column that has a unit, and one for the rest."""
    if unit is not None and not isinstance(unit, dict):
        if len(numbers) != 1:
            raise ValueError(f"{what}: unit={unit!r} is of one column, and these rows have {', '.join(numbers) or 'none'}: "
                             f"say which, unit=dict({numbers[0] if numbers else 'depth'}={unit!r})")
        unit = {numbers[0]: unit}
    unit = dict(unit or {})
    if bad := [n for n in unit if n not in columns]:
        near = difflib.get_close_matches(str(bad[0]), list(columns), 1)
        raise ValueError(f"{what}: unit= names {bad[0]!r}, which is no column" + (f": did you mean {near[0]!r}?" if near else
                         f": they are {', '.join(columns)}"))
    out = [(stated(f"{what}: unit of {n!r}", source, u), columns[n]) for n, u in unit.items()]
    if source is not None:
        rest = [k for n, k in columns.items() if n not in unit] if unit else [WHOLE]
        said = stated(what, source)
        out += [(said, k) for k in rest]
    return tuple(out)


def keep(table: SampledTable, claim: Claim | None) -> None:
    """Remembers what `table` states, for whatever reads it."""
    if claim is not None:
        _tables.setdefault(table, claim)


def claim(scene, says: str, kind: str, *, about=None, source=None, model=None, valid_for=None, outside=None, value=None,
          unit=None, checked=None, changed=None) -> None:
    """`Scene.claim`."""
    from palladion.rows import Rows, RowsColumn


    if not isinstance(says, str) or not says.strip():
        raise TypeError(f"claim({says!r}): first the sentence that a viewer would believe")
    if kind not in GROUNDS:
        near = difflib.get_close_matches(str(kind).lower().replace("_", " "), GROUNDS, 1, .5)
        raise ValueError(f"claim(..., {kind!r}): how it is known is one of {', '.join(map(repr, GROUNDS))}"
                         + (f": did you mean {near[0]!r}?" if near else ""))
    subjects = []
    for x in about if isinstance(about, (list, tuple)) else () if about is None else (about,):
        if isinstance(x, RowsColumn):
            subjects.append((x.rows.table, x.column))
            continue
        if isinstance(x, Rows):
            x = x.table
        elif not hasattr(x, "submobjects") and getattr(x, "node", None) is None:
            raise TypeError(f"claim(..., about={x!r}): what shows it is something of the scene, a list of them, or a column of "
                            'rows, rows["depth"]')
        subjects.append((x, WHOLE))
    changes = () if changed is None else (changed,) if isinstance(changed, str) else tuple(changed)
    words = {k: _words(v, f"claim(..., {k}=)") for k, v in dict(model=model, valid_for=valid_for, outside=outside, value=value,
                                                               unit=unit, checked=checked).items()}
    scene._claims.append((Claim(says.strip(), GROUNDS[kind], _sources(source, "claim(...)"), site=call_site(),
                                changed=tuple(_words(c, "claim(..., changed=)") for c in changes), **words), tuple(subjects)))


def sources(scene) -> list[Source]:
    """`Scene.sources`."""
    return list(dict.fromkeys([*_read, *(s for c, _ in scene._claims for s in c.sources)]))


def nodes_of(x) -> list:
    """The nodes that show `x`: its own, or those of the members of a group, which has none."""
    from palladion.core import Node

    if isinstance(x, Node):
        return [x]
    node = getattr(x, "node", None)
    return [node] if node is not None else [n for m in x.submobjects for n in nodes_of(m)]


# -- the wire ------------------------------------------------------------------------------------------------------
def _expressions(v, out: list) -> None:
    """The expressions held in `v`: a property's, a column's formula, a surface's function."""
    if isinstance(v, Expr):
        out.append(v)
    elif isinstance(v, (tuple, list)):
        for x in v:
            if not isinstance(x, (float, int, str)):
                _expressions(x, out)
    elif isinstance(v, dict):
        for x in v.values():
            _expressions(x, out)
    elif (formula := getattr(v, "formula", None)) is not None:
        _expressions(formula, out)


def _readers(nodes, tables: set) -> dict[SampledTable, list[int]]:
    """By table, the places of the nodes that read it, in a property, in what they draw or in a clip."""
    out: dict[SampledTable, list[int]] = {t: [] for t in tables}
    reads: dict[int, frozenset] = {}  # by expression, which it reaches: many share their parts

    def reached(e: Expr) -> frozenset:
        stack = [e]
        while stack:
            x = stack[-1]
            if id(x) in reads:
                stack.pop()
            elif todo := [a for a in x.args if id(a) not in reads]:
                stack.extend(todo)
            else:
                own = {x.owner} if isinstance(x.owner, SampledTable) and x.owner in tables else set()
                reads[id(x)] = frozenset(own.union(*(reads[id(a)] for a in x.args)))
                stack.pop()
        return reads[id(e)]

    for i, n in enumerate(nodes):
        held: list[Expr] = []
        for k, v in vars(n).items():
            if k not in ("parent", "children", "_clips"):
                _expressions(v, held)
        for c in n.clips():
            _expressions([c.start, c.end, c.rate, c.expr], held)
        for t in frozenset().union(*map(reached, held)):
            out[t].append(i)
    return out


def collected(scene, nodes, index: dict[int, int], tables) -> list[tuple[Claim, list[tuple[int, int]]]]:
    """The claims of a core scene whose wire has `nodes`, each with its subjects as places in it: those the script says, then
    what the data on it states. Data that states the same things is one claim. `tables`: the sampled ones that are read."""
    out = [(claim, [(index[id(n)], k) for n, k in about if id(n) in index]) for claim, about in scene._claims]
    alike: dict[tuple, tuple[Claim, list]] = {}

    def add(claim: Claim, subjects) -> None:
        said = alike.setdefault((claim.sources, claim.unit), (claim, []))
        said[1].extend(s for s in subjects if s not in said[1])

    for i, n in enumerate(nodes):
        for claim, column in vars(n).get("claims", ()):
            add(claim, [(i, column)])
    if said := {t for t in tables if t in _tables} if _tables else None:
        for t, at in _readers(nodes, said).items():
            add(_tables[t], [(i, WHOLE) for i in at])
    return [*out, *alike.values()]


def write(emitter, scene) -> list[int]:
    """The offsets of the scene's claims, written with `emitter` (`core/scene.py`) once its nodes and expressions are."""
    from palladion.ir import schema_fb as fb

    b, out = emitter.b, []

    def strings(table: str, v, fields: dict[str, str]) -> int:
        given = {f: emitter.string(text) for f, name in fields.items() if (text := getattr(v, name))}
        getattr(fb, f"{table}Start")(b)
        for f, offset in given.items():
            getattr(fb, f"{table}Add{f}")(b, offset)

    for claim, about in collected(scene, emitter.nodes, emitter.node_index, emitter.graph.tables):
        found = []
        for s in claim.sources:
            strings("ClaimSource", s, {"Name": "name", "Version": "version", "Address": "address", "Licence": "licence"})
            found.append(fb.ClaimSourceEnd(b))
        shown = []
        for node, column in about:
            fb.ClaimSubjectStart(b)
            fb.ClaimSubjectAddNode(b, node)
            fb.ClaimSubjectAddColumn(b, column)
            shown.append(fb.ClaimSubjectEnd(b))
        vectors = {"Sources": found, "Changed": [emitter.string(c) for c in claim.changed], "About": shown}
        vectors = {f: emitter.vector(getattr(fb, f"ClaimStart{f}Vector"), v) for f, v in vectors.items() if v}
        site = emitter.provenance(claim.site)
        strings("Claim", claim, {"Says": "says", "Model": "model", "Holds": "valid_for", "Leaves": "outside", "Value": "value",
                                 "Unit": "unit", "Checked": "checked"})
        fb.ClaimAddGrounds(b, claim.grounds)
        for f, v in vectors.items():
            getattr(fb, f"ClaimAdd{f}")(b, v)
        fb.ClaimAddProvenance(b, site)
        out.append(fb.ClaimEnd(b))
    return out


__all__ = ["Source"]
