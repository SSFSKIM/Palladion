"""Areas of the frame that content is fitted to
(docs/doperpowers/specs/2026-12-22-c3-adaptive-layout-design.md)."""

from __future__ import annotations

from dataclasses import dataclass


@dataclass(eq=False)
class Area:
    """A rectangle in scene units: `x0 < x1` left to right, `y0 < y1` bottom to top.

    A snapshot of where the space is before the timeline. It draws nothing and owns
    nothing; what is placed in it stays an ordinary object."""

    x0: float
    y0: float
    x1: float
    y1: float
    name: str | None = None

    @property
    def width(self) -> float:
        return self.x1 - self.x0

    @property
    def height(self) -> float:
        return self.y1 - self.y0


__all__ = ["Area"]
