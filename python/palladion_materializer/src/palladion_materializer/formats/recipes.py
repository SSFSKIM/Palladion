"""What each recipe takes and gives (assets in 3D): the table a ``made`` request is checked against.

A recipe is what is done here to things that were bought or brought: cleaning, fitting, laying a face on. Its
``version`` goes up when what comes out changes; that alone changes no film (``formats.status``). Only the table is
here, in the standard library, since the SDK reads it at build time; the work is in ``palladion_materializer.recipes``.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from types import MappingProxyType
from typing import Mapping

#: Of a person with a face that acts: fewer triangles than its lids, lips and seams take leave nothing for the rest.
FACE_LEAST = 6_000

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
    # Of one that judges its first input and passes it on: its parameter that makes it take one that it finds unfit, where no other is to be had.
    yields: str | None = None


_THING = {"turned": "decimal", "faced": "boolean", "level": "string", "faces": "boolean", "holes": "decimal", "shells": "boolean", "specks": "decimal",
          "thin": "boolean", "layout": "string", "relief": "boolean", "crease": "decimal"}

DEFAULT: Mapping[str, RecipeSpec] = MappingProxyType({
    # Mends a mesh, brings it within its limits and fits it to its form. All parameters may be left out. How it stands:
    #   turned "0"      degrees about up that the file stands turned;
    #   faced false     finds that angle, within 35 of the one told or, where that is clearly better, of its opposite, by the plane
    #                   it is most alike on both sides of;
    #   level "none"    "rest" stands it on its widest foot, "flat" lays it the way it is thinnest (a boat, a tray).
    # What is mended, before anything else, in a mesh as generators give them; one that says more than a picture for each of its
    # colour, roughness, relief and glow is left as it came (``recipes.thin.meant``):
    #   faces true      triangles there twice, or turned over;
    #   holes "0.02"    closes holes up to so wide, as a share of its size; "0" none;
    #   shells true     leaves out what lies inside and nobody sees (never of a thing with bones or shapes);
    #   specks "0.01"   leaves out what hangs loose in the air and is smaller than so much of its size; "0" none.
    # How it is brought within its limits, where it is over them:
    #   thin true       false: a mesh over its limit is a failure;
    #   layout "new"    a new layout with all pictures painted anew; "own" keeps the file's, which smears when thinned much;
    #   relief true     paints what the triangles lose into the normal map;
    #   crease "50"     degrees from which an edge is a hard one.
    # ``picture``: the one that a generator made the mesh from, which is laid on it (``recipes.likeness``); ``unlit``: the same without light (``recipes.light``).
    "thing": RecipeSpec(6, "solid", {"mesh": ("solid", 1, 1), "picture": ("picture", 0, 1), "unlit": ("picture", 0, 1)}, _THING),
    # Fits a mesh on bones as ``thing`` does, and has it act: its bones named by where they are, a card with it.
    # ``body``: "person", or a creature's kind of body (``bodies.BODIES``). The rest is ``thing``'s,
    # but that ``faced`` goes by its bones, and by the mesh only where they can't say. ``wings`` 2: it has a pair that opens, which are
    # laid out and hung on five bones each (``recipes.wings``). A form that says ``hooves`` lies down as those do (``resting``).
    "figure": RecipeSpec(7, "solid", {"mesh": ("solid", 1, 1), "picture": ("picture", 0, 1), "unlit": ("picture", 0, 1)}, {**_THING, "body": "string", "wings": "integer"}),
    # A person from the mesh of the whole figure and, for a face that holds near, that of the head with the shoulders (``near``): a face that
    # acts laid on the generated one, eyes, a mouth inside, hands, bones; the two joined at the neck, thinned and fitted. The pictures say the colours;
    # ``unlit`` and ``near_unlit`` are the two without light.
    #   turned "0"      degrees about up that the file stands turned;
    #   colours "picture"  the near picture is painted on the head, and the rest led to its tones; "led" leads the tones and paints nothing; "own" keeps
    #                   those that the meshes came with: the near picture then says only where a face's marks are and what its eyes look like.
    "person": RecipeSpec(4, "solid", {"mesh": ("solid", 1, 1), "near": ("solid", 0, 1), "picture": ("picture", 0, 1), "near_picture": ("picture", 0, 1),
                                      "unlit": ("picture", 0, 1), "near_unlit": ("picture", 0, 1)},
                         {"turned": "decimal", "colours": "string"}),
    # A mesh that a service made of ``picture``, turned, sized and thinned to what our own generator would have given (``recipes.posed``): the first thing
    # that is done to one, before bones and before any other recipe.
    #   front "+z"      which way the service's front looks: "+z" or "+x";
    #   upright false   it was drawn from its own height and stands straight: it is turned about up alone.
    "posed": RecipeSpec(2, "solid", {"mesh": ("solid", 1, 1), "picture": ("picture", 1, 1)}, {"front": "string", "upright": "boolean"}, form=False),
    # A picture without the whiskers and loose hairs that stand off its thing, for a service that would make sticks of them (``recipes.shorn``); the very file
    # where there are none. ``thin``: what is thinner goes, as a share of the picture's longer side.
    "shorn": RecipeSpec(3, "picture", {"picture": ("picture", 1, 1)}, {"thin": "decimal"}, form=False),
    # The head with the shoulders cut out of a picture of a whole person, large, for a drawer that follows it. ``wide``: how many faces high the cut is.
    "near": RecipeSpec(1, "picture", {"picture": ("picture", 1, 1)}, {"wide": "decimal"}, form=False),
    # Whether ``picture`` shows from near the head and shoulders of the one in ``picked`` (``near`` gave that), and nothing else (``recipes.person.portrait``):
    # the very file where it does. ``as_it_is``: it is said what is wrong, and the picture goes on.
    "portrait": RecipeSpec(1, "picture", {"picture": ("picture", 1, 1), "picked": ("picture", 1, 1)}, {"as_it_is": "boolean"}, form=False, yields="as_it_is"),
})
