"""The finish of a scene's picture, as a node (package.fbs FrameFinish): what the camera's lens, its film and the developing do
to all of the frame. It draws nothing. An author says it in the words of `scene.camera` (`three_d/finish.py`), or once for a
film; here a word becomes the numbers that the engine takes."""

from __future__ import annotations

import math

from palladion.expr import Expr
from palladion.ir import schema_fb as fb
from palladion.ir.builder import builder

from .nodes import Node, Prop, Tracker

P = fb.PropertyId

# Each word with its value where nobody says it. The amounts are such that 1 is the natural one.
WORDS = {"exposure": 0.0, "bloom": 0.0, "bloom_from": 1.0, "halation": 0.0, "contrast": 1.0, "contrast_around": 0.18,
         "saturation": 1.0, "tint_darks": (0.0, 0.0, 0.0), "tint_lights": (0.0, 0.0, 0.0), "tint": 0.15, "grain": 0.0}
TINTS = ("tint_darks", "tint_lights")
_NATURAL = {"bloom": 0.28, "halation": 0.15, "grain": 0.0075}  # what 1 is, as the engine counts it
_LEAST = {"bloom": 0.0, "bloom_from": 0.0, "halation": 0.0, "contrast": 0.0, "saturation": 0.0, "tint": 0.0, "grain": 0.0}


class FrameFinish(Tracker):
    KIND = fb.NodeKind.FrameFinish
    bloom = Prop(P.Bloom, 1)
    bloom_from = Prop(P.BloomFrom, 1)
    halation = Prop(P.Halation, 1)
    contrast = Prop(P.Contrast, 1)
    contrast_around = Prop(P.ContrastAround, 1)
    saturation = Prop(P.Saturation, 1)
    tint_darks = Prop(P.TintDarks, 3)
    tint_lights = Prop(P.TintLights, 3)
    grain = Prop(P.Grain, 1)
    exposure = Prop(P.Exposure, 1)

    def __init__(self, **kw):
        super().__init__(**kw)
        self.words: dict = {}  # what is said of it, by word: numbers, or values that change

    def say(self, words: dict) -> None:
        """Takes `words` for those that nobody said yet, and becomes what all of them make together."""
        self.words = {**words, **self.words}
        for word, value in self.words.items():
            if word in TINTS:
                by = self.words.get("tint", WORDS["tint"])
                setattr(self, word, tuple(_times(by, v) for v in value))
            elif word != "tint":
                setattr(self, word, _times(_NATURAL.get(word, 1.0), value))


def _times(a, b):
    return b if not isinstance(a, Expr) and a == 1.0 else 0.0 if not isinstance(b, Expr) and b == 0.0 else a * b


def hue(rgb) -> tuple:
    """What a tint's colour (encoded) differs from the grey as bright as it: so it neither lightens the blacks nor greys
    the paper."""
    grey = 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2]
    return tuple(c - grey for c in rgb)


def checked(word: str, v: float, called: str) -> float:
    """The number `v` given for `word`, or a refusal that says what it takes."""
    if not isinstance(v, (int, float)) or isinstance(v, bool) or not math.isfinite(v):
        raise ValueError(f"{called}{word}={v!r}: a number, or a value that changes")
    if v < _LEAST.get(word, -math.inf) or word == "contrast_around" and v <= 0:
        raise ValueError(f"{called}{word}={v:g}: {'above 0' if word == 'contrast_around' else '0 or more'}")
    return float(v)


def plain(words: dict, called: str) -> dict:
    """`words` given for a whole film: numbers and colours, as `FrameFinish.say` takes them."""
    from palladion.theme.colors import color

    for word in words:
        if word not in WORDS:
            raise TypeError(f"{called} has no {word!r}: what is done to the whole picture is said by {', '.join(WORDS)}")
    return {word: hue(color(v)) if word in TINTS else checked(word, v, f"{called}: ") for word, v in words.items()}


def write(b, over: list[int]) -> tuple[int, int]:
    """The node's own table: `over`, the nodes that are fixed to the frame."""
    at = None
    if over:
        fb.FrameFinishStartOverVector(b, len(over))
        for i in reversed(over):
            b.PrependUint32(i)
        at = b.EndVector()
    fb.FrameFinishStart(b)
    if at is not None:
        fb.FrameFinishAddOver(b, at)
    return FrameFinish.KIND, fb.FrameFinishEnd(b)


def finish_of(core, make: bool = False) -> FrameFinish | None:
    """The finish of a core scene, made under its root where it has none and `make`."""
    if core.finish is None and make:
        core.finish = FrameFinish(key="palladion.finish")
        core.root.add(core.finish)
    return core.finish


__all__ = ["FrameFinish", "Node", "WORDS", "builder", "checked", "finish_of", "hue", "plain"]
