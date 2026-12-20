"""Native scenes use structural presence (TREE_ONLY). TREE computes
historical verdicts alongside it; MODEL lets that replay draw the scene
when it can. Tests compare all three to isolate a placement difference.
"""

from __future__ import annotations

from palladion.timeline import listpresence as LP

MODEL = LP.MODEL
TREE = LP.TREE
TREE_ONLY = LP.TREE_ONLY


def wire(scene, arm=None) -> bytes:
    """The scene's wire drawn by `arm` (None: the default for that clock)."""
    return scene._to_wire(arm)


__all__ = ["MODEL", "TREE", "TREE_ONLY", "wire"]
