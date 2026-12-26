"""Paints an author gives in place of a colour (C2): gradients and pictures."""

from .gradients import LinearGradient, RadialGradient
from .images import ImagePaint
from .videos import VideoPaint

__all__ = ["ImagePaint", "LinearGradient", "RadialGradient", "VideoPaint"]
