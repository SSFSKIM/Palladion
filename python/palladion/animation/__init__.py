"""palladion.animation — the animation vocabulary (C3 AD1; V5). At V3's M1, the fixture's `FadeIn` and `SpringTo`."""

from .fading import FadeIn
from .spring import SpringTo

__all__ = ["FadeIn", "SpringTo"]
