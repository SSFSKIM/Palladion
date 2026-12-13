"""The arms of presence, for tests (C3 AD17, stage A): a scene's wire drawn by the tree's
presence (the default, `to_wire`), by the tree's alone with the model never run
(`listpresence.TREE_ONLY`), or by the scene-list model's arm (`MODEL`), so a wrong picture
can be bisected to the arm that drew it. Nothing outside the tests reaches the model's arm.

The model's arm writes its paint order through presence's order writer
(`PresenceMixin.write_model_order`, stage B': each top node's place in the model's order as its
`paint_rank`), the writer stage C selects by default.
"""

from __future__ import annotations

from palladion.timeline import listpresence as LP

TREE_ONLY = LP.TREE_ONLY


class _Model:
    """The model's arm, with presence's order writer."""

    def write_order(self, compiler, order) -> None:
        compiler.write_model_order(order)

    def __repr__(self) -> str:
        return "MODEL"


MODEL = _Model()


def wire(scene, arm=None) -> bytes:
    """The scene's wire drawn by `arm` (None: the default)."""
    return scene._to_wire(arm)


__all__ = ["MODEL", "TREE_ONLY", "wire"]
