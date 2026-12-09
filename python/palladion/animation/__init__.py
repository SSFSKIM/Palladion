"""palladion.animation — the animation vocabulary (C3 AD1; V5)."""

from .creation import Create
from .fading import FadeIn, FadeOut
from .indication import (Blink, Circumscribe, Flash, FocusOn, Indicate, ShowPassingFlash,
                         ShowPassingFlashWithThinningStrokeWidth, Wiggle)
from .rotation import Rotate
from .specialized import Broadcast
from .spring import SpringTo

__all__ = ["FadeIn", "FadeOut", "SpringTo", "Rotate", "Create"]
__all__ += ["FocusOn", "Indicate", "Flash", "ShowPassingFlash", "ShowPassingFlashWithThinningStrokeWidth", "Wiggle",
            "Circumscribe", "Blink", "Broadcast"]
