"""The persistent-display gate, the same four plays as the Cairo recorder."""

import sys
from pathlib import Path
from types import SimpleNamespace

import palladion as P
from palladion.morph import Transform

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "generators"))
from transform_display import FPS, plays  # noqa: E402

FRAMES = 120


def build():
    sdk = SimpleNamespace(Write=P.Write, Transform=Transform, Triangle=P.Triangle, Indicate=P.Indicate, Square=P.Square)
    scene = P.Scene(fps=FPS)
    animations = list(plays(sdk, P.Circle()))
    for key, item in zip(("write", "triangle", "indicate", "square"), animations, strict=True):
        item.key = key
    scene.timeline = P.Sequential(*animations)
    return scene


if __name__ == "__main__":
    P.run(build())
