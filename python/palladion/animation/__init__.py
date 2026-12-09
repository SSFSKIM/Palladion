"""palladion.animation — the animation vocabulary (C3 AD1; V5)."""

from .creation import Create
from .fading import FadeIn
from .rotation import Rotate
from .spring import SpringTo

__all__ = ["FadeIn", "SpringTo", "Rotate", "Create"]
