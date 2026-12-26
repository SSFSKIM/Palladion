"""Solid figures that act: `Figure(name)`, in a scene and in pictures made while a script is written (`stage`). Its plain form, in numpy
(`figure`): a figure's file, its card (`card`), what poses may say of it (`words`), its rig and what bends its meshes (`bones`, `skins`)."""

from .made import Skin
from .stage import Figure

__all__ = ["Figure", "Skin"]
