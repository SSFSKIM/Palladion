"""How a thing that is asked for by words comes to be: the requests of its steps (assets in 3D, "The records").

A way is a function from what the author said to the steps, each a request that names the ones before it. The sentences
here serve the step from picture to mesh and not the looks: a gap between limbs keeps them from growing together, even
light keeps shadows out of the colours, and what the picture cuts off the mesh lacks. Rewording one raises `VERSION`,
which changes no film: an entry of the same words stands (`newer`), and is made anew only when somebody renews it.

However even the light that a sentence asks for, a picture has light in it, and what is smooth mirrors a room. So one more step gives the picked
picture without it, and that is laid on the solid.

A service's solid keeps the colours that it came with: painted over, 16 of 24 got worse (the comparison of 2026-12-27). But it makes a stick of each
whisker and loose hair that a picture shows, so the picture of an animal with fur loses those first, and that of a face from near."""

from __future__ import annotations

import re
from decimal import Decimal

VERSION = 4

GROUND = ("Plain, empty, light grey studio background. Soft, even, shadowless light from all sides, no cast shadow, no rim light, "
          "no reflections. Sharp everywhere.")
FRAME = {
    "person": ("Full-length view of the whole figure from the top of the head to the soles of the shoes, centred, with empty space "
               "above the head and below the feet. Seen straight from the front at chest height. Standing upright and still in an "
               "A-pose: arms straight and held away from the body at about forty degrees, hands open with the fingers slightly "
               "apart, legs a little apart with a clear gap between them. Mouth closed, eyes open, looking into the camera."),
    "creature": ("The whole animal is in the picture, centred, with empty space around it, standing still, "
                 "head level and looking ahead, mouth closed, seen from its left side and a little from the "
                 "front, at the height of its shoulder."),
    "thing": ("The whole object is in the picture, centred, with empty space around it, seen three quarters from the front{front} "
              "and a little from above."),
}
#: A face is too small a part of a whole figure to hold in a close shot: it is drawn once more from near, and that is what acts.
NEAR = ("The same person as in the picture, with exactly the same face, hair and clothes, seen from very near: {said}. Head and shoulders alone: the lower edge of the picture cuts the "
        "figure off at the chest, and nothing else is in the picture. Portrait of the head and neck down to "
        "the collar, seen exactly from the front at eye height, the head upright and turned neither way, the face from chin to hairline filling sixty percent "
        "of the height of the picture, centred, the whole head in the picture with a little space above it. Neutral, relaxed face, lips closed and clearly "
        "visible, both eyes wide open with the whole iris showing, looking straight into the camera, no hair over the eyes, both ears visible.")
FRAME["upright"] = FRAME["person"].replace("soles of the shoes", "soles of the feet")
FRAME["side"] = "The whole animal is in the picture, centred, with empty space around it, stretched out straight, seen exactly from its left side."
#: Wings are drawn open, where they can be told apart and get bones; its own words shut them.
FRAME["wings"] = ("Three-quarter view. The whole animal is in the picture, centred, with empty space around it, standing as it stands on the ground. Its body is turned forty degrees to our left, so that we "
                  "see its chest and its left flank, every leg apart from the others and the whole length of its body behind; its head level and looking the way that its body points, mouth closed. Both "
                  "wings are open, held out to its two sides, well away from the body and a little raised, so that the shoulder, the elbow and the wrist of each wing can be read and all of its feathers or "
                  "skin shows; both wings are whole and inside the picture, and neither covers the body or the other wing.")
SAME = {"person": "face, hair and build", "creature": "body, face and markings", "thing": "form and materials"}
STYLE = {
    "person": "Realistic colour photograph with natural skin and fabric detail.",
    "creature": "Realistic wildlife photograph with fine detail of fur, feather and skin.",
    "thing": "Realistic colour photograph with fine detail of material and wear.",
}
ASPECT = {"person": [7, 12], "creature": [5, 4], "wings": [4, 3], "thing": [5, 4]}
#: How wide, deep and high each kind of body is, until somebody says.
BODIES = {"four-legged": (.35, 1.4, 1.0), "bird": (.4, .8, 1.0), "songbird": (.5, 1.2, 1.0), "upright": (.6, .4, 1.0), "fish": (.25, 1.0, .4), "snake": (.15, 1.0, .1)}


#: The same of those with wings, open, from tip to tip.
WINGED = {"bird": (1.9, .8, 1.0), "songbird": (1.8, 1.2, 1.0), "four-legged": (2.6, 1.4, 1.0)}


def room(kind: str, body: str | None, wings: int = 0) -> tuple:
    return {"person": (.55, .22, 1.0)}.get(kind) or (WINGED if wings else BODIES)[body]


def stands(kind: str, body: str | None, wings: int = 0) -> dict:
    """How it stands in its picture, for the recipe that stands it up: by its rest, and turned to its left from its front by so many degrees (one seen from its left looks to our left: below 0)."""
    if kind == "person" or body == "upright":
        return {}
    if wings:
        return {"level": "rest", "turned": "-40", "faced": True}
    if body in ("fish", "snake"):
        return {"turned": "-90", "faced": True}
    return {"level": "rest", "turned": "-65" if kind == "creature" else "40", "faced": True}


#: Bodies whose whiskers and loose hairs go from the picture that a service gets.
FURRED = ("four-legged", "upright")

TAKES = 4  # pictures to choose from, until somebody says


def takes(tier: str, seed, attempt_cap) -> int:
    """How many pictures to choose from where nobody says: one of a seed, which gives the same again, and never more than may be tried."""
    from palladion_materializer.formats.manifest import DEFAULT_CAP

    if seed is not None:
        return 1
    cap = attempt_cap.get(tier) if isinstance(attempt_cap, dict) else None
    return min(TAKES, cap if isinstance(cap, int) and cap > 0 else DEFAULT_CAP.get(tier, TAKES))  # another cap is refused as such


#: Who else makes the solid of the picked picture where an author says so (`made_by=`), at a price: the request to them, and which way the front of what
#: they give looks. The settings are those that the comparison of 2026-12-27 was made with, on eight subjects.
MAKERS = {"hi3d": ({"model": "hi3dv3.0", "resolution": "2048quality"}, "+z"),
          "tripo": ({"model": "v3.5-20261108", "texture_model": "v3.5-20260815", "texture_quality": "detailed"}, "+x")}


def maker(name: str):
    """What the materializer knows of a maker's model: what it takes, and its price (`capabilities.price`)."""
    from palladion_materializer.formats.capabilities import SERVICES

    return SERVICES[name, MAKERS[name][0]["model"]]


#: What a modeller finished has nothing to mend: its open undersides and loose screws are meant.
AS_IT_IS = {"faces": False, "holes": "0", "shells": False, "specks": "0"}


def number(value) -> str:
    """A length or an angle in the one form that requests are compared in: 0.55, never .55 or 0.550."""
    text = format(Decimal(repr(round(float(value), 6))), "f")
    return (text.rstrip("0").rstrip(".") if "." in text else text).replace("-0", "0" if float(value) == 0 else "-0") or "0"


#: What a picture of a head and shoulders doesn't show. A drawer that is told of trousers draws some, on the chest if need be.
_DOES = r"hold(?:s|ing)|carr(?:ies|ying)|lean(?:s|ing)|stand(?:s|ing)|sit(?:s|ting)|walk(?:s|ing)"
_BELOW = re.compile(r"\b(trousers|pants|jeans|shorts|breeches|leggings|tights|stockings?|socks?|skirts?|kilts?|shoes?|boots?|slippers?|sandals?|sneakers|trainers|clogs?|loafers"
                    r"|barefoot|feet|foot|ankles?|legs?|knees?|thighs?|hips?|waist|belts?|buckles?|pockets?|hands?|fingers?|fists?|gloves?|mittens?|wrists?|watch|bracelets?|cuffs?"
                    r"|sleeves?|elbows?|bags?|satchels?|briefcases?|suitcases?|sticks?|canes?|crutch(?:es)?|umbrellas?|baskets?|buckets?|brooms?"
                    rf"|{_DOES})\b", re.I)
_JOINT = re.compile(rf"(\s*[,;.]\s+(?:and\s+|with\s+|in\s+|wearing\s+)*|\s+(?:and|with|wearing|over|under|in|on)\s+|\s+(?={_DOES}))", re.I)


def near(words: str) -> str:
    """What was said of somebody, without what is below the chest: part by part, the first of which says who it is."""
    parts = _JOINT.split(re.sub(r"\bbare-?(?:foot(?:ed)?|legged)\s+", "", words.strip().rstrip("."), flags=re.I))
    out, joint, held = parts[0], "", False
    for how, what in zip(parts[1::2], parts[2::2]):
        way = how.strip(" ,;.").lower()
        does = bool(re.match(rf"(?:{_DOES})\b", what, re.I))
        if _BELOW.search(what) or held and way and way != "and" and "," not in how:  # and what a thing in a hand is like
            joint, held = joint or (how if way else " with "), does or held
            continue
        out += (joint if joint and way in ("", "and") and joint.strip(" ,;.").lower() not in ("", "and") else how) + what
        joint, held = "", False
    return out


def prompt(kind: str, words: str, *, body=None, wings=0, lands=True, style=None, front=None, same=False) -> str:
    said = words.strip().rstrip(".")
    if same:
        said = f"The same {'person' if kind == 'person' else 'one'} as in the picture, with exactly the same {SAME[kind]}, now {said}"
    frame = FRAME["wings" if wings else "upright" if body == "upright" else "side" if body in ("fish", "snake") else kind]
    if kind == "creature":
        if not lands:
            frame = ("Three-quarter view, the whole animal in flight with space all around it. Body level, turned forty degrees to our left, head forward clear of the breast, "
                     "feet tucked up against the body, any tail extended behind. Both wings spread wide to the sides, slightly raised, completely visible from shoulder to tip, "
                     "neither covering the body or the other wing.")
        elif body == "snake":
            frame += " Uncoiled in one long line, from the distinct head to the very tip of the tail."
        elif body == "fish":
            frame += " Head in clear profile, fins spread out clear of the body, tail fully extended."
        else:
            legs = "four legs" if body == "four-legged" else "two legs"
            frame += (f" All {legs} clearly visible, staggered slightly, with a wide gap of daylight between each pair from the belly "
                      "down to the separate feet. Head held clear of the chest, any tail extended away from the body and legs.")
    frame = frame.replace("{front}", f", the side with the {front} turned to us" if front else "")
    return f"{style or STYLE[kind]} {said[:1].upper()}{said[1:]}. {frame} {GROUND}"


def steps(kind: str, rid: str, *, words, body, wings, style, front, references, base, picture, mesh, form, tier, takes, seed, attempt_cap, stands,
          library, asked, by={}) -> list[dict]:
    """The requests of a thing and its steps, the thing last. `references`, `base`, `picture` and `mesh` are sources that the
    author has: what the picture goes by, the picture of the one that this is another state of, the picture itself, the
    mesh itself. `by`: `made_by`, who makes the solids where it isn't our own card, and `unlit`, whether of the picture without its light. `asked(step, ...)`: what the author said that reaches it, and what of a step's own follows from the rest."""
    from palladion_materializer.formats.recipes import DEFAULT

    more_ = {} if attempt_cap is None else {"attempt_cap": attempt_cap}
    out, more = [], []

    def step(name: str, request: dict, **more) -> dict:
        bought = {} if request["kind"] == "made" else {"tier": tier, **more_}
        out.append({"id": f"{rid}/{name}", **request, **bought, "for": rid, "asked": asked(name), **more})
        return {"kind": "asset", "id": f"{rid}/{name}"}

    def unlit(name: str, source: dict) -> dict:
        if any(r["id"] == f"{rid}/{name}" for r in out):
            return {"kind": "asset", "id": f"{rid}/{name}"}
        return step(name, {"kind": "image", "spec": {"provider": "open", "model": "marigold-v2-albedo"}, "conditioning": [{"role": "base", "source": source}]},
                    approve="on-delivery")

    made_by = by.get("made_by")

    def shorn(name: str, source: dict) -> dict:
        """What a service gets in place of a picture with hairs in it, so that it makes no sticks of them; our own generator makes none."""
        return source if made_by is None else step(name, {"kind": "made", "recipe": {"name": "shorn", "version": DEFAULT["shorn"].version, "parameters": {}},
                                                           "inputs": [{"role": "picture", "source": source}]}, approve="on-delivery")

    def solid(name: str, turned: str, bare: str, picture: dict, upright: bool, **near) -> dict:
        """The mesh of a picture. A service's stays as it was bought, and one more step turns, sizes and thins it to what our own generator gives."""
        if by.get("unlit"):
            picture = unlit(bare, picture)

        def of(who: dict) -> dict:
            return step(name, {"kind": "mesh", "spec": who, "conditioning": [{"role": "view_front", "source": picture}]}, approve="on-delivery", asked=asked(name, **by))

        if made_by is None:
            return of({"provider": "open", "model": "pixal3d", **near})
        spec, front = MAKERS[made_by]
        return step(turned, {"kind": "made", "recipe": {"name": "posed", "version": DEFAULT["posed"].version, "parameters": {"front": front, **({"upright": True} if upright else {})}},
                             "inputs": [{"role": "mesh", "source": of({"provider": made_by, **spec})}, {"role": "picture", "source": picture}]}, approve="on-delivery",
                    asked=asked(turned, **by))

    if library is not None:
        source, name = library.split("/", 1)
        size = {512: "1k", 1024: "1k", 2048: "2k"}.get(form["limits"]["picture"], "4k")
        mesh = step("mesh", {"kind": "mesh", "spec": {"provider": "library", "model": source, "name": name, "resolution": size}}, approve="on-delivery",
                    asked=asked("mesh", resolution=size))
    if mesh is None:
        if picture is None:
            spec = {"provider": "open", "model": "flux-2-klein-4b", "aspect": ASPECT["wings" if wings else "person" if body == "upright" else kind],
                    "prompt": prompt(kind, words, body=body, wings=wings, lands=form.get("lands", True), style=style, front=front, same=base is not None)}
            if seed is not None:
                spec["seed"] = seed
            conditioning = [*([{"role": "base", "source": base}] if base else []), *({"role": "reference", "source": s} for s in references)]
            picture = step("picture", {"kind": "image", "spec": spec, **({"conditioning": conditioning} if conditioning else {})}, takes=takes)
        if kind == "creature" and body in FURRED:
            picture = shorn("shorn", picture)
        if kind == "person":  # seen near first: where no face is in the picture that was picked, that is said before a mesh is made
            cut = step("head", {"kind": "made", "recipe": {"name": "near", "version": DEFAULT["near"].version, "parameters": {}},
                                "inputs": [{"role": "picture", "source": picture}]}, approve="on-delivery")
            said = near(words)
            close = step("near", {"kind": "image", "spec": {"provider": "open", "model": "flux-2-klein-4b", "aspect": [1, 1],
                                                            "prompt": f"{style or STYLE[kind]} {NEAR.replace('{said}', said)} {GROUND}"},
                                  "conditioning": [{"role": "base", "source": cut}]}, approve="on-delivery")
            close = step("portrait", {"kind": "made", "recipe": {"name": "portrait", "version": DEFAULT["portrait"].version, "parameters": {}},
                                      "inputs": [{"role": "picture", "source": close}, {"role": "picked", "source": cut}]}, approve="on-delivery")
            head = solid("near-mesh", "near-posed", "near-unlit", shorn("near-shorn", close), True, fov=34)
            more = [{"role": "near", "source": head}, {"role": "picture", "source": picture}, {"role": "near_picture", "source": close}]
            if made_by is None:
                more += [{"role": "unlit", "source": unlit("unlit", picture)}, {"role": "near_unlit", "source": unlit("near-unlit", close)}]
        mesh = solid("mesh", "posed", "unlit", picture, kind == "person" or body == "upright")
        if made_by is None:
            more = more or [{"role": "picture", "source": picture}, {"role": "unlit", "source": unlit("unlit", picture)}]  # it is laid on the side that it shows
    if kind != "thing":
        rigged = "person" if kind == "person" or body == "upright" else "animal"
        mesh = step("skeleton", {"kind": "skeleton", "spec": {"provider": "open", "model": "skintokens", "body": rigged, **({"fingers": True} if rigged == "person" else {})},
                                 "conditioning": [{"role": "mesh", "source": mesh}]}, approve="on-delivery")
    recipe = {"creature": "figure"}.get(kind, kind)
    # To its recipe a bird is a bird: only the stand-in is told one by its build.
    parameters = {**stands, "body": "bird" if body == "songbird" else body, **({"wings": wings} if wings else {})} if kind == "creature" else stands
    if kind == "person" and made_by is not None:
        parameters = {**parameters, "colours": "led"}  # a service's own may be off by a cast; what its solids show is kept
    out.append({"id": rid, "kind": "made", "recipe": {"name": recipe, "version": DEFAULT[recipe].version, "parameters": parameters},
                "form": form, "inputs": [{"role": "mesh", "source": mesh}, *more], "asked": asked("")})
    return out
