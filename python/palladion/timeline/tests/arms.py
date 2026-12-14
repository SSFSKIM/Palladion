"""The arms of presence, for tests (C3 AD17): a scene's wire drawn by the default, the
model's arm (`MODEL`, stage C: a scene the model decides is drawn by it, a stop by the tree's
presence); by the tree's presence with the model's verdicts computed (`TREE`, the default before
stage C); or by the tree's alone with the model never run (`TREE_ONLY`), so a wrong picture can
be bisected to the arm that drew it.
"""

from __future__ import annotations

from palladion.timeline import listpresence as LP

MODEL = LP.MODEL
TREE = LP.TREE
TREE_ONLY = LP.TREE_ONLY


def wire(scene, arm=None) -> bytes:
    """The scene's wire drawn by `arm` (None: the default, the model's arm)."""
    return scene._to_wire(arm)


__all__ = ["MODEL", "TREE", "TREE_ONLY", "wire"]
