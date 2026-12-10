"""The generators' functions for M4's warp goldens (`_v5_warps.py`, `_v5_homotopies.py`),
loaded from the parity tree as the program namespace gives them to Manim."""

from __future__ import annotations

import importlib.util

from . import golden


def _load(stem: str):
    spec = importlib.util.spec_from_file_location(stem, golden.PARITY / "generators" / f"{stem}.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


W = _load("_v5_warps")
H = _load("_v5_homotopies")


def namespace() -> dict:
    return {**H.namespace(), **W.namespace()}
