"""What a group that follows something does to what comes in the place of one of its members.

`g.always.next_to(dot)` is written in each member of `g`, as it is at that line, so nothing that draws stands for the group's own
way. What takes the place of a member goes along (`carried.py`) with a node that draws nothing and stands where the follow alone
has that member: a `Lead`. An item of a layout has it by what the layout follows. What was said of a member by itself is that one's
own, and no other's; so is what was said of a group that is replaced as a whole; and what is drawn in a layer goes with that.
"""

from __future__ import annotations

from palladion import expr as X
from palladion.animation.follows import Follows, From
from palladion.core import Group, Node
from palladion.core.nodes import _Container
from palladion.core.properties import PLACING
from palladion.mobject.frame import is_live
from palladion.mobject.membership import _is_root
from palladion.mobject.values import is_expr


class Lead:
    """Where the member `h` of a group, or the layout it is an item of, which `source` draws, stands by what that follows. `by`: the
    notes that `together.follows` made of it, or the id of the layout; `why`: why nothing can go by it."""

    def __init__(self, h, source: Node, by, why: str = ""):
        self.h, self.source, self.by, self.why, self.node = h, source, by, why, None

    def made(self, site) -> Lead:
        self.node = Group(type_name="Lead")
        self.node.site = site
        for prop in PLACING:
            setattr(self.node, prop, self.source.base(prop))
        return self

    def goes(self, went: dict) -> bool:
        """Whether what follows is all replaced."""
        return self.by in went if isinstance(self.by, int) else not self.by.isdisjoint(whole(went))

    def get_family(self) -> list:
        return [self]

    def __repr__(self):
        return f"what the group of {self.h!r} follows"


class Lines:
    """What lines after a play gave something to go by, each from when it is taken."""

    def __init__(self):
        self.of: dict[int, list] = {}  # id of a node -> `(the line, what `together.follows` noted of it)`

    def take(self, item) -> None:
        for _, n, prop, _, _ in item._sets if isinstance(item, Follows) else ():
            if prop in PLACING and all(x is not item for x, _ in self.of.get(id(n), ())):
                self.of.setdefault(id(n), []).append((item, item._notes.get(id(n), (0,))))

    def noted(self, n: Node, h) -> frozenset:
        """What was noted of each follow that places `n`, which draws `h`."""
        base = vars(h).get("_follows", (0,)) if is_live(*_placing(n)) else ()
        return frozenset((*base, *(note for _, notes in self.of.get(id(n), ()) for note in notes)))

    def exprs(self, n: Node) -> list:
        """What says where `n` stands."""
        return [e for es in self.ways(n).values() for e in es]

    def now(self, n: Node, prop: str, begun) -> tuple:
        """What says `n`'s `prop` once the lines have been taken of which `begun` says so."""
        said = n.base(prop)
        for item, _ in self.of.get(id(n), ()):
            said = next((value for _, x, name, value, _ in item._sets if x is n and name == prop and begun(item)), said)
        return tuple(v.by if isinstance(v, From) else v for v in (said if isinstance(said, tuple) else (said,)))

    def ways(self, n: Node) -> dict:
        """`{(property, component): what says it}`."""
        out: dict[tuple, list] = {}
        its = [(prop, n.base(prop)) for prop in PLACING]
        its += [(prop, value) for item, _ in self.of.get(id(n), ()) for _, x, prop, value, _ in item._sets if x is n and prop in PLACING]
        for prop, value in its:
            for i, v in enumerate(value if isinstance(value, tuple) else (value,)):
                if is_expr(v := v.by if isinstance(v, From) else v):
                    out.setdefault((prop, i), []).append(v)
        return out


def lead(h, went: dict, lines: Lines) -> Lead | None:
    """What has `h`, which draws and goes, stand by a value with the rest of its group or its layout; None where nothing does.
    `went`: all that goes, by its id."""
    n, up, inside = h.node, h.node.parent, []
    while isinstance(up, _Container):
        if id(owner := getattr(up, "_palladion_owner", None)) not in went and (is_live(*_placing(up)) or id(up) in lines.of):
            inside.append((up, id(owner)))
        up = up.parent
    drawn_in = None if up is None or up.parent is None else getattr(up, "_palladion_owner", None)
    noted = lines.noted(n, h)
    by = noted - {0} - whole(went)
    if drawn_in is not None and inside or not by and not inside:
        return None
    if drawn_in is not None:
        return Lead(h, n, by, f"it is in {drawn_in!r}, which is drawn as one: have that follow it")
    if len(inside) > 1 or inside and (noted or isinstance(inside[0][0].parent, _Container)) or by and by != noted:
        return Lead(h, n, by, "something else says where it stands too, beside that")
    return Lead(h, *inside[0]) if inside else Lead(h, n, by)


def comers(change, went: dict) -> list[tuple]:
    """`(what comes, what draws and goes in its place)` of a change; `went`: all that goes, by its id."""
    out: dict[int, tuple] = {}
    for s, t in change.went:
        if s.node is not None:
            out.setdefault(id(t), (t, []))[1].append(s)
    for ids, _, t in change.several:
        its = [went[i] for i in ids if i in went] if id(t) not in out else []  # the parts of what goes as one
        held = {id(x.node) for x in its}
        out.setdefault(id(t), (t, []))[1].extend(x for x in its if not _held(x.node.parent, held))
    return list(out.values())


def _held(n: Node | None, by: set) -> bool:
    while n is not None and id(n) not in by:
        n = n.parent
    return n is not None


def whole(went: dict) -> frozenset:
    """What was noted of the groups that go as a whole."""
    return frozenset(note for x in went.values() if x.node is None for note in vars(x).get("_follows", ()))


def goes_by(nodes=(), exprs=(), *, said=None, hands=None, stands=None) -> tuple[dict, bool]:
    """All that says where `nodes` stand and what `exprs` are, to the end, by its id: what holds each, what each follows, all that is
    read of that, and what each goes along with; and whether time does. `said(n)`: what says the place of `n` (None: as it was
    given); `hands(n)`: the nodes with which it goes along; `stands(r)`: those of which the read `r` is."""
    from .presence import _read_targets, _stated_exprs, _subtree

    by_time, out, looks, nodes, exprs = False, {}, set(), list(nodes), list(exprs)

    def leaf(e):
        nonlocal by_time
        by_time = by_time or e.op == X.Op.Time

    while nodes or exprs:
        X.replace_leaves(tuple(exprs), leaf)
        read = {id(n): n for r in _read_targets(exprs) if not r.captured for top in (stands(r) if stands else [r.node])
                for n in _subtree(top) if id(n) not in looks}
        looks |= read.keys()
        exprs = []
        for n in read.values():
            place = {id(e) for e in _said(n)}
            exprs += [e for e in _stated_exprs(n) if id(e) not in place]
        new = {id(x): x for n in (*nodes, *read.values()) for x in above(n) if id(x) not in out}
        out |= new
        exprs += [e for x in new.values() for e in (said or _said)(x)]
        nodes = [n for x in new.values() for n in hands(x) if id(n) not in out] if hands else []
    return out, by_time


def above(n: Node) -> list[Node]:
    """`n` and the nodes that hold it, the scene's root left out."""
    out = []
    while n is not None and not _is_root(n):
        out.append(n)
        n = n.parent
    return out


def _said(n: Node) -> list:
    return [e for prop, es in n.authored_exprs() if prop in PLACING for e in es]


def _placing(n: Node) -> list:
    return [v for b in map(n.base, PLACING) for v in (b if isinstance(b, tuple) else (b,))]


__all__ = ["Lead", "Lines", "above", "comers", "goes_by", "lead"]
