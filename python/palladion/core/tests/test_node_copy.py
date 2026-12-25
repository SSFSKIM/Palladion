"""`Node.copy()`: a detached copy of a node and its subtree (Manim's `mob.copy()`)."""

from __future__ import annotations

import numpy as np

from palladion import expr as E
from palladion.core import Group, Path, Scene, Tracker
from palladion.core import nodes as N
from palladion.core.tests.test_compiling import SQUARE, every_node_class, one_of
from palladion.mobject.own_time import Word


def same(a, b) -> bool:
    """Equal values, compared through tuples, lists and arrays."""
    if isinstance(a, np.ndarray):
        return isinstance(b, np.ndarray) and a.dtype == b.dtype and np.array_equal(a, b)
    if isinstance(a, (tuple, list)):
        return type(a) is type(b) and len(a) == len(b) and all(same(x, y) for x, y in zip(a, b))
    if isinstance(a, dict):
        return type(b) is dict and a.keys() == b.keys() and all(same(a[k], b[k]) for k in a)
    return a is b or a == b


def aliased(a, b) -> bool:
    """Whether a container of `a`, or the storage of an array that can be written to, is shared with `b`."""
    if isinstance(a, np.ndarray):
        return a.flags.writeable and np.shares_memory(a, b)
    if isinstance(a, (list, dict, set)):
        return a is b or (isinstance(a, list) and any(aliased(x, y) for x, y in zip(a, b)))
    if type(a) is tuple:
        return any(aliased(x, y) for x, y in zip(a, b))
    return False


def instances(cls):
    yield one_of(cls)
    if cls is N.Surface:  # its other form: a mesh of arrays
        yield N.Surface(positions=[(0, 0, 0), (1, 0, 0), (0, 1, 0)], indices=[(0, 1, 2)])


def test_every_node_class_copies_its_state_without_sharing_a_container() -> None:
    for cls in every_node_class():
        for n in instances(cls):
            n.key = "k"
            n.opacity = 0.5
            c = n.copy()
            assert type(c) is cls and c is not n
            assert c.key is None and c.parent is None and c._clips == [] and len(c.children) == len(n.children)
            skip = {"key", "site", "parent", "children", "_clips"}
            if cls is Word:  # goes on from what it was copied from
                assert c.like is n and c.me is c
                skip |= {"like", "me", "at"}
            for k, v in vars(n).items():
                if k in skip:
                    continue
                w = vars(c)[k]
                assert same(v, w), (cls.__name__, k)
                assert not aliased(v, w), (cls.__name__, k)
            assert c.base("opacity") == 0.5


def test_a_dash_pattern_is_not_shared_mutably() -> None:
    d = N.Dash(pattern=[0.1, 0.2])
    assert d.pattern == (0.1, 0.2)
    p = Path(*SQUARE, dash=d)
    assert p.copy().dash.pattern == (0.1, 0.2)


def test_a_subtree_copies_in_order_with_no_keys_and_no_clips() -> None:
    s = Scene(fps=30)
    a = s.beat(1)
    p, q = Path(*SQUARE, key="p"), Path(*SQUARE, key="q")
    g = Group(p, Group(q, key="inner"), key="g")
    s.add(g)
    p.translation = (1.0, 2.0, 0.0)
    p.tween("opacity", to=0.0, during=a)
    t = E.time()
    q.opacity = t * 0.1
    c = g.copy()
    assert [type(x) for x in c.children] == [Path, Group] and c.children[0].parent is c
    assert c.children[1].children[0].parent is c.children[1]
    every = [c, *c.children, *c.children[1].children]
    assert all(x.key is None and x._clips == [] for x in every)
    assert c.children[0].base("translation") == (1.0, 2.0, 0.0)
    assert c.children[1].children[0].base("opacity") is q.base("opacity")  # an Expr is shared
    # Detached: it can be added anywhere, the original is untouched.
    assert g.parent is s.root and len(p._clips) == 1
    s.add(c)
    s.to_wire()


def test_a_tracker_copies_its_value() -> None:
    t = Tracker(key="t")
    t.value = (3.0, 4.0)
    assert t.copy().base("value") == t.base("value")


def test_a_deep_chain_copies_without_recursion() -> None:
    root = Group()
    n = root
    for _ in range(5000):
        child = Group()
        n.add(child)
        n = child
    c = root.copy()
    depth = 0
    while c.children:
        c = c.children[0]
        depth += 1
    assert depth == 5000


def test_copying_changes_nothing_a_scene_emits_and_a_failed_block_leaves_no_copy() -> None:
    import pytest

    s = Scene(fps=30)
    a = s.beat(1)
    s.timeline = a
    g = Group(Path(*SQUARE), key="g")
    s.add(g)
    g.opacity = 0.5
    before = s.to_wire()
    g.copy()  # made, never added
    assert s.to_wire() == before

    class Boom(Exception):
        pass

    with pytest.raises(Boom):
        with s.compiling():
            s.add(g.copy())
            raise Boom()
    assert s.to_wire() == before


def test_a_copy_is_an_unkeyed_node_of_the_original_type() -> None:
    # Its NodeId comes at build from where it is attached (FD5): the type name, kept,
    # and its ordinal among unkeyed same-typed siblings; an earlier keyed or other-typed
    # sibling does not move it.
    p = Path(*SQUARE, key="p", type_name="Square")
    c = p.copy()
    assert c.key is None and c.type_name == "Square"


def test_stdlib_deepcopy_of_a_bare_node_keeps_its_graph_and_keys() -> None:
    import copy

    child = Path(*SQUARE, key="child")
    root = Group(child, key="root")
    copied, parent = copy.deepcopy([child, root])
    assert copied is not child and parent is not root
    assert copied.parent is parent and parent.children == [copied]
    assert (copied.key, parent.key) == ("child", "root")


def test_a_capture_keeps_selected_clips_without_sharing_mutable_records() -> None:
    scene, node = Scene(), Path(*SQUARE)
    early, cut = scene.beat(1), scene.beat(0)
    first = node.tween("scale", to=2., during=early)
    node.tween("scale", to=3., during=cut)
    copy = Group(node).copy(keep_clip=lambda clip: clip.interval is not cut)
    held, = copy.children[0].clips()
    assert held.interval is early and held.end == first.end
    held.release = True
    assert not first.release
