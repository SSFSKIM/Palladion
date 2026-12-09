"""Functions the M4 warp goldens pass (`v5_movement_homotopies.py`, `v5_transform_pointwise.py`,
`v5_movement_phaseflow.py`, `v5_warp_groups.py`, `v5_warp_depth.py`)
and their tests trace: maps written with numpy's functions and Python's arithmetic on their
arguments, so the same function runs on Manim's floats and complex numbers and traces on
Palladion's expressions. Composed for the mechanism, nothing more."""

import numpy as np


# -- complex homotopies (z, t) -> w -------------------------------------------------------
def spin(z, t):
    """A turn of the plane by 0.8 t: a product with a unit complex number."""
    return z * np.exp(0.8j * t)


def blend(z, t):
    """From z to a quadratic of z: powers and sums."""
    return (1 - t) * z + t * (0.3 * z ** 2 + 0.2j)


def bulge(z, t):
    """A quotient and an exponential: z / (1 + 0.15 t z^2) + 0.1 t e^z."""
    return z / (1 + 0.15 * t * z * z) + 0.1 * t * np.exp(z)


def twist(z, t):
    """The complex sine and a real power of z (polar form)."""
    return z + 0.2 * t * np.sin(z) + 0.05 * t * z ** 1.5


def branch(z, t):
    """A branch on the time: no trace holds it."""
    return z * 2 if t > 0.5 else z


def power(z, t):
    """z^t: every point at 1 at t = 0, the origin's image 0 after (a real power of 0)."""
    return z ** t


def rise(z, t):
    """z^(1 + t): from z, the origin fixed throughout."""
    return z ** (1 + t)


# -- homotopies (x, y, z, t) -> (x', y', z') -------------------------------------------------
def offset(x, y, z, t):
    """Not the identity at t = 0: a member delayed in a group shows it from the group's start."""
    return (x + 0.25 + 0.5 * t * y, y - 0.15 + 0.3 * t * np.sin(x), z)


def sink(x, y, z, t):
    """Reads z: a point's depth moves it in its plane."""
    return (x + 0.2 * t * z, y - 0.1 * t * z * x, z)


# -- pointwise maps p -> p' ---------------------------------------------------------------
def bend(p):
    """Nonlinear: a straight segment bends."""
    return np.array([p[0] + 0.15 * p[1] ** 2, p[1] + 0.25 * np.sin(p[0]), p[2]])


def swirl(p):
    """A turn by an angle that falls off with the distance from the origin."""
    a = 0.9 * np.exp(-(p[0] * p[0] + p[1] * p[1]))
    return np.array([np.cos(a) * p[0] - np.sin(a) * p[1], np.sin(a) * p[0] + np.cos(a) * p[1], p[2]])


def lift(p):
    """Moves z: out of a 2D node's plane."""
    return np.array([p[0], p[1], p[2] + 1.0])


def toward(p):
    """For a centre: a move that depends on where the point is."""
    return np.array([0.5 * p[0] + 1.0, p[1] - 0.25 * p[0] * p[0], p[2]])


def tilt(p):
    """Reads z: a point's depth moves it in its plane."""
    return np.array([p[0] + 0.3 * p[2], p[1] + 0.1 * p[2] * p[0], p[2]])


# -- complex functions z -> w -------------------------------------------------------------
def quarter(z):
    """f(1) = 1.1i: an arc of pi/2 by the reading Manim's dead `_init_path_func` gives."""
    return 1j * z * (1 + 0.1 * z)


def squash(z):
    """f(1) = e^0.5, real: no arc by any reading."""
    return np.exp(0.5 * z) - 1 + 0.3 * z


def inverted(z):
    """A quotient: 1 / (z + 3)."""
    return 1 / (z + 3)


# -- velocity fields p -> v (PhaseFlow) ----------------------------------------------------
def current(p):
    """Nonlinear: a shear flow that bends as it goes."""
    return np.array([0.8 * np.sin(p[1]), -0.6 * p[0] + 0.2 * p[1] ** 2, 0.0])


def seep(p):
    """Reads z: the velocity grows with the point's depth."""
    return np.array([0.3 * p[2] * np.sin(p[1]), -0.2 * p[0] * p[2], 0.0])


def climb(p):
    """Moves z: out of a 2D node's plane."""
    return np.array([0.0, 0.0, 1.0])


FUNCTIONS = {"spin": spin, "blend": blend, "bulge": bulge, "twist": twist, "branch": branch,
             "power": power, "rise": rise, "offset": offset, "sink": sink,
             "bend": bend, "swirl": swirl, "lift": lift, "toward": toward, "tilt": tilt,
             "quarter": quarter, "squash": squash, "inverted": inverted, "current": current, "seep": seep,
             "climb": climb}


def namespace() -> dict:
    """`fn_<name>()` for each, as a program's step names a class."""
    return {f"fn_{k}": (lambda f=f: f) for k, f in FUNCTIONS.items()}
