"""What the composed set owes (C3 composite, "Parity registration"): the registered
scenes whose script waits only for names that are now on trunk.

`composed_palladion.WAITS` gives each unwritten scene what it waits for. A name is a
name of `from palladion import *`, or `Scene(<parameter>)`; a milestone in angle
brackets has no name yet and keeps its scene unowed until it is replaced by one. Another
lane's landing brings the names, so a debt is reported, not failed, except on V10's own
line (`test_composed.py`)."""
from __future__ import annotations

import inspect

import palladion

import composed_palladion


def on_trunk(name: str) -> bool | None:
    """Whether trunk has `name`; None for a milestone with no name to check."""
    if name.startswith("<"):
        return None
    if name.startswith("Scene(") and name.endswith(")"):
        return name[len("Scene("):-1] in inspect.signature(palladion.Scene).parameters
    return hasattr(palladion, name)


def owed() -> dict[str, tuple[str, ...]]:
    """Each scene whose every awaited name is on trunk, with those names."""
    return {scene: names for scene, names in sorted(composed_palladion.WAITS.items())
            if all(on_trunk(n) for n in names)}


def report() -> list[str]:
    """The lines a run prints and a gate node keeps: what is owed, then what still waits."""
    debts = owed()
    lines = [f"parity owed: {len(debts)} of {len(composed_palladion.WAITS)} unwritten composed scenes"]
    lines += [f"  owed {scene}: {', '.join(names)} on trunk" for scene, names in debts.items()]
    for scene, names in sorted(composed_palladion.WAITS.items()):
        if scene not in debts:
            missing = [n for n in names if not on_trunk(n)]
            lines.append(f"  waits {scene}: {', '.join(missing)}")
    return lines
