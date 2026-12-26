"""What each recipe takes and gives (assets in 3D): the table a ``made`` request is checked against.

A recipe is what is done here to things that were bought or brought: cleaning, fitting, laying a face on. Its
``version`` goes up when what comes out changes; that alone changes no film (``formats.status``). Only the table is
here, in the standard library, since the SDK reads it at build time; the work is in ``palladion_materializer.recipes``.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from types import MappingProxyType
from typing import Mapping

PROVIDER = "palladion"  # whose attempts a made step's are in the ledger


@dataclass(frozen=True)
class RecipeSpec:
    version: int
    gives: str  # "solid" or "picture" (``capabilities.GIVES``)
    inputs: Mapping[str, tuple[str, int, int]]  # role: what it takes, the fewest and the most
    parameters: Mapping[str, str] = field(default_factory=dict)  # name: "string", "integer", "boolean", "decimal"
    # Whether running it costs money (a rented card). Such a one has a cap, and an outcome that is unknown stays so until
    # its machine says; the others are free, and are simply run again.
    metered: bool = False
    form: bool = True  # whether it fits its result to what the author stated


DEFAULT: Mapping[str, RecipeSpec] = MappingProxyType({
    # Fits a mesh to its form: its size, origin and front. ``turned``: degrees about up that the file stands turned.
    "thing": RecipeSpec(1, "solid", {"mesh": ("solid", 1, 1)}, {"turned": "decimal"}),
    # Fits a mesh on bones as ``thing`` does, and has it act: its bones named by where they are, a card with it.
    # ``body``: "person", or a creature's kind of body (``standin_figures.BODIES``). The rest is ``thing``'s.
    "figure": RecipeSpec(1, "solid", {"mesh": ("solid", 1, 1)}, {"turned": "decimal", "faced": "boolean", "level": "string", "body": "string"}),
})
