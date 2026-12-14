"""The generated oracle's grammar (C3 V10, oracle v1, 2026-12-13): a case is a small JSON tree, drawn by a seeded
sampler, that renders to the pinned release's spelling (`release_program`) and to the SDK's (`sdk_text`, a stub until
the adapter lands). Nothing here imports Manim; `release.py` plays a case under the pinned venv.

A case:

- `id`, `version` (GRAMMAR_VERSION), `seed` (None for a named case), `fps` (10, 30 or 60).
- `objects`: `{name: spec}`; a spec is `{"cls": "Dot" | "Square" | "Circle" | "Triangle", "at": [x, y]}` or
  `{"cls": "VGroup", "of": [child names]}` (children are objects of their own).
- `watched`: names carrying the watched updater. In v1 every watched updater takes `dt` (`UPDATER`): a Wait freezes
  when no updater on the scene names `dt`, and v1 does not mix the two (the freezing case is v2's).
- `setup`: steps before the first play; `timeline`: the steps; `tail`: seconds of the closing wait (0 for none).
  A step is `{"op": "add" | "remove" | "add_foreground", "objs": [...]}`, `{"op": "wait", "t": s}` (a root Wait),
  or `{"op": "play", "items": [node, ...], "pin": None | {"at": s} | {"until": s}}` (a root play; several items
  are the SDK's `Parallel`). A root pin is relative to the scene's start, spelled on the release as the wait that
  leads to it (from the release's own clock, `renderer.time`).
- A node is one of
  - `{"k": "leaf", "cls": C, "objs": [subjects], "target": name | None, "args": [text], "kw": {...}}`;
  - `{"k": "animate", "obj": name, "method": "shift" | "scale" | "set_color", "args": [text], "kw": {...}}`;
  - `{"k": "group", "cls": "AnimationGroup" | "Succession" | "LaggedStart" | "Structural" | "MyParallel" |
    "MySequential", "members": [node, ...], "kw": {...}}` (`kw["group"]`: a name or "empty", an empty `Group()`;
    "Structural" is the release's form of an inner `Parallel`: `group=Group()`, suspension off; "StructuralSeq",
    written only by hand and never sampled, is its form of an inner `Sequential`: `Succession(group=Group())`);
  - `{"k": "map", "cls": "LaggedStartMap", "leaf": C, "over": name, "kw": {...}}`;
  - `{"k": "wrap", "cls": "ChangeSpeed", "speedinfo": [[t, v], ...], "member": node, "kw": {...}}`;
  a leaf may carry `"flags": {"introducer" | "remover": bool}`, set on the built animation (`FLAGS(...)`);
  a node may carry `"pin": {"at": s}` or `{"until": s}` relative to its parent's start, spelled on the release
  as `Succession(Wait(gap), node)`, and on the SDK as `.at` / `.until`, seconds from the scene's start: the two
  agree only where the parent starts at the scene's start in both, so a member pin stands only in a play at the
  scene's start, itself unpinned, under timeline groups that start with it and are unpinned (`pin_problems`). `kw` values are numbers, booleans, the rate names in RATES or object names
  (for `group`). A FadeTransform leaf may carry `"key"`, the SDK's name for its copy (the release has none).
"""

from __future__ import annotations

import json
import random

GRAMMAR_VERSION = "oracle-v1.3"
UPDATER = {"signature": "(m, dt)", "body": "m.shift(RIGHT * dt * 0.1)",
           "why": "every watched updater takes dt in v1, so no Wait freezes while a watched object is on the scene"}
FPS = (10, 30, 60)
# CLOCK reads the scene's clock (time-varying); IDENTITY is an author's `lambda t: t`, which Manim's own `linear`
# is not: `linear` clamps to [0, 1] (`unit_interval`), and under a group's run_time=0 (alpha = t / 0, inf) that
# decides whether the members run (shape 6)
RATES = {"linear": "linear", "smooth": "smooth", "clock": "CLOCK", "identity": "IDENTITY"}
LEAVES = ("Wait", "FadeIn", "FadeOut", "Create", "Write", "Indicate", "Rotate", "MoveAlongPath", "Transform",
          "ReplacementTransform", "TransformMatchingShapes", "FadeTransform", "Alias", "Novel")
MORPHS = ("Transform", "ReplacementTransform", "TransformMatchingShapes", "FadeTransform")
GROUPS = ("AnimationGroup", "Succession", "LaggedStart", "Structural", "MyParallel", "MySequential")
# the release's default run times of the leaves the sampler leaves unset (checked against Manim by release.py)
DEFAULT_RT = {"Wait": 1.0, "FadeIn": 1.0, "FadeOut": 1.0, "Create": 1.0, "Write": 1.0, "Indicate": 1.0,
              "Rotate": 1.0, "MoveAlongPath": 1.0, "Transform": 1.0, "ReplacementTransform": 1.0,
              "TransformMatchingShapes": 1.0, "FadeTransform": 1.0, "Alias": 1.0, "Novel": 1.0, "animate": 1.0}
DEFAULT_LAG = {"AnimationGroup": 0.0, "Succession": 1.0, "LaggedStart": 0.05, "Structural": 0.0, "StructuralSeq": 1.0,
               "MyParallel": 0.0, "MySequential": 1.0, "LaggedStartMap": 0.05}
# v1's features, listed in the manifest as present or not
FEATURES = {
    "leaves": list(LEAVES) + [".animate"], "groups": list(GROUPS) + ["LaggedStartMap"], "wrappers": ["ChangeSpeed"],
    "flags": ["introducer", "remover", "suspend_mobject_updating"], "nesting depth": 4, "plays": [1, 3],
    "items per play": [1, 4],
    "pins": ["at", "until", "root", "member (a play at the scene's start, unpinned, one pin on any path)"],
    "operands": ["reserved in a play: a morph's subject and target and a map's group, which no other animation "
                 "of the play names (as subject, target, map group, Novel's other or an animation group's group=)",
                 "unreserved operands may be shared (two FadeOut(a) in one play)",
                 "one .animate per object per play", "a Wait where no subject is free"], "presence": ["add", "remove"],
    "watched": ["x (stateful)", "g (VGroup) and g0", "y (target or operand only)", "w (named by no animation)"],
    "fps": list(FPS), "observed": ["calls per frame per object and copy, with dt and source", "suspension flag",
                                   "scene list, foreground, draw list after list_update", "watched families"],
    "stage C (v1)": ["add_foreground_mobjects", "remover shorter than a frame", "remover of what nothing showed",
                     "unequal Parallel leaves that introduce or remove", "FadeTransform with a key beside another "
                     "introduction", "chains of ReplacementTransform"],
    "v2 (absent)": ["two .animate of one object in one play", "Transform's inserted copies after the play",
                    "the frozen-Wait rule (dt-less updaters)"],
    "updater": UPDATER,
}

POOL = {  # every sampled case draws from this pool; named cases build their own
    "x": {"cls": "Dot", "at": [0, 0]}, "g": {"cls": "VGroup", "of": ["g0", "g1"]},
    "g0": {"cls": "Dot", "at": [1, 1]}, "g1": {"cls": "Dot", "at": [1, -1]}, "y": {"cls": "Dot", "at": [-2, -1]},
    "w": {"cls": "Dot", "at": [0, -2]}, "a": {"cls": "Square", "at": [-3, 1]}, "b": {"cls": "Circle", "at": [3, 1]},
    "c": {"cls": "Triangle", "at": [0, 2]}, "z": {"cls": "Dot", "at": [2, 2]},
}
WATCHED = ["x", "g", "g0", "y", "w"]
SUBJECTS = ["x", "g", "a", "b", "c", "z"]  # y is reached only as a target, w by nothing
TARGETS = ["y", "a", "b", "c", "z"]
RUN_TIMES = (0.35, 0.5, 0.77, 1.0, 1.3, 2.05)
# draw weights: the commonest classes of the owner's core scenes (playlist run, 09:22Z) most often; the author-class
# templates (shapes 11 to 13), which the SDK answers `Unknown`, rarely
LEAF_W = {"Wait": 5, "FadeIn": 6, "FadeOut": 4, "Create": 3, "Write": 3, "Indicate": 3, "Rotate": 1,
          "MoveAlongPath": 1, "Transform": 0.2, "ReplacementTransform": 2, "TransformMatchingShapes": 1,
          "FadeTransform": 1.5, "Alias": 0.3, "Novel": 0.3}
GROUP_W = {"AnimationGroup": 3, "Succession": 2, "LaggedStart": 3, "Structural": 2, "MyParallel": 0.3,
           "MySequential": 0.3}


def _pick(r, w):
    return r.choices(list(w), weights=list(w.values()))[0]


# ---- spelling
def _kw(kw: dict) -> str:
    out = []
    for k, v in kw.items():
        if k == "group":
            v = "Group()" if v == "empty" else v
        elif k == "rate_func":
            v = RATES[v]
        else:
            v = repr(v)
        out.append(f"{k}={v}")
    return ", ".join(out)


def _join(*parts) -> str:
    return ", ".join(p for p in parts if p)


def release_text(n: dict) -> str:
    """The node's release spelling, an expression over the objects and the release namespace (release.NS)."""
    t = _bare(n)
    pin = n.get("pin")
    if pin:
        gap = pin["at"] if "at" in pin else round(pin["until"] - _dur(n), 9)
        t = f"Succession(Wait({gap!r}), {t})"
    return t


def _bare(n: dict) -> str:
    k = n["k"]
    if k == "leaf":
        ops = list(n.get("objs", []))
        if n.get("target"):
            ops.append(n["target"])
        t = f"{n['cls']}({_join(', '.join(ops), ', '.join(n.get('args', [])), _kw(n.get('kw', {})))})"
        if n.get("flags"):  # set on the built animation: FadeIn and the like pass `introducer` themselves
            t = f"FLAGS({t}, {_kw(n['flags'])})"
        return t
    if k == "animate":
        return f"{n['obj']}.animate({_kw(n.get('kw', {}))}).{n['method']}({', '.join(n.get('args', []))})"
    if k == "group":
        cls, kw = n["cls"], dict(n.get("kw", {}))
        if cls in ("Structural", "StructuralSeq"):
            cls = "AnimationGroup" if cls == "Structural" else "Succession"
            kw = {**kw, "group": "empty", "suspend_mobject_updating": False}
        return f"{cls}({_join(', '.join(release_text(m) for m in n['members']), _kw(kw))})"
    if k == "map":
        return f"LaggedStartMap({_join(n['leaf'], n['over'], _kw(n.get('kw', {})))})"
    if k == "wrap":
        si = "{" + ", ".join(f"{a!r}: {b!r}" for a, b in n["speedinfo"]) + "}"
        return f"ChangeSpeed({_join(release_text(n['member']), 'speedinfo=' + si, _kw(n.get('kw', {})))})"
    raise ValueError(k)


def release_program(case: dict) -> list[dict]:
    """The release's steps: setup, then the timeline, then the closing wait. A play is
    `{"op": "play", "texts": [...], "pin": ...}`, played by release.py with the pin's leading wait."""
    steps = []
    for s in case.get("setup", []) + case["timeline"]:
        if s["op"] == "play":
            steps.append({"op": "play", "texts": [release_text(n) for n in s["items"]], "pin": s.get("pin")})
        else:
            steps.append(dict(s))
    if case.get("tail"):
        steps.append({"op": "wait", "t": case["tail"]})
    return steps


def release_lines(case: dict) -> list[str]:
    """The release program as an author would write it (for reading; release.py plays `release_program`)."""
    out = []
    for s in release_program(case):
        if s["op"] == "play":
            if s["pin"]:
                out.append(f"self.wait(<to {s['pin']}>)")
            out.append(f"self.play({', '.join(s['texts'])})")
        elif s["op"] == "wait":
            out.append(f"self.wait({s['t']!r})")
        else:
            meth = "add_foreground_mobjects" if s["op"] == "add_foreground" else s["op"]
            out.append(f"self.{meth}({', '.join(s['objs'])})")
    return out


SDK_PREAMBLE = """from palladion import *
import palladion.timeline as TL
from palladion import expr as X
from palladion.animation.remove import Remove


class MyParallel(TL.Parallel):  # shape 11: a subclass of a timeline structure
    pass


class MySequential(TL.Sequential):
    pass


Alias = type("Indicate", (Indicate,), {"__module__": Indicate.__module__})  # shape 12: Indicate's own name


class Novel(TL.Animation):  # shape 13: an animation holding its operand in a slot
    __slots__ = ("other",)

    def __init__(self, mobject, other, **kw):
        super().__init__(mobject, **kw)
        self.other = other


IDENTITY = lambda t: t  # noqa: E731
CLOCK = lambda p: X.time()  # noqa: E731  a rate that reads time
"""
SDK_RATES = {"linear": "linear", "smooth": "smooth", "clock": "CLOCK", "identity": "IDENTITY"}


def sdk_text(case: dict, clock: str = "manim") -> str:
    """The case as an SDK scene script defining `s`: the objects keyed by their names, the setup as `s.add` and
    `s.add_foreground_mobjects`, the timeline `Sequential(<play>, ..., Wait(tail))`, a play of several items a
    `Parallel`, a root `Wait`, an `Add` or `Remove` between plays (V5's `Remove`, or the tests' stand-in where the
    head has none), pins as `.at` / `.until`, the structural group a `Parallel`, every morph keyed (`morph_keys`).
    `clock` is the Scene's `frame_clock`: "manim" (Manim's frame counts, the default here) unless the case pins
    an item, which only the "exact" clock places. Flags are passed as the constructors' keywords; one a
    constructor does not take is the SDK's to refuse."""
    keys = {id(n): k for k, n in _morph_nodes(case)}

    def kw(d):
        out = []
        for k, v in d.items():
            if k == "group":
                v = "Group()" if v == "empty" else v
            elif k == "rate_func":
                v = SDK_RATES[v]
            else:
                v = repr(v)
            out.append(f"{k}={v}")
        return ", ".join(out)

    def node(n):
        k = n["k"]
        if k == "leaf":
            ops = list(n.get("objs", []))
            if n.get("target"):
                ops.append(n["target"])
            extra = dict(n.get("kw", {}), **n.get("flags", {}))
            if id(n) in keys:
                extra["key"] = keys[id(n)]
            t = f"{n['cls']}({_join(', '.join(ops), ', '.join(n.get('args', [])), kw(extra))})"
        elif k == "animate":
            t = f"{n['obj']}.animate({kw(n.get('kw', {}))}).{n['method']}({', '.join(n.get('args', []))})"
        elif k == "group" and n["cls"] in ("Structural", "StructuralSeq"):
            t = f"TL.{'Parallel' if n['cls'] == 'Structural' else 'Sequential'}({', '.join(node(m) for m in n['members'])})"
        elif k == "group":
            t = f"{n['cls']}({_join(', '.join(node(m) for m in n['members']), kw(n.get('kw', {})))})"
        elif k == "map":
            t = f"LaggedStartMap({_join(n['leaf'], n['over'], kw(n.get('kw', {})))})"
        else:
            si = "{" + ", ".join(f"{float(a)!r}: {b!r}" for a, b in n["speedinfo"]) + "}"
            t = f"ChangeSpeed({_join(node(n['member']), si, kw(n.get('kw', {})))})"
        pin = n.get("pin")
        if pin and "until" in pin:  # the SDK's fixed content cannot be held to an end: the release's lead-in, spelled
            gap = round(pin["until"] - _dur(n), 9)
            t = f"{t}.until({pin['until']!r})"
            return f"TL.Sequential(Wait({gap!r}), {t})" if gap > 0 else t
        return t + _pin(pin)

    lines = [SDK_PREAMBLE, f"s = TL.Scene(fps={case['fps']}, frame_clock={clock!r})"]
    specs = case["objects"]
    for name, sp in specs.items():
        if sp["cls"] != "VGroup":
            x, y = sp.get("at", [0, 0])
            if sp["cls"] == "Dot":
                lines.append(f"{name} = Dot([{float(x)!r}, {float(y)!r}, 0.0], key={name!r})")
            else:
                lines.append(f"{name} = {sp['cls']}(key={name!r}).move_to([{float(x)!r}, {float(y)!r}, 0.0])")
    for name, sp in specs.items():
        if sp["cls"] == "VGroup":
            lines.append(f"{name} = VGroup({', '.join(sp['of'])})")
    for st in case.get("setup", []):
        meth = "add_foreground_mobjects" if st["op"] == "add_foreground" else st["op"]
        lines.append(f"s.{meth}({', '.join(st['objs'])})")
    parts = []
    for st in case["timeline"]:
        if st["op"] == "play":
            items = [node(n) for n in st["items"]]
            parts.append((items[0] if len(items) == 1 else f"TL.Parallel({', '.join(items)})") + _pin(st.get("pin")))
        elif st["op"] == "wait":
            parts.append(f"Wait({st['t']!r})")
        elif st["op"] in ("add", "remove"):
            parts.append(f"{'Add' if st['op'] == 'add' else 'Remove'}({', '.join(st['objs'])})")
        else:
            raise ValueError(f"{st['op']} inside the timeline")
    if case.get("tail"):
        parts.append(f"Wait({case['tail']!r})")
    lines.append(f"s.timeline = TL.Sequential({', '.join(parts)})")
    return "\n".join(lines) + "\n"


def _pin(pin) -> str:
    if not pin:
        return ""
    return f".at({pin['at']!r})" if "at" in pin else f".until({pin['until']!r})"


def _morph_nodes(case: dict) -> list:
    out, k = [], [0]

    def walk(n):
        if n["k"] == "leaf" and n["cls"] in MORPHS and n["cls"] != "Transform":
            out.append((n.get("key") or f"m{k[0]}", n))
            k[0] += 1
        for m in n.get("members", ()):
            walk(m)
        if "member" in n:
            walk(n["member"])
    for st in case.get("setup", []) + case["timeline"]:
        for n in st.get("items", ()):
            walk(n)
    return out


def morph_keys(case: dict) -> dict:
    """The key the SDK spelling gives each morph leaf (`ReplacementTransform`, `TransformMatchingShapes`,
    `FadeTransform`; `Transform` has no SDK counterpart and is refused as Manim's idiom), in order:
    `{key: (cls, subject, target)}`. A FadeTransform's own `key` is kept; the others are `m0`, `m1`, ..."""
    return {k: (n["cls"], n["objs"][0], n["target"]) for k, n in _morph_nodes(case)}


def has_pin(case: dict) -> bool:
    def walk(n):
        return bool(n.get("pin")) or any(walk(m) for m in n.get("members", ())) or \
            ("member" in n and walk(n["member"]))
    return any(st.get("pin") or any(walk(n) for n in st.get("items", ())) for st in case["timeline"])


# ---- the release's lengths (Manim's arithmetic; release.py asserts each against the built animation)
def duration(n: dict) -> float | None:
    """A node's run time as the release computes it, or None where v1 does not model it (ChangeSpeed off unit
    speed). A pin adds its leading wait."""
    d = _dur(n)
    pin = n.get("pin")
    if pin and d is not None:
        d = (pin["at"] + d) if "at" in pin else max(pin["until"], d)
    return d


def _dur(n: dict) -> float | None:
    k, kw = n["k"], n.get("kw", {})
    if "run_time" in kw:
        return float(kw["run_time"])
    if k in ("leaf", "animate"):
        return DEFAULT_RT[n.get("cls", "animate")]
    if k == "wrap":
        return duration(n["member"]) if all(v == 1 for _t, v in n["speedinfo"]) else None
    if k == "map":
        lag = kw.get("lag_ratio", DEFAULT_LAG["LaggedStartMap"])
        return _lagged([1.0] * 2, lag)  # v1 maps only over g, of two children
    lag = kw.get("lag_ratio", DEFAULT_LAG[n["cls"]])
    ds = [duration(m) for m in n["members"]]
    return None if any(d is None for d in ds) else _lagged(ds, lag)


def _lagged(ds, lag):
    t, end = 0.0, 0.0
    for d in ds:
        end = max(end, t + d)
        t += lag * d
    return end


# ---- the sampler
def sample(seed: int) -> dict:
    """One case from `random.Random(seed)` and nothing else."""
    r = random.Random(seed)
    fps = r.choice(FPS)
    present = [o for o in ("x", "g", "y", "a", "b", "c", "z") if r.random() < 0.6] + ["w"]
    setup = [{"op": "add", "objs": present}]
    if r.random() < 0.25:
        fg = r.sample(present, min(len(present), r.choice((1, 2))))
        setup.append({"op": "add_foreground", "objs": fg})
    timeline = []
    tick = 1.0 / fps
    t_up = 0.0  # a bound on the scene time used so far (`scene_time_bound`): a root pin is drawn only after it
    chain = r.random() < 0.12
    if chain:  # a chain of ReplacementTransform across plays: a -> b -> c -> z -> a ...
        k = r.randint(2, 6)
        seq = ["a", "b", "c", "z"]
        for i in range(k):
            src, dst = seq[i % 4], seq[(i + 1) % 4]
            timeline.append({"op": "play", "items": [_leaf("ReplacementTransform", [src], dst, r, fps)], "pin": None})
            t_up += duration(timeline[-1]["items"][0]) + tick
    for _ in range(r.randint(1, 3)):
        u = r.random()
        if u < 0.15:
            timeline.append({"op": r.choice(("add", "remove")), "objs": [r.choice(SUBJECTS)]})
        elif u < 0.3:
            timeline.append({"op": "wait", "t": r.choice(RUN_TIMES)})
            t_up = None if t_up is None else t_up + timeline[-1]["t"] + tick
        pin = None
        if t_up is not None and r.random() < 0.12:
            pin = {"at": round(t_up + r.choice((0.3, 1.0)), 3)}
        # a member's pin is seconds from the scene's start on the SDK side and from its parent's on the release's:
        # members are pinned only in an unpinned play at the scene's start (`pin_problems`)
        st = {"used": set(), "touched": set(), "animated": set(), "cs": 0}
        at0 = pin is None and all(s["op"] in ("add", "remove") for s in timeline)
        items = [_node(r, fps, 1, st, tl=True, at0=at0) for _ in range(r.randint(1, 4))]
        play = normalize_play({"op": "play", "items": items, "pin": pin})
        timeline.append(play)
        items, pin = play["items"], play["pin"]
        ds = [duration(n) for n in items]
        if t_up is not None:
            start = pin["at"] + tick if pin else t_up
            t_up = start + max(ds) + tick if all(d is not None for d in ds) else None
    for i, (_k, n) in enumerate((k, n) for k, n in _morph_nodes({"timeline": timeline})
                                if n["cls"] == "FadeTransform" and n.get("key")):
        n["key"] = f"k{i}"  # a FadeTransform's own key, one per scene: two would share their copies' node keys
    return {"id": f"v1-{seed}", "version": GRAMMAR_VERSION, "seed": seed, "fps": fps, "objects": dict(POOL),
            "watched": list(WATCHED), "updater": UPDATER["signature"], "setup": setup, "timeline": timeline,
            "tail": 1.0}


PARALLEL = ("Structural", "MyParallel")  # timeline groups whose members start with them
SEQUENTIAL = ("MySequential", "StructuralSeq")  # timeline groups whose first member starts with them


def pin_problems(case: dict) -> list:
    """Where the release's pin and the SDK's mean different times, or no time: a pin whose release origin (its
    parent's start) is not the scene's start, which is the SDK's `.at` / `.until` origin; an `.until` before its
    node's own length (a negative lead-in); a root pin before the scene time already used (`scene_time_bound`). A
    member pin stands only in a play at the scene's start (after nothing but adds and removes), itself unpinned,
    under unpinned timeline groups each starting with the play; so no item carries two pins (a lone item's pin and
    its play's spell as two `.at`s)."""
    out = []
    at0 = True
    tick = 1.0 / case.get("fps", 10)
    t_up = 0.0
    for si, st in enumerate(case["timeline"]):
        if st["op"] != "play":
            at0 = at0 and st["op"] in ("add", "remove")
            if st["op"] == "wait" and t_up is not None:
                t_up += st["t"] + tick
            continue
        ds = [duration(n) for n in st["items"]]
        d = max(ds) if all(x is not None for x in ds) else None
        pin, start = st.get("pin"), t_up
        if pin:
            lead = pin["at"] if "at" in pin else (None if d is None else pin["until"] - d)
            if t_up is None or lead is None or lead < t_up - 1e-9:
                out.append(f"{si}: a root pin at {lead} before the scene time already used ({t_up})")
            start = None if lead is None else lead + tick
        t_up = None if start is None or d is None else start + d + tick

        def walk(n, ok, where):
            pin = n.get("pin")
            if pin and "until" in pin and (_dur(n) is None or pin["until"] < _dur(n) - 1e-9):
                out.append(f"{where}: an .until before its node's own length")
            if pin:
                if not ok:
                    out.append(f"{where}: {n.get('cls', n['k'])} pinned where its parent does not start the scene")
                ok = False  # its members' origin is its own start
            if n["k"] == "group":
                for j, m in enumerate(n["members"]):
                    walk(m, ok and (n["cls"] in PARALLEL or (n["cls"] in SEQUENTIAL and j == 0)), f"{where}.{j}")
            elif n["k"] == "wrap":
                walk(n["member"], False, f"{where}.w")
        for ii, n in enumerate(st["items"]):
            walk(n, at0 and not st.get("pin"), f"{si}.{ii}")
        at0 = False
    return out


def normalize_play(st: dict) -> dict:
    """A play whose one item is a structural group is that group's members (the SDK's root `Parallel` is the play
    itself, whose release spelling is `Scene.play(*members)`, not a structural group inside one); the group's pin
    becomes the play's (never both: `pin_problems`)."""
    while len(st["items"]) == 1 and st["items"][0]["k"] == "group" and st["items"][0]["cls"] == "Structural":
        g = st["items"][0]
        if st.get("pin") and g.get("pin"):
            raise ValueError("a pinned play of one pinned structural group: two pins on one item")
        st = {**st, "items": list(g["members"]), "pin": st.get("pin") or g.get("pin")}
    return st


def normalize(case: dict) -> dict:
    case["timeline"] = [normalize_play(s) if s["op"] == "play" else s for s in case["timeline"]]
    return case


def _rt(r, fps):
    u = r.random()
    if u < 0.1:
        return round(0.5 / fps, 4)  # shorter than a frame
    return r.choice(RUN_TIMES)


def _leaf(cls, objs, target, r, fps, **kw):
    n = {"k": "leaf", "cls": cls, "objs": objs, "target": target, "args": [], "kw": {"run_time": _rt(r, fps), **kw}}
    if cls == "Rotate":
        n["args"] = ["1.0"]
    elif cls == "MoveAlongPath":
        n["args"] = ["Line(LEFT, RIGHT)"]
    return n


def _wait(r, fps):
    return {"k": "leaf", "cls": "Wait", "objs": [], "target": None, "args": [], "kw": {"run_time": _rt(r, fps)}}


def _node(r, fps, depth, st, inside_cs=False, tl=False, at0=False):
    """A node; `st` is the play's: the operands reserved (`used`: a morph's subject and target and a map's group,
    each used by no other animation of the play, since the release cannot replace or remove one object twice at
    once), every animation's subjects (`touched`), the `.animate` subjects (two `.animate`s of one object in one
    play are v2's), and its count of ChangeSpeed (the release refuses two in one play while a dt updater runs, so
    v1 draws at most one). Where no subject is free the node is a Wait. `tl`: the parent is a timeline group (the
    play's `Parallel`, or a structural group), where the SDK's `Parallel` and `Sequential` may stand and an item may
    be pinned; an animation group holds animations only. `at0`: the node would start at the scene's start on both
    sides, where alone a pin means one time on both (`pin_problems`)."""
    u = r.random()
    free = [o for o in SUBJECTS if o not in st["used"]]
    pinned = tl and at0 and r.random() < 0.08  # drawn first: a pinned node's members are not at the scene's start
    if depth < 4 and u < 0.25:
        cls = _pick(r, GROUP_W if tl else {k: v for k, v in GROUP_W.items()
                                           if k not in ("Structural", "MyParallel", "MySequential")})
        kw = {}
        bare = cls in ("Structural", "MyParallel", "MySequential")  # the SDK's Parallel and Sequential take no options
        if not bare and r.random() < 0.4:
            kw["lag_ratio"] = r.choice((0.0, 0.3, 1.0))
        if not bare and r.random() < 0.3:  # an operand too: never a reserved one, and no later morph or map takes it
            kw["group"] = r.choice([o for o in SUBJECTS if o not in st["used"]] + ["empty"])
            if kw["group"] != "empty":
                st["touched"].add(kw["group"])
        if not bare and r.random() < 0.3:  # the time-varying rate (shape 7's) rarely: the SDK aborts on most of them
            kw["rate_func"] = r.choices(("linear", "smooth", "identity", "clock"), weights=(35, 35, 20, 10))[0]
        if not bare and r.random() < 0.2:
            kw["run_time"] = r.choice(RUN_TIMES)
        if not bare and r.random() < 0.01:  # the SDK's AnimationGroup takes no suspension flag: rare, unspellable
            kw["suspend_mobject_updating"] = r.random() < 0.5
        members = []
        for j in range(r.randint(1, 3)):
            m0 = at0 and not pinned and (cls in PARALLEL or (cls in SEQUENTIAL and j == 0))
            members.append(_node(r, fps, depth + 1, st, inside_cs, tl=bare, at0=m0))
        if r.random() < 0.15:  # a zero-length member
            members[0] = {"k": "leaf", "cls": "Wait", "objs": [], "target": None, "args": [], "kw": {"run_time": 0}}
        n = {"k": "group", "cls": cls, "members": members, "kw": kw}
    elif depth < 4 and u < 0.33 and st["cs"] == 0:
        st["cs"] += 1
        n = {"k": "wrap", "cls": "ChangeSpeed", "member": _node(r, fps, depth + 1, st, True),
             "speedinfo": r.choice(([[0, 1], [1, 1]], [[0, 0.5], [1, 1.5]], [[0, 1], [0.5, 2], [1, 1]])), "kw": {}}
    elif u < 0.36 and not inside_cs:  # ChangeSpeed rebuilds a group by its type; LaggedStartMap's refuses
        if "g" in st["touched"]:  # the map's group is its own in the play, as a morph's operands are
            n = _wait(r, fps)
        else:
            n = {"k": "map", "cls": "LaggedStartMap", "leaf": "Indicate", "over": "g",
                 "kw": {"run_time": r.choice(RUN_TIMES)}}
            st["used"].add("g")
            st["touched"].add("g")
    elif u < 0.5:
        subj = [o for o in free if o not in st["animated"]]
        if not subj:
            n = _wait(r, fps)
        else:
            n = {"k": "animate", "obj": r.choice(subj), "method": r.choice(("shift", "scale", "set_color")),
                 "args": [], "kw": {"run_time": r.choice(RUN_TIMES)}}
            n["args"] = {"shift": ["RIGHT"], "scale": ["1.5"], "set_color": ["RED"]}[n["method"]]
            st["animated"].add(n["obj"])
            st["touched"].add(n["obj"])
    else:
        cls = _pick(r, LEAF_W)
        if cls == "Wait":
            n = _wait(r, fps)
        elif cls in MORPHS and not (inside_cs and cls in ("TransformMatchingShapes", "FadeTransform")):
            # a morph's operands are its own in the play (the release cannot replace one object twice at once);
            # ChangeSpeed rebuilds a group by its type, which TransformMatchingShapes and FadeTransform refuse
            sub = [o for o in free if o not in st["touched"]]
            tg = [t for t in TARGETS if t not in st["used"] and t not in st["touched"]]
            s = r.choice(sub) if sub else None
            tg = [t for t in tg if t != s]
            if s is None or not tg:
                return _node(r, fps, depth, st, inside_cs)
            n = _leaf(cls, [s], r.choice(tg), r, fps)
            st["used"] |= {s, n["target"]}
            st["touched"] |= {s, n["target"]}
            if cls == "FadeTransform" and r.random() < 0.5:
                n["key"] = "k"
        elif not free:
            n = _wait(r, fps)
        elif cls in MORPHS:
            n = _leaf("Indicate", [r.choice(free)], None, r, fps)
        elif cls == "Novel":
            other = [t for t in TARGETS if t not in st["used"]]
            n = _leaf(cls, [r.choice(free)], r.choice(other), r, fps) if other else _wait(r, fps)
            if n.get("target"):
                st["touched"].add(n["target"])  # its other is an operand too: no later morph takes it
        else:
            objs = [r.choice(free)]
            if cls == "FadeOut" and r.random() < 0.25:
                objs = sorted(set(objs + [r.choice(free)]))
            n = _leaf(cls, objs, None, r, fps)
        st["touched"] |= set(n.get("objs", []))
        if r.random() < 0.1 and n["cls"] not in ("Wait", "TransformMatchingShapes", "FadeTransform"):
            n["kw"]["suspend_mobject_updating"] = r.random() < 0.5  # the SDK's animation groups take no such flag
        if r.random() < 0.02 and n["cls"] not in ("Wait",):
            n["flags"] = {r.choice(("introducer", "remover")): r.random() < 0.5}
    if pinned:
        if n["k"] == "leaf" and r.random() < 0.5:
            n["pin"] = {"until": round(duration(n) + r.choice((0.3, 0.5)), 3)}
        else:
            n["pin"] = {"at": r.choice((0.3, 1.0))}
    return n


def dumps(case: dict) -> str:
    return json.dumps(case, sort_keys=True, separators=(",", ":"))
