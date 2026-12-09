"""What the composed set owes (C3 composite, "Parity registration"): the registered
scenes whose script waits only for names that are now on trunk.

`composed_palladion.WAITS` gives each unwritten scene what it waits for. A name is a
name of `from palladion import *`, or `Name(p, q)` where those parameters are needed
too; a milestone in angle brackets has no name yet and keeps its scene unowed until it
is replaced by one (V10 reads those by hand at each rerun). Another
lane's landing brings the names, so a debt is reported, not failed, except on V10's own
line (`test_composed.py`)."""
from __future__ import annotations

import inspect

import palladion

import composed_palladion


def on_trunk(name: str) -> bool | None:
    """Whether trunk has `name`, and every parameter it names; None for a milestone with
    no name to check. A parameter counts as there where the signature takes `**kwargs`:
    a debt reported too early is read at V10's line, one never reported is not."""
    if name.startswith("<"):
        return None
    base, _, params = name.partition("(")
    if not hasattr(palladion, base):
        return False
    if not params:
        return True
    taken = inspect.signature(getattr(palladion, base)).parameters
    if any(p.kind is inspect.Parameter.VAR_KEYWORD for p in taken.values()):
        return True
    return all(p.strip() in taken for p in params.rstrip(")").split(","))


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
