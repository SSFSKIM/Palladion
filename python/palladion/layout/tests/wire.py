"""Reading an emitted package for the layout tests: nodes by key, what each node states as
an item, and the declared layout poses with their sets, decoded to member names."""

from __future__ import annotations

from dataclasses import dataclass

from palladion.core import nodes as N
from palladion.ir import container
from palladion.ir import schema_fb as fb

NONE = 0xFFFFFFFF
FLICKS = 705_600_000
_STATES = {fb.LayoutState.FlexContainer: (fb.FlexContainer, "FlexContainer"),
           fb.LayoutState.GridContainer: (fb.GridContainer, "GridContainer"),
           fb.LayoutState.LayoutItem: (fb.LayoutItem, "LayoutItem")}


def _camel(member: str) -> str:
    return "".join(w.capitalize() for w in member.split("_"))


def _as(cls, table):
    out = cls()
    out.Init(table.Bytes, table.Pos)
    return out


def _value(union_type: int, table):
    if table is None:
        return None
    if union_type == fb.Value.Constant:
        c = _as(fb.Constant, table)
        v = [c.Values(i) for i in range(c.ValuesLength())]
        return v[0] if len(v) == 1 else tuple(v)
    return "expr"


def _member(table, cls_name: str, member: str):
    kind = N.LAYOUT_TABLES[cls_name][member][0]
    name = _camel(member)
    if kind == "value":
        return _value(getattr(table, name + "Type")(), getattr(table, name)())
    if kind == "tracks":
        if getattr(table, name + "IsNone")():
            return None
        return tuple((getattr(table, name)(i).Sizing(), getattr(table, name)(i).Value())
                     for i in range(getattr(table, name + "Length")()))
    if kind == "strings":
        if getattr(table, name + "IsNone")():
            return None
        return tuple(getattr(table, name)(i).decode() for i in range(getattr(table, name + "Length")()))
    v = getattr(table, name)()
    return v.decode() if isinstance(v, bytes) else v


def _present(table, member: str, cls_name: str) -> bool:
    return table._tab.Offset(4 + 2 * N.field_id(cls_name, member)) != 0


def members(table, cls_name: str, only=None) -> dict:
    """The members `table` writes (or those `only` names), by name."""
    names = only if only is not None else [m for m in N.LAYOUT_TABLES[cls_name] if _present(table, m, cls_name)]
    return {m: _member(table, cls_name, m) for m in names}


@dataclass
class Pose:
    container: str
    interval: int
    rate: int
    sets: dict  # key of the node -> {member: value}, the members `fields` names (None: absent)
    line: int


class Package:
    def __init__(self, wire: bytes):
        self.pkg = fb.ScenePackage.GetRootAs(container.read(wire).ir, 0)
        self.comp = c = self.pkg.Composition()
        self.keys = [(c.Nodes(i).Key() or b"").decode() for i in range(c.NodesLength())]
        t = c.Timing()
        self.labels = [(t.Intervals(i).Label() or b"").decode() for i in range(t.IntervalsLength())]
        self.lengths = [t.Intervals(i).Preferred() for i in range(t.IntervalsLength())]

    def index(self, key: str) -> int:
        return self.keys.index(key)

    def times(self) -> list[tuple[float, float] | None]:
        """Each interval's solved (start, end) in seconds, read from the timing tree, for a
        timing whose solve is the tree itself: every leaf rigid (min = max), and every
        constraint pins an off-tree leaf of no length to an edge, so nothing holds a group
        (a Sequential runs its children back to back, a Parallel starts them together, and
        a group ends at its named child's end, `package.fbs`). None for an interval off the
        tree. Refuses a timing it does not model."""
        t = self.comp.Timing()
        ivs = [t.Intervals(i) for i in range(t.IntervalsLength())]
        out: list = [None] * len(ivs)

        def kids(i):
            return [] if ivs[i].ChildrenIsNone() else ivs[i].ChildrenAsNumpy().tolist()

        def place(i, start) -> int:
            iv, at = ivs[i], start
            if iv.Group() == fb.IntervalGroup.Leaf:
                if iv.Min() != iv.Max():
                    raise NotImplementedError(f"interval {i} is elastic: its end is the solver's")
                at = start + iv.Preferred()
            elif iv.Group() == fb.IntervalGroup.Sequential:
                for k in kids(i):
                    at = place(k, at)
            else:
                at = max((place(k, start) for k in kids(i)), default=start)
            out[i] = (start / FLICKS, at / FLICKS)
            return at

        place(t.Root(), 0)
        for j in range(t.ConstraintsLength()):
            b = t.Constraints(j).B()
            if b.Kind() != fb.TimeAnchorKind.IntervalStart or out[b.Index()] is not None or ivs[b.Index()].Max() != 0:
                raise NotImplementedError(f"constraint {j} may hold a group: its times are the solver's")
        return out

    def children(self, key: str) -> list[str]:
        i = self.index(key)
        return [self.keys[j] for j in range(len(self.keys)) if self.comp.Nodes(j).Parent() == i]

    def item(self, key: str) -> dict | None:
        """What the node states as an item, by name; None when it writes no LayoutItem."""
        t = self.comp.Nodes(self.index(key)).LayoutItem()
        return None if t is None else members(t, "LayoutItem")

    def container(self, key: str) -> dict:
        n = self.comp.Nodes(self.index(key))
        cls_name = "FlexContainer" if n.KindType() == fb.NodeKind.FlexContainer else "GridContainer"
        return members(_as(getattr(fb, cls_name), n.Kind()), cls_name)

    def poses(self) -> list[Pose]:
        out = []
        for i in range(self.comp.LayoutPosesLength()):
            p = self.comp.LayoutPoses(i)
            sets = {}
            for j in range(p.SetsLength()):
                s = p.Sets(j)
                cls, cls_name = _STATES[s.StateType()]
                ids = s.FieldsAsNumpy().tolist() if not s.FieldsIsNone() else []
                by_id = {N.field_id(cls_name, m): m for m in N.LAYOUT_TABLES[cls_name]}
                sets[self.keys[s.Node()]] = members(_as(cls, s.State()), cls_name, [by_id[f] for f in ids])
            out.append(Pose(self.keys[p.Container()], p.Interval(), p.Rate(), sets, p.Provenance().Line()))
        return out

    def flow(self, key: str, poses: int | None = None, *, applied=None) -> list[str]:
        """The flow of container `key` as Z6's state rule gives it: the base, then the first
        `poses` of its poses (all when None) applied in declaration order, or those whose
        indices `applied` lists in that order (the order of their solved ends); items in the
        flow by `order`, then node order."""
        items = self.children(key)
        state = {k: dict(self.item(k) or {}) for k in items}
        mine = [q for q in self.poses() if q.container == key]
        for q in (mine[:poses] if applied is None else [mine[i] for i in applied]):
            for k, m in q.sets.items():
                if k in state:
                    state[k].update(m)
        on = [k for k in items if state[k].get("in_flow", True)]
        return sorted(on, key=lambda k: (state[k].get("order", 0), items.index(k)))

    def raw_sets(self, pose: int) -> list[tuple[str, list[int], list[int]]]:
        """Pose `pose`'s sets as the package holds them: (the node's key, `fields` as written,
        the slots its state table writes)."""
        p = self.comp.LayoutPoses(pose)
        out = []
        for j in range(p.SetsLength()):
            s = p.Sets(j)
            cls, _ = _STATES[s.StateType()]
            state = _as(cls, s.State())
            slots = [k for k in range(24) if state._tab.Offset(4 + 2 * k) != 0]
            out.append((self.keys[s.Node()], s.FieldsAsNumpy().tolist(), slots))
        return out

    def anchor(self, interval: int) -> tuple[str, str]:
        """What a presence step's interval starts at: ("start" or "end", the label of the
        interval whose edge it is), from the timing's constraints."""
        t = self.comp.Timing()
        for i in range(t.ConstraintsLength()):
            c = t.Constraints(i)
            b = c.B()
            if b.Kind() == fb.TimeAnchorKind.IntervalStart and b.Index() == interval:
                a = c.A()
                which = {fb.TimeAnchorKind.IntervalStart: "start", fb.TimeAnchorKind.IntervalEnd: "end"}[a.Kind()]
                return which, self.labels[a.Index()]
        raise KeyError(interval)
