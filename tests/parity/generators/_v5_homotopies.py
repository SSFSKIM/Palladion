"""Homotopies the warp goldens pass (`v5_movement_warp.py`) and the tests trace: functions
`(x, y, z, t) -> (x', y', z')` written with numpy's functions on their arguments, so the
same function runs on Manim's floats and traces on Palladion's expressions. Composed
for the mechanism, nothing more."""

import numpy as np


def shear(x, y, z, t):
    """Affine: carried and mapped handles agree."""
    return (x + 0.6 * t * y, y, z)


def bend(x, y, z, t):
    """Nonlinear: a straight segment bends."""
    return (x + 0.25 * t * y * y, y + 0.4 * t * np.sin(2 * x), z)


def swirl(x, y, z, t):
    """A turn by an angle that falls off with the distance from the origin."""
    a = 0.8 * t * np.exp(-(x * x + y * y))
    c, s = np.cos(a), np.sin(a)
    return (c * x - s * y, s * x + c * y, z)


def wave(x, y, z, t):
    """Manim's docstring example, branching on t: a function no trace can hold."""
    if t <= 0.25:
        return (x, y + t / 0.25 * 0.2 * np.sin(x), z)
    return (x, y + 0.2 * np.sin(x + 10 * (t - 0.25) / 0.75), z)


def lift(x, y, z, t):
    """Moves z: out of a 2D node's plane."""
    return (x, y, z + t)


FUNCTIONS = {"shear": shear, "bend": bend, "swirl": swirl, "wave": wave, "lift": lift}


def namespace() -> dict:
    """`homotopy_<name>()` for each, as a program's step names a class."""
    return {f"homotopy_{k}": (lambda f=f: f) for k, f in FUNCTIONS.items()}
