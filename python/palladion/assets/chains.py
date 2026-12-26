"""How a thing that is asked for by words comes to be: the requests of its steps (assets in 3D, "The records").

A way is a function from what the author said to the steps, each a request that names the ones before it. The sentences
here serve the step from picture to mesh and not the looks: a gap between limbs keeps them from growing together, even
light keeps shadows out of the colours, and what the picture cuts off the mesh lacks. Rewording one raises `VERSION`,
which changes no film: an entry of the same words stands (`newer`), and is made anew only when somebody renews it."""

from __future__ import annotations

from decimal import Decimal

VERSION = 1

GROUND = ("Plain, empty, light grey studio background. Soft, even, shadowless light from all sides, no cast shadow, no rim light, "
          "no reflections. Sharp everywhere.")
FRAME = {
    "person": ("Full-length view of the whole figure from the top of the head to the soles of the shoes, centred, with empty space "
               "above the head and below the feet. Seen straight from the front at chest height. Standing upright and still in an "
               "A-pose: arms straight and held away from the body at about forty degrees, hands open with the fingers slightly "
               "apart, legs a little apart with a clear gap between them. Mouth closed, eyes open, looking into the camera."),
    "creature": ("The whole animal is in the picture, centred, with empty space around it, standing still with its legs well apart "
                 "from each other, head level and looking ahead, mouth closed, seen from its left side and a little from the "
                 "front, at the height of its shoulder."),
    "thing": ("The whole object is in the picture, centred, with empty space around it, seen three quarters from the front and a "
              "little from above."),
}
STYLE = {
    "person": "Realistic colour photograph with natural skin and fabric detail.",
    "creature": "Realistic wildlife photograph with fine detail of fur, feather and skin.",
    "thing": "Realistic colour photograph with fine detail of material and wear.",
}
ASPECT = {"person": [7, 12], "creature": [5, 4], "thing": [5, 4]}
#: How the thing stands in its picture, for the recipe that stands it up: how, and the degrees it is turned from its front.
STANDS = {"person": {}, "creature": {"level": "rest", "turned": "70", "faced": True}, "thing": {"level": "rest", "turned": "40", "faced": True}}
#: How wide and deep a kind is for its height, until somebody says.
ROOM = {"person": (.55, .22), "creature": (.45, 1.2), "thing": (1.0, 1.0)}


def number(value) -> str:
    """A length or an angle in the one form that requests are compared in: 0.55, never .55 or 0.550."""
    text = format(Decimal(repr(round(float(value), 6))), "f")
    return (text.rstrip("0").rstrip(".") if "." in text else text).replace("-0", "0" if float(value) == 0 else "-0") or "0"


def prompt(kind: str, words: str, style: str | None) -> str:
    said = words.strip().rstrip(".")
    return f"{style or STYLE[kind]} {said[:1].upper()}{said[1:]}. {FRAME[kind]} {GROUND}"


def steps(kind: str, rid: str, *, words, style, like, picture, mesh, form, tier, takes, seed, stands, asked) -> list[dict]:
    """The requests of a thing and its steps, the thing last. `like`, `picture` and `mesh` are sources that the author
    has: what the picture goes by, the picture itself, the mesh itself. `asked(step, *said)`: what the author said of it."""
    out = []

    def step(name: str, request: dict, **more) -> dict:
        out.append({"id": f"{rid}/{name}", **request, "tier": tier, "for": rid, "asked": asked(name), **more})
        return {"kind": "asset", "id": f"{rid}/{name}"}

    if mesh is None:
        if picture is None:
            spec = {"provider": "open", "model": "flux-2-klein-4b", "prompt": prompt(kind, words, style), "aspect": ASPECT[kind]}
            if seed is not None:
                spec["seed"] = seed
            conditioning = [{"role": "reference", "source": s} for s in like]
            picture = step("picture", {"kind": "image", "spec": spec, **({"conditioning": conditioning} if like else {})}, takes=takes)
        mesh = step("mesh", {"kind": "mesh", "spec": {"provider": "open", "model": "pixal3d"},
                             "conditioning": [{"role": "view_front", "source": picture}]}, approve="on-delivery")
    if kind == "person":
        mesh = step("skeleton", {"kind": "skeleton", "spec": {"provider": "open", "model": "skintokens", "body": "person"},
                                 "conditioning": [{"role": "mesh", "source": mesh}]}, approve="on-delivery")
    from palladion_materializer.formats.recipes import DEFAULT

    out.append({"id": rid, "kind": "made", "recipe": {"name": "thing", "version": DEFAULT["thing"].version, "parameters": stands},
                "form": form, "inputs": [{"role": "mesh", "source": mesh}], "asked": asked("")})
    return out
