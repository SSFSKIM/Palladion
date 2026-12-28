"""Kinds of body: what their bones are called and the card that has them act (assets in 3D, "What must be true", 5).

A stand-in (``standin_figures``) and what is generated in its place (the recipe ``figure``) have the same names of bones and
the same template of a card, so the same words move both; how many bones a spine or a leg has may differ, and the places
are measured on each. A person has VRM's bones, and ``palladion.figures.vrm`` drafts the card. Standard library only.

Of a creature the bones are ``hips``, which moves all of it, ``spine 1`` ... to where the neck begins, ``neck 1`` ..., ``head``,
``snout 1`` ..., ``tail 1`` ..., ``left ear 1`` ..., ``left front leg 1`` ... to the ankle (``left hind leg``; ``left leg`` of a bird),
``left front toes 1`` ... and ``left fin 1`` ..., each counted from where it hangs. All places are the figure's: x to its left, y behind it, z up.
"""

from __future__ import annotations

import json
import math
import re
from typing import Any, Mapping, Sequence

from . import resting

BODIES = ("four-legged", "bird", "upright", "fish", "snake")
#: Those with VRM's bones.
HUMAN_BODIES = ("person", "upright")

_SIDES = ("left", "right")
_FINGERS = ("Thumb", "Index", "Middle", "Ring", "Little")


def _human() -> dict[str, str | None]:
    out: dict[str, str | None] = {"hips": None, "spine": "hips", "chest": "spine", "upperChest": "chest", "neck": "upperChest", "head": "neck"}
    for s in _SIDES:
        out |= {f"{s}Eye": "head"}
        for chain in (("upperChest", "Shoulder", "UpperArm", "LowerArm", "Hand"), ("hips", "UpperLeg", "LowerLeg", "Foot", "Toes")):
            above = chain[0]
            for bone in chain[1:]:
                out[s + bone] = above
                above = s + bone
        for f in _FINGERS:
            above = f"{s}Hand"
            for part in ("Metacarpal", "Proximal", "Distal") if f == "Thumb" else ("Proximal", "Intermediate", "Distal"):
                out[s + f + part] = above
                above = s + f + part
    return out


#: VRM's bones of a person, each with what it hangs from where nothing between is missing.
HUMAN = _human()
#: Those that nobody walks, sits or reaches without.
NEEDED = ("hips", "spine", "head", *(s + b for s in _SIDES for b in ("UpperArm", "LowerArm", "Hand", "UpperLeg", "LowerLeg", "Foot")))

Bones = Mapping[str, tuple[str | None, tuple[float, float, float]]]


#: The places that an act may speak of, whatever was found of them.
PLACES = {"four-legged": ("nose", "mouth", "forehead", "chest", "back", "belly", "tail's end"), "bird": ("beak's tip", "forehead", "chest", "back", "belly", "tail's end"),
          "fish": ("nose", "mouth", "forehead", "back", "belly", "tail's end"), "snake": ("nose", "mouth", "forehead", "back", "tail's end")}


def row(bones: Bones, name: str) -> list[str]:
    """``name 1``, ``name 2`` ... as far as they are there."""
    out: list[str] = []
    while f"{name} {len(out) + 1}" in bones:
        out.append(f"{name} {len(out) + 1}")
    return out


def _shares(names: Sequence[str], first: float = 1.0, last: float = 1.0) -> list:
    n = len(names)
    of = [first + (last - first) * k / max(n - 1, 1) for k in range(n)]
    return [[b, _short(v / sum(of), 3)] for b, v in zip(names, of)]


def _short(v: float, digits: int = 4) -> float:
    return round(float(v), digits) + 0.0


def _wave(names: Sequence[str], much: Sequence[float], behind: Sequence[float]) -> tuple[list[str], list[str]]:
    """Two words for one wave along the body: turned by the cosine of a moment and by its sine they carry it from its head to its tail."""
    rows = [[f"{b} turn.z {_short(m * f(p), 3)}" for b, m, p in zip(names, much, behind) if abs(m * f(p)) > .004] for f in (math.cos, math.sin)]
    return rows[0], rows[1]


#: The bones of a wing: how it lies along the body, the upper arm, the forearm, and two for the fan at its wrist.
WING = 5


def _heavy(span: float) -> float:
    """The kilograms of a bird of such a span (Pennycuick: 1.17 m a kilogram to the .39)."""
    return (span / 1.17) ** 2.56


def _wings(how: Mapping[str, float], neck: Sequence[str]) -> tuple[list[str], dict[str, list[str]]]:
    """How it holds its wings when nothing is said, shut, and its words for them. ``how``, in radians and shares: how far its back falls to its tail
    (``slope``), how a shut wing is rolled down onto the flank and turned in to the tail (``roll``, ``yaw``), what is left of its length along the arm and
    across it (``squeeze``, ``short``), and by how much its fan is laid back (``sweep``)."""
    row = lambda bone, what, much, both="": f"* wing {bone} {both}{what} {_short(much, 3)}"  # noqa: E731
    shut = [("1", "turn.x", -how["slope"], ""), ("2", "turn.y", how["roll"], "~"), ("2", "turn.z", how["yaw"], "~"), ("2", "scale.x", how["squeeze"] - 1, ""),
            ("2", "scale.y", how["short"] - 1, ""), ("4", "turn.z", how["sweep"] / 2, "~"), ("5", "turn.z", how["sweep"] / 2, "~")]
    levels = max(how["slope"] - 0.10, 0.0)
    over = [*neck, "head"]
    own = {"wings open": [row(b, w, -v, f) for b, w, v, f in shut],
           "flaps": [row(2, "turn.y", -0.62, "~"), row(3, "turn.y", -0.10, "~"), row(4, "turn.y", -0.06, "~"), row(2, "turn.z", 0.18, "~")],  # down and forward, up and back
           "wings bent": [row(3, "turn.y", 0.22, "~"), row(4, "turn.y", 0.20, "~"), row(5, "turn.y", 0.16, "~")],
           # Folded at the wrist as they come up: the upper arm goes back, the forearm forward again and the hand well back, and all of it nearer to the body.
           "wings drawn": [row(2, "turn.z", 0.28, "~"), row(3, "turn.z", -0.50, "~"), row(4, "turn.z", 0.45, "~"), row(5, "turn.z", 0.40, "~"), row(2, "scale.x", -0.14)],
           "wings turned": [row(b, "turn.x", v) for b, v in ((2, 0.10), (3, 0.14), (4, 0.14), (5, 0.12))],  # their front edges down, their ends the most
           "wings uneven": [row(2, "turn.y", 1.0), row(3, "turn.y", 0.3)],  # the left one down and the right one up
           "in flight": [f"hips turn.x {_short(levels, 3)}", row(1, "turn.x", -levels - 0.07), *(f"{b} turn.x {_short(-levels / len(over), 3)}" for b in over)]}
    return [row(b, w, v, f) for b, w, v, f in shut], own


def card(body: str, bones: Bones, spots: Mapping[str, Sequence[float]], wings: Mapping[str, float] | None = None, skin: Sequence[resting.Point] = (),
         hooves: bool = False) -> dict[str, Any]:
    """The card of a creature. ``spots``: places of its skin by name: ``left eye`` and ``right eye``, those of ``PLACES``, ``left ear's end``, and
    ``ground``, a point as high as what it stands on. ``skin``: some of its points, by which one on four legs lies down and sits; ``hooves``: whether it goes on them.
    A word that this kind of body has is there even where nothing of it shows, as of one without ears: an act that says it plays on."""
    body = "bird" if body == "songbird" else body  # another build with the same words
    at = lambda b: bones[b][1]  # noqa: E731
    put = lambda b, p: [b, *(_short(v) for v in p)]  # noqa: E731
    spine, neck, snout, tail = (row(bones, n) for n in ("spine", "neck", "snout", "tail"))
    before = [*spine[::-1], "hips"]  # its trunk, the foremost first
    out: dict[str, Any] = {"sides": list(_SIDES)}
    out["breath"] = [f"{before[0]} scale.x .02"]
    whole = out["body"] = {"hips": "hips"}
    if spine:
        whole["chest"] = _shares(spine)
    if neck:
        whole["neck"] = _shares(neck[: (len(neck) + 1) // 2])
    if "head" in bones:
        whole["head"] = _shares([*neck, "head"], 1.0, 2.5) if neck else ([[spine[-1], .3], ["head", .7]] if spine else [["head", 1.0]])
        if {"left eye", "right eye"} <= set(spots):  # painted: it looks by its head
            out["eyes"] = {**{s: put("head", spots[f"{s} eye"]) for s in _SIDES}, "reach": [10, 6, 6]}
    limbs = {}
    for name, end, bends in (("front leg", "front paw", "back"), ("hind leg", "hind paw", "forward"), ("leg", "foot", "back")):
        for s in _SIDES:
            if len(its := row(bones, f"{s} {name}")) > 1:
                limbs[f"{s} {end}"] = {"bones": its, "stands": True, **({"bends": bends} if body != "four-legged" or _straight([at(b) for b in its]) else {})}
    if limbs:
        out["limbs"] = limbs
    places = out["places"] = {}
    end = snout[-1] if snout else "head"
    for name in PLACES[body]:
        if name == "back" or name == "belly":
            bone = min(before, key=lambda b: abs(at(b)[1] - spots.get(name, at("hips"))[1]))
        else:
            bone = {"forehead": "head", "chest": before[0], "tail's end": tail[-1] if tail else "hips"}.get(name, end)
        places[name] = put(bone, spots.get(name, at(bone)))
    for name, limb in limbs.items():  # where each foot stands, to put it back
        places[name.rsplit(" ", 1)[0] + " foothold"] = put("", at(limb["bones"][-1]))
    own = out["own"] = {}
    if wings:
        out["always"], more = _wings(wings, neck)
        own |= more
        span = 2 * max(abs(spots.get(f"{s} wing's tip", at(f"{s} wing 5"))[0] - at("hips")[0]) for s in _SIDES)
        # What it weighs, half by its span and half by the room that its trunk takes, `volume`: how much of that is feathers nobody sees (200 kg a cubic metre is right for a dove and an owl).
        weight = math.sqrt(_heavy(span) * (200 * wings["volume"] if "volume" in wings else _heavy(span)))
        # A large one is slow about it, and one that is heavy for its wings quicker (Pennycuick: by the weight to the 3/8).
        beat = max(_short(0.30 * span ** 0.8 * min(max((_heavy(span) / weight) ** 0.375, 0.8), 1.25), 3), 0.11)
        flight = {"pace": _short(3.4 * math.sqrt(span), 3), "beats": {"flaps": {"seconds": beat}, "wings bent": {"seconds": beat, "after": 0.25, "much": 0.6}},
                  "strokes": {"span": _short(span, 3), "weight": float(f"{weight:.3g}")}}
        if limbs:
            out["goes"] = {"flies": {"opens": "wings open", "with": "in flight", **flight}}
        else:
            # The word cancels the fold in always. Start at 1 so that 0 still shuts them, and 1 never opens them twice.
            out["stands"] = {"wings open": 1, "in flight": 1}
            out["goes"] = {"flies": True, "lands": False, **flight}
        for s in _SIDES:
            if f"{s} wing's tip" in spots:
                places[f"{s} wing's tip"] = put(f"{s} wing 5", spots[f"{s} wing's tip"])
    ears = {s: row(bones, f"{s} ear") for s in _SIDES}
    if body == "four-legged":
        own |= {"ears back": ["* ear 1 turn.x -0.7"], "ears out": ["* ear 1 ~turn.y 0.8"]} if all(ears.values()) else {"ears back": [], "ears out": []}
    if body in ("four-legged", "bird"):
        n = max(len(tail), 1)
        own["wag"] = [f"{b} turn.z {_short(.55 * (1 if k == 0 else .7), 3)}" for k, b in enumerate(tail)]
        if wings:
            own["tail spread"] = [f"{tail[0]} scale.x .6"] if tail and body == "bird" else []
        own["tail up"] = [f"{b} turn.x {_short(1.3 / n, 3)}" for b in tail] if body == "four-legged" else [f"{b} turn.x {_short(.5 / n, 3)}" for b in tail]
    if body == "four-legged" and {"left front paw", "left hind paw"} <= set(limbs):
        own |= _down(at, row(bones, "left front leg"), row(bones, "left hind leg"), spots, neck, tail)
        rows = {n: row(bones, n) for n in ("spine", "neck", "tail", *(f"{s} {k} leg" for s in _SIDES for k in ("front", "hind")))}
        joints = min(len(rows[f"{s} {k} leg"]) for s in _SIDES for k in ("front", "hind"))
        if hooves:
            own.pop("sits")
            out["never"] = {"sits": resting.SITS_NOT}
        if skin and joints > 1:
            its = resting.Body(bones, skin, spots.get("ground", (0, 0, 0))[2], rows, spots.get("tail's end"))
            if (far := resting.stride(its)) is not None:
                out["stride"] = far
            if its.sprawls:
                own.pop("sits", None)
                out["never"] = {"sits": resting.SPRAWLS_NOT}
            else:
                if joints > 2:  # legs that fold; on others it goes as `_down` has it
                    own.pop("sits", None)
                    own |= resting.words(its, hooves)
            if its.over and "mouth" in spots:
                own |= {w: resting.in_steps(own[w]) for w in ("lies", "sits") if w in own}  # as movements too: its mouth is put where food is after them, and it stands no more
                eats, food = resting.eats(its, hooves, spots["mouth"], end)
                places["breast"] = put(before[0], resting.breast(its))
                if eats is None:
                    out.setdefault("never", {})["eats"] = resting.EATS_NOT.format(food[2] - its.ground)
                else:
                    own["eats"], places["food"] = eats, put("", food)
            out["takes"] = {w: s for w, s in resting.seconds(its).items() if w in own}
    if body == "bird" and "left foot" in limbs:
        leg = [at(b) for b in row(bones, "left leg")]
        own["sits"] = [f"hips move.z {_short(-.72 * (leg[0][2] - leg[-1][2]))}"]
    if body == "bird":
        own["neck out"] = []
        if (k := len(neck)) > 1:
            own["neck out"] = [f"{b} turn.x {_short(v, 3)}" for b, v in zip([*neck, "head"], [.9 / ((k + 1) // 2)] * ((k + 1) // 2) + [-.45 / (k // 2)] * (k // 2) + [-.45])]
    if body == "fish":
        chain = ["head", *spine[::-1], "hips", *tail]
        n = len(chain)
        own["swims"], own["swims on"] = _wave(chain, [.06 + .42 * (k / (n - 1)) ** 1.5 for k in range(n)], [4.2 * k / (n - 1) for k in range(n)])
        own["fins out"] = ["* fin 1 ~turn.y -0.7"] if all(row(bones, f"{s} fin") for s in _SIDES) else []
    if body == "snake":
        chain = ["head", *neck[::-1], *spine[::-1], "hips", *tail]
        n = len(chain)
        waves = 1.6 * 2 * math.pi
        own["winds"], own["winds on"] = _wave(chain, [10.5 / n * min(1.0, .35 + 2.2 * k / n) for k in range(n)], [waves * k / n for k in range(n)])
        up = [*spine[len(spine) // 2:]] or spine
        over = [*neck, "head"]
        own["rears"] = [f"{b} turn.x {_short(-1.25 / len(up), 3)}" for b in up] + [f"{b} turn.x {_short(1.25 / len(over), 3)}" for b in over] if up else []
        own["coils"] = [f"{b} turn.z {_short(5.6 / n, 3)}" for b in chain if b != "hips"]
    hangs = {}
    if tail and "tail's end" in spots and body == "four-legged":
        hangs["tail"] = {"bones": tail, "to": [_short(v) for v in spots["tail's end"]], "gives": [_short(.08 + .06 * k, 3) for k in range(len(tail))], "falls": 0, "swings": [1.9, .3]}
    for s in _SIDES:
        if ears[s] and f"{s} ear's end" in spots:
            hangs[f"{s} ear"] = {"bones": ears[s][:1], "to": [_short(v) for v in spots[f"{s} ear's end"]], "gives": [.12], "falls": 0, "swings": [3.2, .35]}
    if hangs:
        out["hangs"] = hangs
    return out


def _straight(p: Sequence[Sequence[float]]) -> bool:
    """Whether the places of a leg's joints don't say which way it bends. Where they do, a card says nothing: a horse's hock is further out behind than its knee is
    ahead, and a word for the knee alone would have it stand on legs that are bent the wrong way."""
    d = [b - a for a, b in zip(p[0], p[-1])]
    long = math.hypot(*d) or 1.0
    off = [math.hypot(*(q - a - by * v / long for q, a, v in zip(r, p[0], d))) for r in p for by in [sum((q - a) * v for q, a, v in zip(r, p[0], d)) / long]]
    return max(off) < .04 * long


def _down(at, front: list, hind: list, spots, neck: list, tail: list) -> dict[str, list[str]]:
    """How one on four legs sits and lies of whose skin nothing is known, or whose legs go out to its sides: its hind end goes down and its front feet stay under its shoulders,
    or it sinks between its feet. What folds its legs is ``resting``."""
    ground, place = spots.get("ground", (0, 0, 0))[2], at
    over_it = lambda p: (p[0], p[1], p[2] - ground)  # its origin may be anywhere  # noqa: E731
    at, spots = lambda b: over_it(place(b)), {n: over_it(p) for n, p in spots.items()}
    hip, foot, shoulder, paw = at(hind[0]), at(hind[-1]), at(front[0]), at(front[-1])
    high, long = hip[2] - foot[2], max(hip[1] - shoulder[1], 1e-3)
    over = at("hips")
    sinks = .66 * high
    nods = math.asin(min(sinks / long, .82)) * .95
    c, s = math.cos(nods), math.sin(nods)
    # Where the shoulder comes to as the hips turn, and what brings it back over its foot.
    y, z = shoulder[1] - over[1], shoulder[2] - over[2]
    now = over[1] + y * c + z * s, over[2] - y * s + z * c
    back = shoulder[1] - now[0]
    drop = shoulder[2] - now[1]
    level = _short(nods / (len(neck) + 1), 3)
    rows = [f"hips turn.x {_short(-nods, 3)}", f"hips move.z {_short(min(drop, -.8 * sinks))}", f"hips move.y {_short(.8 * back)}"]
    rows += [f"{b} turn.x {level}" for b in [*neck, "head"]]
    belly = spots.get("belly", (0, 0, .5 * min(hip[2], shoulder[2])))[2]
    lies = [f"hips move.z {_short(-.94 * max(belly - .25 * min(foot[2], paw[2]), 0.0))}"]
    if tail and "tail's end" in spots:  # which would go through the ground: it is lifted by as much as lies too steep
        root, end = at(tail[0]), spots["tail's end"]
        far, down = math.hypot(end[1] - root[1], end[2] - root[2]), root[2] - end[2]
        slope = math.asin(max(min(down / max(far, 1e-6), 1.0), -1.0))
        for word, turned, falls in ((rows, nods, over[2] - (root[1] - over[1]) * s + (root[2] - over[2]) * c + min(drop, -.8 * sinks)), (lies, 0.0, root[2] + float(lies[0].rsplit(" ", 1)[1]))):
            lift = turned + slope - math.asin(max(min(.9 * max(falls, 0.0) / max(far, 1e-6), 1.0), 0.0))
            if lift > 0:
                word.append(f"{tail[0]} turn.x {_short(lift, 3)}")
    return {"sits": rows, "lies": lies}


# -- a card as a text ---------------------------------------------------------------------------------------
_BARE = re.compile(r"^[A-Za-z0-9_-]+$")


def _key(name: str) -> str:
    return name if _BARE.match(name) else json.dumps(name, ensure_ascii=False)


def _value(v: Any) -> str:
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, str):
        return json.dumps(v, ensure_ascii=False)
    if isinstance(v, (int, float)):
        return repr(v if isinstance(v, int) else float(v))
    if isinstance(v, Mapping):
        return "{ " + ", ".join(f"{_key(k)} = {_value(x)}" for k, x in v.items()) + " }"
    return "[" + ", ".join(map(_value, v)) + "]"


def toml(card: Mapping[str, Any], *first: str) -> str:
    """A card as its file has it: ``first`` are lines said before it."""
    lines = [*(f"# {line}" for line in first), *(f"{_key(k)} = {_value(v)}" for k, v in card.items() if not isinstance(v, Mapping))]
    for name, table in card.items():
        if isinstance(table, Mapping):
            lines += ["", f"[{_key(name)}]", *(f"{_key(k)} = {_value(v)}" for k, v in table.items())]
    return "\n".join(lines) + "\n"


def laid_over(card: Mapping[str, Any], more: Mapping[str, Any]) -> dict[str, Any]:
    """A card with another's entries in place of its own, table by table."""
    out = {k: dict(v) if isinstance(v, Mapping) else v for k, v in card.items()}
    for k, v in more.items():
        if isinstance(v, Mapping) and isinstance(out.get(k), Mapping):
            out[k] = {**out[k], **v}
        else:
            out[k] = v
    return out


def scaled(card: Mapping[str, Any], by: float) -> dict[str, Any]:
    """The card of the same figure so many times as large: every place and every way that a bone goes."""
    if by == 1:
        return dict(card)
    out = laid_over(card, {})
    size = lambda p: [_short(v * by, 5) for v in p]  # noqa: E731
    if "face_middle" in out:
        out["face_middle"] = size(out["face_middle"])
    for table in ("places", "eyes"):
        if table in out:
            out[table] = {k: [v[0], *size(v[1:])] if isinstance(v, (list, tuple)) and v and isinstance(v[0], str) and len(v) == 4 else v for k, v in out[table].items()}
    if "glint" in out.get("eyes", {}):  # which bones, and how far before each and how large its light is
        out["eyes"]["glint"] = [out["eyes"]["glint"][0], *size(out["eyes"]["glint"][1:])]
    for table in ("limbs", "hangs"):
        if table in out:
            out[table] = {n: {k: size(v) if k == "to" else [[b, *size(p)] for b, *p in v] if k == "before" else v for k, v in of.items()} for n, of in out[table].items()}

    def line(text: str) -> str:
        if (m := re.search(r"\s~?move\.[xyz]\s", text)) is None:
            return text
        return text[:m.end()] + " ".join(f"{_short(float(v) * by, 5)}" for v in text[m.end():].split())

    for table in ("own", "face"):
        if table in out:
            out[table] = {n: [line(x) for x in rows] for n, rows in out[table].items()}
    for lines in ("breath", "always"):
        if lines in out:
            out[lines] = [line(x) for x in out[lines]]
    if "takes" in out:
        out["takes"] = {w: _short(v * math.sqrt(by), 2) for w, v in out["takes"].items()}
    if flies := out.get("goes", {}).get("flies"):  # as fast as one of that size
        flight = out["goes"] if flies is True else flies
        slower = math.sqrt(by)
        if strokes := flight.get("strokes"):
            flight = {**flight, "strokes": {"span": _short(strokes["span"] * by, 3), "weight": float(f"{strokes['weight'] * by ** 3:.3g}")}}
        flight = {**flight, "pace": _short(flight["pace"] * slower, 3), "beats": {w: {**b, "seconds": _short(b["seconds"] * slower, 3)} for w, b in flight["beats"].items()}}
        out["goes"] = flight if flies is True else {"flies": flight}
    return out
