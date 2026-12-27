"""Lines that a shader draws in the space of another thing go along with it (`P.ShaderRows(frame=actor)`, `P.Lines(ink)`).

What the shader gives lies in the thing's own coordinates. The lines are an object of their own all the same: they come and go
by themselves, and stand in the scene whether or not the thing is seen; a mesh whose points the shader reads has to be drawn all the
same. So they are no part of it. When the timeline is compiled (`place`), as for what a hand holds (`figures.holding`), they are laid
into groups that stand as the thing and all that it lies in do, one for each, which read place, turn, lean and size as those are at
every moment. Nothing is taken apart into a place, a turn and a size again, so a turned thing in a stretched one leans as it does. The
lines' own place, turn and size are inside of that. Lines may go along with lines, which are laid before them, in whatever order the
scene has the two.

An edit of a group that holds both moves the thing, and the lines by it (`left_out`). A copy of both is of its own (`makers`, `copied`):
its lines are made by a shader with controls of its own, from the copies of what they were made from."""

from __future__ import annotations

from graphlib import CycleError, TopologicalSorter

from palladion.core import PLACING, Group, Node, Shader
from palladion.core.scene import SceneInvalid
from palladion.core.tables import Copies, Lines
from palladion.ir import schema_fb as fb

ANY = [False]  # whether this process has made any `ShaderRows`: one that has none pays nothing
_FOR = "_stands_for"  # of a node of the script's shadows: the node of the object that it is one of


def maker_of(node) -> Shader | None:
    """The shader that makes the points of `node`, where that says in whose space they are."""
    if not isinstance(node, Lines):
        return None
    return next((m for m in node.table.makers() if isinstance(m, Shader) and m.data_row and m.frame is not None), None)


def _up(node) -> list[Node]:
    """`node` and all that it lies in, outermost last."""
    out = []
    while node is not None:
        out.append(node)
        node = node.parent
    return out


def _carriers(frame: Node) -> list[Node]:
    """What takes lines along that go along with `frame`: that and all it lies in, and of lines among those what they go along with."""
    out, todo = {}, [frame]
    while todo:
        for n in _up(todo.pop()):
            if id(n) in out:
                break
            out[id(n)] = n
            if (m := maker_of(n)) is not None:
                todo.append(m.frame)
    return list(out.values())


def left_out(family: list) -> frozenset:
    """The ids of the lines that go along with others of `family`, the handles that an edit or a read of an object reaches: it is
    made without them, for they come with those, and where they are only the frame knows."""
    lines = [(h, m) for h in family if (m := maker_of(h.node)) is not None]
    ids = {id(vars(h.node).get(_FOR, h.node)) for h in family if h.node is not None} if lines else set()
    return frozenset(id(h) for h, m in lines if any(id(n) in ids for n in _carriers(m.frame) if n is not h.node))


# -- in the film -------------------------------------------------------------------------------------------------------------------
def _placed(n: Node) -> list[str]:
    """What of a node's transform is said of it, once or by the timeline."""
    said = {c.prop.name for c in n.clips()} | n.stated_properties().keys()
    return [p for p in PLACING if p in said]


def _named(n: Node) -> str:
    return n.type_name if n.key is None else f"{n.type_name} {n.key!r}"


def _otherwise(n: Node) -> str | None:
    """By what `n` stands somewhere other than its own transform and those above it say."""
    if n.avoid is not None:
        return "goes out of the way of others"
    if n.parent is not None and n.parent.KIND in (fb.NodeKind.FlexContainer, fb.NodeKind.GridContainer):
        return "is placed by a layout"
    if n.world or n.embedding == Node.EMBEDDINGS["planar_in_world"]:
        return "is a drawing that stands in the world"
    return "is drawn many times" if isinstance(n, Copies) else None


def place(compiler) -> None:
    """Lays the lines of the scene in groups that stand as what they go along with, for one compile, every clip being written."""
    if not ANY[0]:
        return
    root, stack, found = compiler.core.root, [compiler.core.root], []
    while stack:
        n = stack.pop()
        stack.extend(n.children)
        if (m := maker_of(n)) is not None and _up(m.frame)[-1] is root:  # else the wire says that it is not in the scene
            found.append((n, m.frame))
    for lines, frame in _in_order(found):
        _lay(compiler.core, lines, frame)


def _refuse(lines: Lines, frame: Node, why: str):
    raise SceneInvalid(f"{_named(lines)} goes along with {_named(frame)}, {why}", lines.site)


def _in_order(found: list) -> list:
    """Each of `found`, lines and what they go along with, after the lines that take it somewhere: those among what it goes along
    with and what it lies in. The others stay in the order they have."""
    at, after = {id(lines): k for k, (lines, _) in enumerate(found)}, {}
    for k, (lines, frame) in enumerate(found):
        over = _up(frame)
        if any(n is lines for n in over):
            _refuse(lines, frame, "which lies in it: add the two to the scene side by side")
        after[k] = dict.fromkeys(at[id(n)] for n in (*over, *_up(lines.parent)) if id(n) in at)
    try:
        return [found[k] for k in TopologicalSorter(after).static_order()]
    except CycleError as e:
        ring = [found[k] for k in e.args[1][:0:-1]]  # each goes by the next one
        _refuse(*ring[0], "and they go in a circle, each by where the next one is: " + ", ".join(_named(lines) for lines, _ in ring) +
                ". Add them to the scene side by side, and make the rows of one with another frame=")


def _lay(core, lines: Lines, frame: Node) -> None:
    def refuse(why: str):
        _refuse(lines, frame, why)

    over, around = _up(frame), _up(lines.parent)
    held = {id(n) for n in around}
    way = [n for n in over if id(n) not in held][::-1]  # what holds the thing and not the lines, outermost first
    both = next(id(n) for n in over if id(n) in held)
    for n in around:  # what holds the lines and not the thing
        if id(n) == both:
            break
        if (placed := _placed(n)) or _otherwise(n):
            refuse(f"and lies in {_named(n)} besides, which " + (f"has a {placed[0]} of its own" if placed else _otherwise(n)) +
                   f": add it to the scene, or to what holds {_named(frame)}; or make the rows with frame= {_named(n)}")
    for n in way:
        if (why := _otherwise(n)) is not None:
            refuse(f"and {'that' if n is frame else _named(n) + ', which holds that,'} {why}: only the build knows where that is")
    parent, inner = lines.parent, lines
    for n in reversed(way):
        if not (props := _placed(n)):
            continue
        g = Group(type_name="Goes along")
        g.site = lines.site
        core.enroll(g)
        for p in props:
            size = len(v) if isinstance(v := n.base(p), tuple) else 1
            read = tuple(n.read(p, k) for k in range(size))
            setattr(g, p, read if size > 1 else read[0])
        if inner is not lines:
            inner.parent = g
            g.children.append(inner)
        inner = g
        if len(g.children) == 0:
            innermost = g
    if inner is lines:
        return
    parent.children[[n is lines for n in parent.children].index(True)] = inner
    inner.parent = parent
    innermost.children.append(lines)
    lines.parent = innermost


# -- in a copy ---------------------------------------------------------------------------------------------------------------------
def node_copied(node: Node, new: Node, shadow: bool) -> None:
    """A shadow stands for what it is copied from, whose lines are made from that; a copy for nothing but itself."""
    if shadow:
        new.__dict__[_FOR] = node.__dict__.get(_FOR, node)
    else:
        new.__dict__.pop(_FOR, None)


def _sources(maker: Shader) -> list[Node]:
    return [*maker.points.values(), *([] if maker.frame is None else [maker.frame])]


def makers(family: list) -> list:
    """Of the lines among `family`, handles that are copied together, the shaders that make them from others of those: they are
    copied too. Lines that are copied by themselves go on being made as they were."""
    if not ANY[0]:
        return []
    ids = {id(h.node) for h in family if h.node is not None}
    out = {}
    for h in family:
        rows = h.__dict__.get("rows") if isinstance(h.node, Lines) else None
        if isinstance(maker := getattr(rows, "node", None), Shader) and any(
                not ids.isdisjoint(id(n) for n in _up(s) if n is not h.node) for s in _sources(maker)):
            out[id(rows)] = rows
    return list(out.values())


def _copy_of(n: Node, memo: dict) -> Node:
    """What the copies have for `n`: its own, or that in the same place of what holds it; else `n`."""
    way, at = [], n
    while not isinstance(new := memo.get(id(at)), Node):
        if at.parent is None:
            return n
        way.append([c is at for c in at.parent.children].index(True))
        at = at.parent
    if new is at:
        return n
    for k in reversed(way):
        new = new.children[k] if k < len(new.children) else None
        if new is None:
            break
    if type(new) is not type(n) or new.type_name != n.type_name:
        raise ValueError(f"copy(): the copy has nothing for {_named(n)}, which lines that are copied with it are made from: copy the "
                         "lines by themselves, or make new ones for the copy")
    return new


def copied(memo: dict) -> None:
    """The shaders among the copies that make lines read the copies of what the first ones read, where those were copied with
    them, and the lines run through what those make."""
    if not ANY[0]:
        return
    from .handle import Mobject

    for new in {id(v): v for v in memo.values()}.values():
        if isinstance(new, Shader) and new.data_row:
            new.points = {k: _copy_of(n, memo) for k, n in new.points.items()}
            new.frame = None if new.frame is None else _copy_of(new.frame, memo)
        elif isinstance(new, Mobject) and isinstance(new.node, Lines) and isinstance(getattr(rows := new.__dict__.get("rows"), "node", None), Shader):
            rows = new.rows = memo.get(id(rows), rows)
            new.node.table = rows.rows.table


def refuse_parted(memo: dict) -> None:
    """Refuses a `copy.deepcopy` that copies such lines and what they are made from one after the other: the lines would stay with
    the first."""
    for new in {id(v): v for v in memo.values()}.values():
        node = getattr(new, "node", None)
        for m in node.table.makers() if isinstance(node, Lines) else ():
            if isinstance(m, Shader) and m.data_row and any(_copy_of(s, memo) is not s for s in _sources(m)):
                raise ValueError(f"copy.deepcopy(): {new!r} and what it is made from are copied one by one, and it would go on being made "
                                 "from the first: copy the two as one object, `P.Group(thing, lines).copy()`")


__all__ = ["ANY", "copied", "left_out", "maker_of", "makers", "node_copied", "place", "refuse_parted"]
