"""What a `Scene` is asked for under another word is refused with the word that says it here, and what the refusal says works."""

from __future__ import annotations

import re

import pytest

import palladion as P
from palladion.compat import idioms


@pytest.fixture(autouse=True)
def _theme():
    was = P.current_theme()
    yield
    P.set_theme(was)


@pytest.mark.parametrize(("word", "says"), [
    ("background_color", "write background="), ("bg", "write background="), ("backgroud", "write background="),
    ("frame_rate", "write fps="), ("fps_", "write fps="), ("camera_class", "write camera="), ("lights", "write default_lights="),
    ("fill_lights", "write fill_light="), ("width", "--size 1920x1080"), ("pixel_height", "--size 1920x1080"), ("font", "P.set_theme("),
    ("duration", "scene.wait(3)"), ("name", "write key="), ("title", "write key="), ("aspect_ratio", "write aspect="),
    ("wibble", "it takes fps=, theme=, background=, frame_height="),
])
def test_another_word_names_the_scenes_own(word, says):
    with pytest.raises(TypeError, match=f"^Scene takes no {word}=: ") as info:
        P.Scene(**{word: 1})
    assert says in str(info.value) and "gone" not in str(info.value)


def test_a_word_that_is_gone_says_why():
    with pytest.raises(idioms.ArgumentGone, match="one timeline"):
        P.Scene(frame_clock=1)


def test_what_the_refusals_say_works():
    def said(word: str) -> str:
        with pytest.raises(TypeError) as info:
            P.Scene(**{word: 1})
        return str(info.value)

    assert P.Scene(background="#102030").core.background == P.ManimColor("#102030")
    assert P.Scene(fps=24).frame_rate == 24
    assert P.Scene(camera=P.Camera(look_at=P.ORIGIN, azimuth=1)) and P.Scene(default_lights=False)
    for word, height, shape in (("width", 8, 1080 / 1920), ("frame_width", 10, 16 / 9)):
        [advice] = re.findall(r"`(P\.set_theme\(.*?\))`", said(word))
        was = eval(advice)  # noqa: S307 - the advice itself
        P.Scene()
        assert P.config.frame_height == height and P.config.frame_width == pytest.approx(height * shape)
        P.set_theme(was)
    [advice] = re.findall(r"`(P\.set_theme\(.*?\))`", said("font"))
    eval(advice)  # noqa: S307
    s = P.Scene()
    s.wait(3)
