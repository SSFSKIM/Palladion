"""Every way into a held tree during a real compile goes through `Node.add`, which joins the
entrant to the transaction (`Scene.compiling`). Checked at the end of the block, before the
restore: no node has a held parent without being held itself, the condition `Scene.enroll`
refuses, so a new direct link inside the compile (one the core does not see) fails here
instead of leaving a node the restore would not give back."""

from __future__ import annotations

import pytest

import palladion
from palladion.core import nodes as N
from palladion.core import scene as core_scene
from palladion.timeline import Parallel, Scene, Sequential


def unheld_under_held(saved) -> list[str]:
    held = saved[4]
    out, seen = [], set()
    stack = [n for n, _ in saved[1]] + list(saved[3])
    while stack:
        n = stack.pop()
        if id(n) in seen:
            continue
        seen.add(id(n))
        if n.parent is not None and id(n.parent) in held and id(n) not in held:
            out.append(f"{type(n).__name__} {n.key!r} under {type(n.parent).__name__} {n.parent.key!r}")
        stack.extend(n.children)
    return out


def scene_with_membership_and_presence() -> Scene:
    """Members of a group, an introduction and a removal (presence), and a replacement whose
    target enters the scene during the compile."""
    s = Scene(fps=30)
    a, b = palladion.Square(), palladion.Circle()
    group = palladion.VGroup(a, b)
    s.add(group)
    late = palladion.Triangle()
    target = palladion.Circle().shift((2.0, 0.0, 0.0))
    s.timeline = Sequential(
        Parallel(palladion.FadeIn(late), palladion.Rotate(group, angle=1.0)),
        palladion.ReplacementTransform(a, target),
        palladion.FadeOut(b),
    )
    return s


@pytest.fixture
def checked(monkeypatch):
    found: list[list[str]] = []
    restore = core_scene.Scene._restore

    def check_then_restore(self, saved):
        found.append(unheld_under_held(saved))
        restore(self, saved)

    monkeypatch.setattr(core_scene.Scene, "_restore", check_then_restore)
    return found


def test_a_real_compile_leaves_no_node_under_a_held_one_unheld(checked) -> None:
    s = scene_with_membership_and_presence()
    first = s.to_wire()
    assert checked and checked[-1] == [], checked[-1]
    assert s.to_wire() == first


def test_the_compile_links_nodes_under_the_held_root(monkeypatch) -> None:
    """The scene exercises the links the check is about: the compile attaches nodes under
    the scene's root (presence), each of them through `Node.add`."""
    added = []
    real_add = N.Node.add

    def counting(self, *children):
        if N._JOINS:
            added.extend(children)
        return real_add(self, *children)

    monkeypatch.setattr(N.Node, "add", counting)
    scene_with_membership_and_presence().to_wire()
    assert added


def test_the_check_notices_a_link_the_core_does_not_see(checked, monkeypatch) -> None:
    """The control: a node linked under the root by direct writes during the compile, as a
    new way in that bypassed `Node.add` would, is found."""
    real_add = N.Node.add

    def add_and_link_directly(self, *children):
        out = real_add(self, *children)
        if N._JOINS and children and self.parent is None:  # the root, during the compile
            stray = N.Group(key="stray")
            stray.parent = self
            self.children.append(stray)
        return out

    monkeypatch.setattr(N.Node, "add", add_and_link_directly)
    scene_with_membership_and_presence().to_wire()
    assert checked and any("'stray'" in f for f in checked[-1]), checked
