"""palladion.timeline — the scene, animations as values, groups and anchors (C3 AD1, AD5; owner V3)."""

from .animation import Animation, Hold, Item, Parallel, Sequential, TimePoint, Wait
from .scene import Scene

# What `from palladion import *` gives authors (vocabulary.py): `Animation`, `Item` and `TimePoint`
# are imported by name, and Manim's `Animation` is an idiom there (compat/).
__all__ = ["Scene", "Wait", "Hold", "Sequential", "Parallel"]
