"""Persons, creatures and things that a script asks for by what they are (assets in 3D): `scene.thing(...)` for one scene,
`P.project.thing(...)` for all of a film's. What comes back goes where a file goes: `P.Model(kettle)`, `P.Figure(nurse)`."""

from .asset import Asset
from .project import project

__all__ = ["Asset"]  # `P.project` is there by its whole name alone, as `P.time` is
