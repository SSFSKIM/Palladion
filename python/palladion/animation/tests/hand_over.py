"""The kernel's hand-over question, asked by a test (C3 V5).

V3's kernel asks `_prepare()` of every timeline item at the hand-over, after the tree
settles and before any clip is written; the kernel of this base does not ask it yet,
and an animation that asks it itself while clips are written cannot read a node an
earlier leaf has animated. A test of a sequence on one object asks it here first, as
that kernel will; once it does, asking twice only prepares again.
"""

from __future__ import annotations


def hand_over(scene) -> None:
    for item in scene._timeline_items():
        prepare = getattr(item, "_prepare", None)
        if prepare is not None:
            prepare()
