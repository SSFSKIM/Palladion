"""Sand, earth, snow, mud and what else keeps its shape until too much is asked of it: `P.Heap`.

It is worked out as a liquid is (`P.Liquid`), by another law: docs/doperpowers/specs/2026-12-28-heaps.md. Pascals, metres and seconds."""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path

from palladion.core import bakes
from palladion.shader import ShaderMaterial

from .clear import ROUGHNESS
from .liquid import Liquid, _Kind

SHADERS = Path(__file__).with_name("heap.slang")


@dataclass(frozen=True)
class _Look:
    """`heap.slang`'s Grains."""

    grain: float = .0004
    speckled: float = .5
    stained: float = .2
    rough: float = .9
    uneven: float = .22
    glint: float = 0.


@dataclass(frozen=True)
class _Stuff(_Kind):
    look: _Look = _Look()


def _stuff(weight, color, look, thick=0., **heap) -> _Stuff:
    return _Stuff(weight, 0., None, color, .9, thick, heap=bakes.Stuff(**heap), look=look)


KINDS = {
    "sand": _stuff(1600, "#d9b98a", _Look(), friction=.62, rough=.6),
    "wet sand": _stuff(1900, "#9a7a52", _Look(rough=.65, stained=.3), friction=.65, cohesion=1400, pull=700, brittle=12, lump=.03, rough=.6, clings=.1),
    "gravel": _stuff(1700, "#8d877d", _Look(grain=.012, speckled=.9, uneven=1.), friction=.8, rough=.7),
    "earth": _stuff(1400, "#5a4230", _Look(grain=.003, speckled=.7, stained=.35, uneven=.9), friction=.7, cohesion=900, pull=350, brittle=10, lump=.05, rough=.65),
    "snow": _stuff(300, "#f4f7fb", _Look(grain=.0008, speckled=.06, stained=.03, rough=.75, uneven=.2, glint=.1), friction=.5, cohesion=450, pull=220, cap=2200, hard=8, brittle=10, lump=.05, rough=.4, clings=.1),
    "packed snow": _stuff(450, "#eef3f9", _Look(grain=.0008, speckled=.06, stained=.04, rough=.7, uneven=.25, glint=.1), friction=.6, cohesion=15000, pull=8000, cap=80000, hard=8, brittle=12, lump=.04, rough=.4, clings=.05),
    "powder snow": _stuff(110, "#f6f9fd", _Look(grain=.0006, speckled=.05, stained=.03, rough=.8, uneven=.15, glint=.1), friction=.45, cohesion=40, pull=20, cap=350, hard=7, brittle=15, lump=.04, rough=.35),
    "mud": _stuff(1700, "#4a3524", _Look(grain=.001, speckled=.25, stained=.3, rough=.3, uneven=.25), thick=4, friction=.03, cohesion=70, pull=30, rough=.3, clings=1),
    "clay": _stuff(1800, "#a5684a", _Look(grain=.0005, speckled=.12, stained=.15, rough=.55, uneven=.2), thick=30, friction=.05, cohesion=2500, pull=1500, rough=.5, clings=.5),
}


class Heap(Liquid):
    """Sand, snow, mud: what keeps its shape until too much is asked of it, and then slides, runs or breaks. `P.Heap(sandbox, "sand", level=.6)`
    fills a box, a tub, a glass; `P.Heap(block, "snow", whole=True, touches=[ground, boot])` is all that lies in a thing as the scene begins, a layer on the
    ground, a ball, a castle; and out of a `P.Tap` it is poured and piles up. What `touches` it and moves presses into it, drives through it and throws
    it up, and its print stays.

    `kind` is "sand", "wet sand", "gravel", "earth", "snow", "powder snow", "packed snow" (a ball of it), "mud" or "clay". Dry sand and gravel run and lie at their own
    angle; wet sand, earth and snow hold together and break into lumps; snow is pressed together for good; mud and clay flow slowly. `color=` is another
    colour, `material=` another look.

    All else is as for a `P.Liquid`: `level`, `litres`, `whole`, `touches`, `finest`, `settle`."""

    _kinds = KINDS

    def __init__(self, fills, kind: str = "sand", *, material=None, color=None, roughness=ROUGHNESS, metalness=0.0, **words):
        k = KINDS.get(kind)
        if material is None and k is not None and roughness is ROUGHNESS and metalness == 0:
            look = k.look
            material = ShaderMaterial(SHADERS, "Grains", **{name: getattr(look, name) for name in ("grain", "speckled", "stained", "rough", "uneven", "glint")})
            super().__init__(fills, kind, color=None, material=material, **words)
            self.set_color(color or k.color)
            return
        super().__init__(fills, kind, material=material, color=color, roughness=roughness, metalness=metalness, **words)
