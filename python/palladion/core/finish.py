"""The finish of a scene's picture, as a node (package.fbs FrameFinish): what the camera's lens, its film and the developing do
to all of the frame. It draws nothing. An author says it in the words of `scene.camera` (`three_d/finish.py`), or once for a
film; here a word becomes the numbers that the engine takes."""

from __future__ import annotations

import json
import math

from palladion.expr import Expr
from palladion.ir import schema_fb as fb

from .nodes import Prop, Tracker

P = fb.PropertyId

# Each word with its value where nobody says it. Of an amount, 1 is the natural one.
WORDS = {"exposure": 0.0, "bloom": 0.0, "bloom_from": 1.0, "halation": 0.0, "glare": 0.0, "vignette": 0.0, "contrast": 1.0, "contrast_around": 0.18,
         "saturation": 1.0, "contrast_color": 1.0, "tint_darks": (0.0, 0.0, 0.0), "tint_lights": (0.0, 0.0, 0.0), "tint": 0.15, "grain": 0.0}
TINTS = ("tint_darks", "tint_lights")
# Finishes that have a name, `scene.camera.set(finish="film")`: words, each of which gives way to one that is said with it or after it.
SETS = {
    # What twelve authors of 3D films each wrote by hand, nearly alike (ledgers/2026-12-25-c5-wide-set-read-by-a-director.md, "The
    # finish"), laid over eight of their scenes and matched by eye. Its contrast_color is the owner's
    # ruling of 2026-12-28 (the finish's page, "Rulings"): at 1, the look before it, a face in lamp light is orange paint.
    "film": {"bloom": 0.5, "bloom_from": 0.6, "contrast": 1.175, "contrast_around": 0.214, "saturation": 1.075, "contrast_color": 0.35, "vignette": 1.0, "grain": 0.7},
}
# The one that a picture of lit things (`lighting.is_a_picture`) has where neither it nor its film names one: a name in SETS, or None.
# The owner's ruling of 2026-12-26: every lit 3D scene starts with a film's finish; mathematics on a bare page stays clean.
OF_A_LIT_SCENE: str | None = "film"
_NATURAL = {"bloom": 0.28, "halation": 0.15, "vignette": 0.4, "grain": 0.0075}  # what 1 is, as the engine counts it
_LEAST = {"bloom": 0.0, "bloom_from": 0.0, "halation": 0.0, "glare": 0.0, "vignette": 0.0, "contrast": 0.0, "saturation": 0.0, "contrast_color": 0.0, "tint": 0.0, "grain": 0.0}


class FrameFinish(Tracker):
    KIND = fb.NodeKind.FrameFinish
    bloom = Prop(P.Bloom, 1)
    bloom_from = Prop(P.BloomFrom, 1)
    halation = Prop(P.Halation, 1)
    contrast = Prop(P.Contrast, 1)
    contrast_around = Prop(P.ContrastAround, 1)
    saturation = Prop(P.Saturation, 1)
    contrast_color = Prop(P.ContrastColor, 1)
    tint_darks = Prop(P.TintDarks, 3)
    tint_lights = Prop(P.TintLights, 3)
    grain = Prop(P.FilmGrain, 1)
    exposure = Prop(P.Exposure, 1)
    glare = Prop(P.Glare, 1)
    vignette = Prop(P.Vignette, 1)


def say(core, words: dict, *, film: bool = False) -> None:
    """Has the core scene `core` finished as `words` say, numbers or values that change: the scene's own, or with `film` those
    of the film it is in, which hold for a word that the scene doesn't say; under both lies what a lit scene has of itself. A
    scene of which no word is another than it is by itself has no finish."""
    if film:
        core.film_finish = dict(words)
    else:
        core.own_finish = dict(words)
    said = {**core.lit_finish, **core.film_finish, **core.own_finish}
    if core.finish is None:
        if not any(_changes(v, WORDS[word]) for word, v in said.items()):  # it is what it was
            return
        core.finish = FrameFinish(key="palladion.finish")
        core.root.add(core.finish)
    amount = said.get("tint", WORDS["tint"])
    for word, value in WORDS.items():
        value = said.get(word, value)
        if word in TINTS:
            setattr(core.finish, word, tuple(_times(amount, v) for v in value))
        elif word != "tint":
            setattr(core.finish, word, _times(_NATURAL.get(word, 1.0), value))


def of_name(name: str | None, called: str) -> dict:
    """The words of the finish `name`, or for None those that leave the picture as it is. A tint is a colour here, or None."""
    if name is None:
        return {word: None if word in TINTS else value for word, value in WORDS.items()}
    if name not in SETS:
        raise ValueError(f"{called}finish={name!r}: {', '.join(repr(n) for n in SETS)}, or None for no finish")
    return SETS[name]


def _changes(v, from_) -> bool:
    return any(isinstance(a, Expr) or a != b for a, b in zip(*(x if isinstance(x, (tuple, list)) else (x,) for x in (v, from_)), strict=True))


def _times(a, b):
    return b if not isinstance(a, Expr) and a == 1.0 else 0.0 if not isinstance(b, Expr) and b == 0.0 else a * b


def hue(rgb) -> tuple:
    """What a tint's colour (encoded) differs from the grey as bright as it: so it neither lightens the blacks nor greys
    the paper."""
    grey = 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2]
    return tuple(c - grey for c in rgb)


def checked(word: str, v, called: str) -> float:
    """The number `v` given for `word`, or a refusal that says what it takes."""
    if not isinstance(v, (int, float)) or isinstance(v, bool) or not math.isfinite(v):
        raise ValueError(f"{called}{word}={v!r}: a number, or a value that changes")
    if v < _LEAST.get(word, -math.inf) or word == "contrast_around" and v <= 0:
        raise ValueError(f"{called}{word}={v:g}: {'above 0' if word == 'contrast_around' else '0 or more'}")
    return float(v)


def film_text(words: dict) -> str:
    """The words that a film is given for all its scenes, `P.Film(..., bloom=1)`, as its scenes' processes take them: "" for
    none."""
    from palladion.theme.colors import LiveColor, color

    if "finish" in words:
        words = dict(words)
        words = {**of_name(words.pop("finish"), "Film: "), **words}
    said = {}
    for word, value in words.items():
        if word not in WORDS:
            raise TypeError(f"Film() has no {word!r}: of the whole picture it takes look, finish and {', '.join(WORDS)}")
        if word in TINTS:
            if isinstance(value := color("#000" if value is None else value), LiveColor):
                raise TypeError(f"Film({word}=...) is one colour, and this one follows a value")
            said[word] = [float(c) for c in hue(tuple(value))]
        else:
            said[word] = checked(word, value, "Film: ")
    return json.dumps(said, sort_keys=True) if said else ""


def say_film(core, text: str | None) -> None:
    """Gives `core` what `film_text` made."""
    if text:
        say(core, {word: tuple(v) if word in TINTS else v for word, v in json.loads(text).items()}, film=True)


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


__all__ = ["FrameFinish", "OF_A_LIT_SCENE", "SETS", "TINTS", "WORDS", "checked", "film_text", "hue", "of_name", "say", "say_film", "write"]
