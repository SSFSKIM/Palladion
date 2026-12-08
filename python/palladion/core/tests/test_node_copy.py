"""`Node.copy()`: a detached copy of a node and its subtree (Manim's `mob.copy()`)."""

from __future__ import annotations

import numpy as np

from palladion import expr as E
from palladion.core import Group, Path, Scene, Tracker
from palladion.core import nodes as N
from palladion.core.tests.test_compiling import SQUARE, every_node_class, one_of


def aliased(a, b) -> bool:
    """Whether a container or array of `a` is the same object in `b`."""
    if isinstance(a, (list, dict, set, np.ndarray)):
        return a is b
    if type(a) is tuple and type(b) is tuple and len(a) == len(b):
        return any(aliased(x, y) for x, y in zip(a, b))
    return False


def test_every_node_class_copies_its_state_without_sharing_a_container() -> None:
    for cls in every_node_class():
        n = one_of(cls)
        n.key = "k"
        n.opacity = 0.5
        c = n.copy()
        assert type(c) is cls and c is not n
        assert c.key is None and c.parent is None and c._clips == [] and c.children == []
        skip = {"key", "site", "parent", "children", "_clips"}
        for k, v in vars(n).items():
            if k in skip:
                continue
            w = vars(c)[k]
            if isinstance(v, np.ndarray):
                assert np.array_equal(v, w) and v is not w, (cls.__name__, k)
            else:
                assert v == w or (isinstance(v, tuple) and len(v) == len(w)), (cls.__name__, k)
                assert not aliased(v, w), (cls.__name__, k)
        assert c.base("opacity") == 0.5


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
