"""The copies a play draws from, and what runs on them (C3 V5's copies class).

Manim draws most plays from copies of their object: `Animation.begin` copies the object
(and a transform its target), then suspends the object, and each frame
`update_mobjects` runs the copies' updaters before `interpolate` draws the object from
them (CE 0.20.1, animation.py and transform.py). A copy carries its object's updaters and
its `updating_suspended` flag as they stood when it was made, so an `.always` follower (or
a number that follows a value) keeps following during its own play wherever its copy is
born live. This build lowers such a follow to a live expression (`updaters.Attachment`) and
draws the play from the object's values, with what follows held by the play's freeze: that
is Manim's frame exactly where no copy the play reads carries a running attachment on a
channel it reads.

**The replay** (`replay`): one run of the release's lifecycle per compile, the producer's
own executor (`calls._Loop`) over every handle the log reaches, making no calls. It records
each copy's birth (`CopyBirth`), one per member of the copied family, in the real order of
the births, the targets no interpolation reads among them: the construction-time copies at
the play's line (before anything of it begins), each begin's copies in Manim's order (a
transform's target and its copy, `Write`'s outline, then the starting copy) before the
begin suspends its object, after the suspension of the group it is in (an introducer
excepted, as the scene-list model reads it). Each birth's snapshot is the member's updater
list and flag as the lifecycle then leaves them: the handles' calls in the script's order,
the timeline's items, the resumes of finished plays (`calls.finish_resumed`'s), recursive.

**The consumption** (`CONSUMES`): which channels each class's interpolation reads from
which copy, by Manim's class: a transform reads every channel from its starting copy and
its target's copy; `Create` and the other partial reveals read points (place and shape)
from the starting copy alone, the paint being the object's own; a homotopy and `Wiggle`
read the starting copy's points and map them; `Write` interpolates outline and starting
copy whole; `Rotating` becomes its starting copy, every channel, before it turns; a class
with no row here is read as reading every channel of its starting copy. Pinned by a
golden of the release per class (`tests/parity/generators/copy_consumption.py`).

**The boundary** (`refuse`, both clocks): refused by name (`FOLLOW_ON_PLAY_COPY`) where a
copy that is not suspended at its birth holds an attachment whose writes meet a channel the
play reads from that copy, or a carrier the play does not copy (a group holding its object)
is not suspended while the play draws a member it writes, and that follow may draw other
than the play's freeze (`_differs`): the copy carries the play's own change in a channel the
follow writes over (`CARRIES`, by the release's class), or something the follow reads may
change over the play. Everything else builds, the freeze being Manim's frame there: the
follow on the copies puts back what is already there. The remedy, `SuspendUpdating(obj)`
before the play and `ResumeUpdating(obj)` after it, builds on both clocks: the copies are
then born suspended,
and the suspension holds what the attachments write (`hold`).
"""

from __future__ import annotations

import itertools
import weakref
from dataclasses import dataclass

from palladion.ir.diagnostics import DiagnosticError

from . import calls
from . import live_copies as LC
from .updaters import UpdaterRefused

# -- channels ---------------------------------------------------------------------------------

# Manim's mobject holds a shape (its points: place, shape, a number's digits, a tracker's
# value) and paint. A node's properties, by the channel they are in Manim; what Manim's
# interpolation does not carry is in none.
PAINT = frozenset({"fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width", "stroke_scale",
                   "opacity", "base_color", "metalness", "roughness", "emission", "color", "illuminance"})
NOT_DRAWN = frozenset({"visible", "z_index", "paint_rank"})
POINTS = frozenset({"points"})
ALL = frozenset({"points", "paint"})


def channel(prop: str) -> str | None:
    """The channel a node property is in Manim ("points" or "paint"), None for one no
    interpolation carries."""
    if prop in NOT_DRAWN:
        return None
    return "paint" if prop in PAINT else "points"


# -- the copies of the classes the table does not bind ----------------------------------------

_START = LC._START
_TARGET_AT_BEGIN = LC._TARGET_AT_BEGIN
_TARGET_COPY = LC._TARGET_COPY
_TARGET_GIVEN = LC._TARGET_GIVEN
_TARGET_COPY_GIVEN = LC._TARGET_COPY_GIVEN
_TRANSFORM_AT_BEGIN = LC.Row(True, (_START, _TARGET_AT_BEGIN, _TARGET_COPY))
_SELF_TARGET = LC.Row(True, (_START, _TARGET_COPY))  # a Transform whose target is its object (left out)
_ANIMATION = LC.Row(True, (_START,))

# Manim 0.20.1's class -> its row, the table's (`live_copies.TABLE`) first; for the classes the
# producer does not place, what the release's class makes (each a subclass of `Animation`,
# whose `begin` makes the starting copy, or of `Transform`, whose `begin` makes its target and
# its copy first).
ROWS: dict[str, LC.Row] = {
    # `ApplyMethod` and its subclasses make their target in `Transform.begin` (`create_target`)
    "ApplyMethod": _TRANSFORM_AT_BEGIN, "ApplyPointwiseFunction": _TRANSFORM_AT_BEGIN,
    "ApplyComplexFunction": _TRANSFORM_AT_BEGIN, "ApplyMatrix": _TRANSFORM_AT_BEGIN,
    "ApplyPointwiseFunctionToCenter": _TRANSFORM_AT_BEGIN, "FadeToColor": _TRANSFORM_AT_BEGIN,
    "ScaleInPlace": _TRANSFORM_AT_BEGIN, "ShrinkToCenter": _TRANSFORM_AT_BEGIN, "Restore": _TRANSFORM_AT_BEGIN,
    "ApplyFunction": _TRANSFORM_AT_BEGIN, "CyclicReplace": _TRANSFORM_AT_BEGIN, "Swap": _TRANSFORM_AT_BEGIN,
    "SpinInFromNothing": _SELF_TARGET,
    "ClockwiseTransform": LC.TABLE["Transform"], "CounterclockwiseTransform": LC.TABLE["Transform"],
    "TransformFromCopy": LC.Row(True, (_START, _TARGET_GIVEN, _TARGET_COPY_GIVEN)),
    "Uncreate": LC.TABLE["Create"], "ShowPartial": LC.TABLE["Create"], "ShowPassingFlash": LC.TABLE["Create"],
    "DrawBorderThenFill": LC.TABLE["Write"], "Unwrite": LC.TABLE["Write"],
    "SpiralIn": _ANIMATION, "ShowIncreasingSubsets": _ANIMATION, "ShowSubmobjectsOneByOne": _ANIMATION,
    "Homotopy": _ANIMATION, "ComplexHomotopy": _ANIMATION, "SmoothedVectorizedHomotopy": _ANIMATION,
    "ApplyWave": _ANIMATION, "Wiggle": _ANIMATION, "Rotating": _ANIMATION,
    # their object's updating left running (`suspend_mobject_updating=False`); PhaseFlow copies nothing
    "MoveAlongPath": LC.Row(False, (_START,)), "PhaseFlow": LC.Row(False, ()),
    # `Add`: its begin, finish and `update_mobjects` do nothing (animation.py:709-719): no copy
    "Add": LC.Row(False, ()),
    **LC.TABLE,
}

_TRANSFORM_READS = {"start": ALL, "target_copy": ALL}

# Manim 0.20.1's class -> {copy kind: the channels its interpolation reads from that copy}. A
# class not here reads every channel of its starting copy (`consumes`).
CONSUMES: dict[str, dict[str, frozenset]] = {
    **{name: _TRANSFORM_READS for name, row in ROWS.items() if any(k == "target_copy" for _, k, _ in row.copies)},
    "FadeTransform": {"start": ALL, "ending": ALL},
    # `ShowPartial.interpolate_submobject`: `pointwise_become_partial(starting_submobject, ...)`
    **{name: {"start": POINTS} for name in ("Create", "Uncreate", "ShowPartial", "ShowPassingFlash")},
    # `DrawBorderThenFill.interpolate_submobject`: partial outline, its style, then outline to start
    **{name: {"start": ALL, "outline": ALL} for name in ("Write", "Unwrite", "DrawBorderThenFill")},
    # `Homotopy.interpolate_submobject`, `Wiggle.interpolate_submobject`: the start's points, mapped
    **{name: {"start": POINTS} for name in ("Homotopy", "ComplexHomotopy", "SmoothedVectorizedHomotopy",
                                            "ApplyWave", "Wiggle")},
    # `Rotating.interpolate_mobject`: `become(starting_mobject)`, then the turn
    "Rotating": {"start": ALL},
    # these read no copy: the object itself (`MoveAlongPath`, `PhaseFlow`), its own members
    # (`ShowIncreasingSubsets`), a function (`UpdateFromFunc`), a Dot of its own (`FocusOn`)
    **{name: {} for name in ("MoveAlongPath", "PhaseFlow", "ShowIncreasingSubsets", "ShowSubmobjectsOneByOne",
                             "UpdateFromFunc", "UpdateFromAlphaFunc", "FocusOn", "Wait", "Add")},
}


def consumes(name: str) -> tuple[dict, bool]:
    """`({copy kind: channels}, recorded)`: what Manim's class `name` reads from each copy,
    and whether that is this table's record (else every channel of its starting copy)."""
    got = CONSUMES.get(name)
    return ({"start": ALL}, False) if got is None else (got, True)


# Manim 0.20.1's class -> {copy kind: what of the play's own change that copy carries}: "play",
# the channels the play writes (its change is built into that copy); a set of channels, those
# whatever the play writes; a kind not listed carries none (a copy of the object or of the
# author's target as it is). A class not here is read as carrying the play's change in every
# copy (`carries`): a follow on such a copy is refused wherever the play writes a channel it
# writes.
_PLAY = "play"
_MADE_TARGET = {"target": _PLAY, "target_copy": _PLAY}
CARRIES: dict[str, dict[str, object]] = {
    # the target the play makes, and `Transform.begin`'s copy of it (transform.py:204):
    # `.animate`'s target is the object's copy with the methods applied at the line
    # (`_MethodAnimation`, transform.py:442), `Indicate.create_target` (indication.py:164),
    # `FadeOut.create_target` (fading.py:187), `ApplyMethod.create_target` (transform.py:488)
    # and its subclasses, `ApplyFunction.create_target` (transform.py:628), `CyclicReplace`
    # (transform.py:741), `Rotate.create_target` (rotation.py:176)
    **{name: _MADE_TARGET for name in (
        "_MethodAnimation", "MoveToTarget", "Indicate", "FadeOut", "Rotate", "ApplyMethod",
        "ApplyPointwiseFunction", "ApplyPointwiseFunctionToCenter", "ApplyComplexFunction", "ApplyMatrix",
        "FadeToColor", "ScaleInPlace", "ShrinkToCenter", "Restore", "ApplyFunction", "CyclicReplace", "Swap")},
    # the starting copy the play alters, its target the object itself: `FadeIn.create_starting_mobject`
    # (fading.py:142, faded and shifted), `GrowFromPoint.create_starting_mobject` (growing.py:93,
    # scaled to nothing at the point; GrowFromCenter, GrowFromEdge and SpinInFromNothing its
    # subclasses), `GrowArrow.create_starting_mobject` (growing.py:206)
    **{name: {"start": _PLAY} for name in ("FadeIn", "GrowFromPoint", "GrowFromCenter", "GrowFromEdge",
                                           "GrowArrow", "SpinInFromNothing")},
    # the author's target and the object as they are: `Transform.begin` copies the given target
    # (transform.py:204), the starting copy is the object's (animation.py:265)
    **{name: {} for name in ("Transform", "ReplacementTransform", "TransformFromCopy", "ClockwiseTransform",
                             "CounterclockwiseTransform")},
    # a reveal draws its object from the starting copy as made (animation.py:265,
    # `ShowPartial.interpolate_submobject`, creation.py:102)
    **{name: {} for name in ("Create", "Uncreate", "ShowPartial", "ShowPassingFlash")},
    # `DrawBorderThenFill.get_outline` (creation.py:257): the outline is the object's copy with
    # no fill and its stroke set, paint only
    **{name: {"outline": frozenset({"paint"})} for name in ("Write", "Unwrite", "DrawBorderThenFill")},
}


# A number's `set_value` (Manim's `add_updater(lambda m: m.set_value(...))`) rebuilds its digits
# and restates, from the copy it runs on, that copy's own place at the edge it is fixed by
# (`move_to(move_to_point, edge_to_fix)`, numbers.py:296), its size, read from its height
# (`font_size`, numbers.py:140 and :295), and its own style on every member (`init_colors()`,
# numbers.py:308). A copy changed as a whole by a translation, a scale by one factor or a paint
# change of it and every member alike already wears what that restates, so a still number's
# follow writes over none of it (`_restated`); a rotation, a stretch, or a member changed apart
# from the number (Write's outline, creation.py:257) it does write over. The release's classes
# whose copy is changed so (`_create_faded_mobject`, fading.py:77, a shift, a scale and
# `VMobject.fade`, vectorized_mobject.py:544, on the family; `Indicate.create_target`,
# indication.py:164, a scale and `set_color`; `FadeToColor`, transform.py:543), and `.animate`'s
# methods that change the number so (`WHOLE_METHODS`, each on the family). Each is admitted on a
# release row, a still following number changed so, live and held agreeing (`play_copies.json`'s
# `n_num_fadein`, `n_num_fadeout`, `c_number_*`).
WHOLE = frozenset({"FadeIn", "FadeOut", "Indicate", "FadeToColor"})
WHOLE_METHODS = frozenset({"shift", "move_to", "next_to", "to_edge", "to_corner", "align_to", "set_x", "set_y",
                           "set_z", "scale", "set_color", "set_fill", "set_stroke", "set_opacity", "fade"})


def carries(name: str, kind: str):
    """What the copy `kind` of Manim's class `name` carries of the play's own change
    (`CARRIES`): "play", a set of channels, or an empty set."""
    got = CARRIES.get(name)
    if got is None:
        return _PLAY
    return got.get(kind, frozenset())


# Manim's base `Animation` (the timeline's, played as it is): the begin's starting copy
# (animation.py:205), whose updaters `update_mobjects` runs (animation.py:300-311), read by
# nothing (`interpolate_submobject` does nothing, animation.py:354-362). An author's subclass of
# it is not it (`manim_class`).
ROWS["Animation"], CONSUMES["Animation"], CARRIES["Animation"] = _ANIMATION, {}, {}

# Manim 0.20.1's animation classes (manim/animation/*.py), by name: an SDK class of one of these
# names plays as it (`_registry`); an author's subclass of one plays as none (`manim_class`).
MANIM_CLASSES = frozenset({
    "Wait", "Add", "AnimationGroup", "Succession", "LaggedStart", "LaggedStartMap", "ShowPartial", "Create",
    "Uncreate", "DrawBorderThenFill", "Write", "Unwrite", "SpiralIn", "ShowIncreasingSubsets", "AddTextLetterByLetter",
    "RemoveTextLetterByLetter", "ShowSubmobjectsOneByOne", "AddTextWordByWord", "TypeWithCursor", "UntypeWithCursor",
    "_Fade", "FadeIn", "FadeOut", "GrowFromPoint", "GrowFromCenter", "GrowFromEdge", "GrowArrow", "SpinInFromNothing",
    "FocusOn", "Indicate", "Flash", "ShowPassingFlash", "ShowPassingFlashWithThinningStrokeWidth", "ApplyWave",
    "Wiggle", "Circumscribe", "Blink", "Homotopy", "SmoothedVectorizedHomotopy", "ComplexHomotopy", "PhaseFlow",
    "MoveAlongPath", "ChangingDecimal", "ChangeDecimalToValue", "Rotating", "Rotate", "Broadcast", "ChangeSpeed",
    "TransformMatchingAbstractBase", "TransformMatchingShapes", "TransformMatchingTex", "Transform",
    "ReplacementTransform", "TransformFromCopy", "ClockwiseTransform", "CounterclockwiseTransform", "MoveToTarget",
    "_MethodAnimation", "ApplyMethod", "ApplyPointwiseFunction", "ApplyPointwiseFunctionToCenter", "FadeToColor",
    "ScaleInPlace", "ShrinkToCenter", "Restore", "ApplyFunction", "ApplyMatrix", "ApplyComplexFunction",
    "CyclicReplace", "Swap", "TransformAnimations", "FadeTransform", "FadeTransformPieces", "UpdateFromFunc",
    "UpdateFromAlphaFunc", "MaintainPositionRelativeTo"})
# the SDK's classes Manim names otherwise: `.animate`, `MatrixTransform` (an alias of
# ApplyMatrix), Broadcast's members (`Restore`, specialized.py) and Blink's (`UpdateFromFunc`,
# indication.py:709)
ALIASES = {"AnimationBuilder": "_MethodAnimation", "MatrixTransform": "ApplyMatrix", "_Restore": "Restore",
           "_SetOpacity": "UpdateFromFunc"}
# the SDK's own plays, which no Manim scene writes: drawn as this build defines them, from no copy
SDK_OWN = frozenset({"Do", "SpringTo", "Hold"})


# the SDK's modules that define its plays (`_registry`)
_SDK_MODULES = (
    "palladion.animation.add", "palladion.animation.do", "palladion.animation.creation", "palladion.animation.fading",
    "palladion.animation.growing", "palladion.animation.indication", "palladion.animation.movement",
    "palladion.animation.rotation", "palladion.animation.specialized", "palladion.animation.speedmodifier",
    "palladion.animation.spring", "palladion.animation.transform", "palladion.animation.movement_warp",
    "palladion.animation.homotopies", "palladion.animation.phaseflow", "palladion.animation.pointwise",
    "palladion.morph.transform", "palladion.morph.kin", "palladion.morph.fade", "palladion.morph.matching",
    "palladion.mobject.animate", "palladion.timeline.animation", "palladion.timeline.composition",
    "palladion.tex.changing")
_REGISTRY: dict = {}


def _registry() -> dict:
    """The SDK's play classes, by identity, to the Manim class each plays as: each class the
    modules of `_SDK_MODULES` define whose name (through `ALIASES`) is one of the release's
    (`MANIM_CLASSES`) or the SDK's own (`SDK_OWN`), and the timeline's `Animation`."""
    if not _REGISTRY:
        import importlib

        for mod in _SDK_MODULES:
            m = importlib.import_module(mod)
            for v in vars(m).values():
                if isinstance(v, type) and v.__module__ == m.__name__:
                    n = ALIASES.get(v.__name__, v.__name__)
                    if n in SDK_OWN or n in MANIM_CLASSES:
                        _REGISTRY[v] = n
        from palladion.timeline.animation import Animation

        _REGISTRY[Animation] = "Animation"  # Manim's base, played as it is (`ROWS["Animation"]`)
    return _REGISTRY


@dataclass(frozen=True)
class Unplaced:
    """What `manim_class` gives for an item whose class is none of the SDK's own plays: no row
    is looked up by it, and it equals no class name. `name` is the item's class's name, for
    messages only (an author's class named `Create` is not Create); `nearest` the name of the
    first of the SDK's own classes its MRO reaches, None where none."""

    name: str
    nearest: str | None

    def __str__(self) -> str:
        return self.name


def manim_class(item):
    """The Manim class `item` plays as: its class itself, by identity, where that is one of
    the SDK's registered plays (`_registry`); else `Unplaced`. An author's subclass is not its
    base, even one that changes nothing: Manim draws it from the copies its own code makes,
    which no CE row records."""
    reg = _registry()
    n = reg.get(type(item))
    if n is not None:
        return n
    return Unplaced(type(item).__name__, next((c.__name__ for c in type(item).__mro__[1:] if c in reg), None))


# The classes whose copies the release's golden pins, each by a per-class row of
# `play_copies.json` (its live and suspended frames, which `test_the_consumption_table_is_the_releases`
# holds the model's rows to): a play of one of these over an object or target that carries an
# updater builds; a play of any other is refused (`PLAY_COPIES_UNMODELLED`). The SDK's own plays,
# which no Manim scene writes, draw from no copy (`SDK_OWN`).
CE_ROWS = frozenset({
    "_MethodAnimation", "Indicate", "Rotate", "FadeIn", "FadeOut", "GrowFromCenter", "Create", "Uncreate", "Write",
    "DrawBorderThenFill", "Homotopy", "ApplyWave", "Wiggle", "Rotating", "ApplyPointwiseFunction", "ApplyMatrix",
    "FadeToColor", "ScaleInPlace", "MoveAlongPath", "Animation", "Add", "Transform", "ReplacementTransform",
    "TransformFromCopy", "ClockwiseTransform", "CounterclockwiseTransform", "GrowFromPoint", "GrowFromEdge",
    "SpinInFromNothing", "ShrinkToCenter", "ApplyComplexFunction", "ComplexHomotopy", "PhaseFlow", "ShowPassingFlash",
    "Unwrite", "FocusOn", "GrowArrow", "CyclicReplace", "Swap"})


def placed(name: str) -> bool:
    """Whether a CE row places the copies of class `name` (`CE_ROWS`; else refused where they
    carry)."""
    return name in SDK_OWN or (name in CE_ROWS and name in ROWS and name not in UNMODELLED)


# The keywords of Manim's `Animation` each class's CE row was made with (`play_copies.json`'s
# per-class `params`, which `test_the_proved_keywords_are_the_releases` holds this to): a play
# of a placed class builds over a follower only with these, each read from the instance (the rate
# function by identity). `_FROM_LENGTH`: Write's lag ratio counted from its members, as the
# row's was (creation.py `Write._from_length`).
_FROM_LENGTH = "from length"
_BASE_KEYWORDS = {"rate_func": "smooth", "lag_ratio": 0.0, "reverse_rate_function": False,
                  "suspend_mobject_updating": True, "remover": False, "introducer": False}
_KEYWORDS = {
    "Indicate": {"rate_func": "there_and_back"},
    "FadeIn": {"introducer": True},
    "FadeOut": {"remover": True},
    **{n: {"introducer": True} for n in ("GrowFromCenter", "GrowFromPoint", "GrowFromEdge", "SpinInFromNothing",
                                         "GrowArrow")},
    "Create": {"lag_ratio": 1.0, "introducer": True},
    "Uncreate": {"lag_ratio": 1.0, "reverse_rate_function": True, "remover": True},
    "Write": {"rate_func": "linear", "lag_ratio": _FROM_LENGTH, "introducer": True},
    "Unwrite": {"rate_func": "linear", "lag_ratio": _FROM_LENGTH, "reverse_rate_function": True, "remover": True},
    "DrawBorderThenFill": {"rate_func": "double_smooth", "introducer": True},
    "Rotating": {"rate_func": "linear"},
    "MoveAlongPath": {"suspend_mobject_updating": False},
    "PhaseFlow": {"rate_func": "linear", "suspend_mobject_updating": False},
    "ShowPassingFlash": {"remover": True, "introducer": True},
    "FocusOn": {"remover": True},
    # Manim's Add reports `suspend_mobject_updating=True` and suspends nothing whatever it says (its begin
    # does nothing, animation.py:709-719; the row's `suspends`), which the SDK's Add holds as False
    "Add": {"introducer": True, "suspend_mobject_updating": False},
}
PROVED = {name: {**_BASE_KEYWORDS, **_KEYWORDS.get(name, {})} for name in CE_ROWS}

# The classes whose play told not to suspend (`suspend_mobject_updating=False`) this build draws as
# Manim does, each to the CE row that proves it (`play_copies.json`): `s_<class>`, the play over a
# square following a still dot's place and a constant opacity, or `s2_<class>`, over the place
# alone (`.animate` with a paint method), matched frame for frame. Every other class that suspends
# is refused told not to, its rows showing why: Manim draws it otherwise (Create, Uncreate,
# ShowPassingFlash on `s_`; Write, Unwrite, DrawBorderThenFill on `s2_`; the morphs, whose node is
# not the object), or the copies' refusal meets it on both shapes. MoveAlongPath, PhaseFlow and Add
# do not suspend in their own rows.
NON_SUSPENDING = {"Animation": "s_Animation", "CyclicReplace": "s_CyclicReplace", "Swap": "s_Swap",
                  "FocusOn": "s_FocusOn", "FadeIn": "s2_FadeIn", "FadeOut": "s2_FadeOut",
                  "FadeToColor": "s2_FadeToColor", "_MethodAnimation": "s2__MethodAnimation"}

# Each class's arguments beside an updater: the CE row where an argument other than the class's
# default writes the channel the follower's updater writes (`play_copies.json`), which this build
# draws as Manim does or refuses, so any values of them build. A class with no such row is held to
# its per-class row's own argument values until one exists (none is today).
SAME_CHANNEL = {
    "_MethodAnimation": "w_animate_shift_place", "Indicate": "w_indicate_colour", "Rotate": "w_rotate_place",
    "FadeIn": "w_fadein_shift_place", "FadeOut": "w_fadeout_shift_place",
    "GrowFromCenter": "w_grow_from_center_colour", "Write": "w_write_colour", "Unwrite": "w_unwrite_colour",
    "DrawBorderThenFill": "w_draw_border_colour", "Homotopy": "w_homotopy_place", "ApplyWave": "w_apply_wave_place",
    "Wiggle": "w_wiggle_place", "Rotating": "y_rotating_still", "ApplyPointwiseFunction": "w_pointwise_place",
    "ApplyMatrix": "x_apply_matrix_place", "FadeToColor": "w_fade_to_colour", "ScaleInPlace": "w_scale_in_place",
    "MoveAlongPath": "w_move_along_path_place", "Transform": "w_transform_place",
    "ReplacementTransform": "w_replacement_transform_place", "TransformFromCopy": "w_transform_from_copy_place",
    "ClockwiseTransform": "w_clockwise_transform_place",
    "CounterclockwiseTransform": "w_counterclockwise_transform_place", "GrowFromPoint": "w_grow_from_point_place",
    "GrowFromEdge": "w_grow_from_edge_place", "SpinInFromNothing": "w_spin_in_place",
    "ApplyComplexFunction": "w_complex_function_place", "ComplexHomotopy": "w_complex_homotopy_place",
    "PhaseFlow": "w_phase_flow_place", "ShowPassingFlash": "w_passing_flash_place", "GrowArrow": "w_grow_arrow_colour",
    "CyclicReplace": "w_cyclic_replace_place", "Swap": "w_swap_place",
}
# the classes whose arguments write nothing of what they draw of the object: none but the object,
# or (FocusOn) only a Dot of its own, which carries no author's updater
NO_ARGUMENTS = frozenset({"Animation", "Add", "Create", "Uncreate", "ShrinkToCenter", "FocusOn"})

# The classes this build draws as Manim does at `rate_func=linear`, by the suspension the play has, each to
# the CE row that proves it (`play_copies.json`), over a follower of a still dot's place: `l_<class>` at the
# class's own suspension (`l3_` for FadeIn and FadeOut with no shift; `.animate` with a paint method),
# `l2_<class>` told not to suspend. Every other class not linear already is refused at linear, its `l_` row
# showing why: the copies' refusal meets it there, or (the morphs) its node is not the object.
LINEAR = {
    "_MethodAnimation": {True: "l__MethodAnimation", False: "l2__MethodAnimation"},
    "FadeIn": {True: "l3_FadeIn", False: "l2_FadeIn"}, "FadeOut": {True: "l3_FadeOut", False: "l2_FadeOut"},
    "FadeToColor": {True: "l_FadeToColor", False: "l2_FadeToColor"},
    "Animation": {True: "l_Animation", False: "l2_Animation"}, "FocusOn": {True: "l_FocusOn", False: "l2_FocusOn"},
    "Create": {True: "l_Create"}, "Uncreate": {True: "l_Uncreate"},
    "DrawBorderThenFill": {True: "l_DrawBorderThenFill"},
    "ShowPassingFlash": {True: "l_ShowPassingFlash"}, "MoveAlongPath": {False: "l_MoveAlongPath"},
    "CyclicReplace": {False: "l2_CyclicReplace"}, "Swap": {False: "l2_Swap"},
}

# Arguments a same-channel row does not prove, refused over a carrier other than at their default: a fade's
# scale (its row proves a shift), which this build composes with a stepped follower's place about another point
# than the copy Manim scales (`o_FadeIn_dot`: a Dot at 0.4 drawn at x = -0.8 where Manim draws it at -2)
UNPROVED_ARGUMENTS = {"FadeIn": {"scale_factor": ("scale", 1, "o_FadeIn_dot")},
                      "FadeOut": {"scale_factor": ("scale", 1, "o_FadeIn_dot")}}

# The point functions, refused over a follower of the object's place (its points) whatever else holds: the
# suspension remedy draws the frame after the play where the function left the object, off the follow Manim's
# finish resumes (`q2_<class>`, over a square; `d2_<class>`, over a Dot), so no form of it builds yet
POINT_FUNCTIONS = frozenset({"ApplyComplexFunction", "ApplyPointwiseFunction", "ComplexHomotopy"})

# the SDK's groups, which play at their class's default rate (linear, as Manim's) unless told otherwise
_GROUPS = frozenset({"AnimationGroup", "Succession", "LaggedStart", "LaggedStartMap"})

# The objects each class's rows played (`play_copies.json`, each row's `played`), by shape: a class and its
# members' shapes, as Manim names them (`shape`). A play is admitted over these alone, as `(subject, target)`,
# the target where the class takes one of the author's (Manim's order: TransformFromCopy's object is the target
# it animates). The class rows play a square (an Arrow for GrowArrow, FocusOn its own Dot, CyclicReplace and
# Swap the group of the square and a circle, the morphs into a circle); FadeIn and FadeOut, which the owner's
# scenes play over other carriers, have rows over a Dot (`d_`), a Text (`t_`), a VGroup of squares (`v_`) and a
# Group of a square and a ValueTracker (`g_`), each refused on its copies as the square is and its remedy drawn
# as Manim's held frames.
_SQUARE, _CIRCLE, _DOT = ("Square", ()), ("Circle", ()), ("Dot", ())
_ARROW = ("Arrow", (("ArrowTriangleFilledTip", ()),))
_TEXT = ("Text", (("VMobjectFromSVGPath", ()),))
_PAIR = ("Group", (_CIRCLE, _SQUARE))
_MORPHS = frozenset({"Transform", "ReplacementTransform", "TransformFromCopy", "ClockwiseTransform",
                     "CounterclockwiseTransform"})
SUBJECTS = {name: {({"FocusOn": _DOT, "GrowArrow": _ARROW, "CyclicReplace": _PAIR, "Swap": _PAIR}.get(name, _SQUARE),
                    _CIRCLE if name in _MORPHS else None): (name,)} for name in CE_ROWS}
for _name in ("FadeIn", "FadeOut"):
    SUBJECTS[_name].update({(_DOT, None): (f"d_{_name}", f"d2_{_name}"), (_TEXT, None): (f"t_{_name}", f"t2_{_name}"),
                            (("VGroup", (_SQUARE,)), None): (f"v_{_name}", f"v2_{_name}"),
                            (("Group", (_SQUARE, ("ValueTracker", ()))), None): (f"g_{_name}",)})
# the owner's carrier plays as they run (V10): a Text of three letters, a stepped follower, under FadeIn; a
# ValueTracker, a stepped follower, under FadeOut
SUBJECTS["FadeIn"][(_TEXT, None)] += ("o_FadeIn_text",)
SUBJECTS["FadeOut"][(("ValueTracker", ()), None)] = ("o_FadeOut_tracker",)
# a ValueTracker under `.animate`, following a constant or a still dot (`vt_`, `vt2_`)
SUBJECTS["_MethodAnimation"][(("ValueTracker", ()), None)] = ("vt__MethodAnimation", "vt2__MethodAnimation")
# a number following a still value (its digits MathTex members, each a part of one path, which `_SlotGlyph`
# stands for) under its own fades and reveal (`n_num_*`; the reveal refused on its outline) and the changes made
# to it as a whole (`c_number_*`; a change off that list refused on the method); and a Variable (`Variable(1,
# "x")`, its label a MathTex of a part and of the "=" MathTex, its number following its still tracker) under the
# same plays, played whole (`n_var_*`; its Unwrite, which Manim draws from an outline whose copied number is
# restyled and re-laid, matches no row and is refused by name)
_PART = ("MathTexPart", (("VMobjectFromSVGPath", ()),))
_DIGIT = ("MathTex", (_PART,))
_NUMBER = ("DecimalNumber", (_DIGIT,))
_VARIABLE = ("Variable", tuple(sorted({("MathTex", tuple(sorted({_PART, _DIGIT}))), _NUMBER})))
_WHOLE_METHODS = ("move_to", "next_to", "align_to", "to_edge", "to_corner", "set_x", "set_y", "set_z", "scale",
                  "set_color", "set_fill", "set_stroke", "set_opacity", "fade")
for _shape, _rows in ((_NUMBER, {"FadeIn": "n_num_fadein", "FadeOut": "n_num_fadeout", "Write": "n_num_write",
                                 "Indicate": "c_number_indicate", "FadeToColor": "c_number_FadeToColor",
                                 "shift": "c_number_shift", **{c: f"c_number_{c}" for c in _WHOLE_METHODS}}),
                      (_VARIABLE, {"FadeIn": "n_var_FadeIn", "FadeOut": "n_var_FadeOut", "Write": "n_var_Write",
                                   "Indicate": "n_var_Indicate", "FadeToColor": "n_var_FadeToColor",
                                   "shift": "n_var__MethodAnimation", **{c: f"n_var_{c}" for c in _WHOLE_METHODS}})):
    for _name, _row in _rows.items():
        _key = _name if _name in SUBJECTS else "_MethodAnimation"
        SUBJECTS[_key][(_shape, None)] = (*SUBJECTS[_key].get((_shape, None), ()), _row)
# the SDK's classes Manim names otherwise: a Text's glyph, an equation's glyph and its part; and those Manim
# makes of more parts: a number's digit, a MathTex of one part in Manim
_MANIM_NAMES = {"TextGlyph": "VMobjectFromSVGPath", "TexGlyph": "VMobjectFromSVGPath", "TexSelection": "MathTexPart"}
_MANIM_TREES = {"_SlotGlyph": _DIGIT}

# The leaves: this build's own classes, by identity, of one path with no members, whose copies and their
# updates are class-generic (`GENERALISATIONS`' "leaves"): none defines VMobject's copy, interpolation, become or
# family methods (`LEAF_METHODS`), here or in the pinned release (`play_copies.json` `leaves`). A leaf subject
# stands for its class row's square where that class's rows over a second leaf, a Dot (`d_<class>`,
# `d2_<class>`), draw Manim's frames as the square's do (`LEAF_CLASSES`).
LEAF_NAMES = ("VMobject", "Polygram", "Polygon", "Rectangle", "Square", "Triangle", "RegularPolygon", "Arc", "Circle",
              "Dot", "Ellipse", "Line")
LEAF_METHODS = ("copy", "__deepcopy__", "interpolate", "interpolate_color", "become", "get_family",
                "family_members_with_points", "add", "remove", "add_to_back", "align_family", "align_points",
                "pointwise_become_partial", "set_submobjects")
# every class with Dot rows (a morph's also of a Dot into a square, `d3_<class>`, for its leaf target) but those
# whose Dot rows Manim draws otherwise: the point functions, whose remedy draws the frame after the play off by
# the function's displacement, over the Dot as over the square (`q2_<class>`). No Dot row runs for GrowArrow
# (an arrow's own) or Transform (the SDK never plays it); CyclicReplace and Swap play a group, never a leaf
# (their Dot rows play a Group of it and a circle, refused as that tree).
LEAF_CLASSES = frozenset(CE_ROWS) - {"ApplyComplexFunction", "ApplyPointwiseFunction", "ComplexHomotopy",
                                     "GrowArrow", "Transform", "CyclicReplace", "Swap"}


def leaf_classes() -> dict:
    """`LEAF_NAMES`' classes of this build, by identity: `{class: name}`."""
    from palladion.geometry import arc, line, polygram
    from palladion.mobject.vmobject import VMobject

    where = {"VMobject": VMobject, "Line": line.Line, **{n: getattr(polygram, n) for n in (
        "Polygram", "Polygon", "Rectangle", "Square", "Triangle", "RegularPolygon")},
        **{n: getattr(arc, n) for n in ("Arc", "Circle", "Dot", "Ellipse")}}
    return {where[n]: n for n in LEAF_NAMES}


def _leaf(x) -> bool:
    """Whether `x` is a leaf: one of `LEAF_NAMES`' classes exactly, holding no member."""
    from palladion.mobject.membership import members_now

    try:  # declaring nothing, so no author's state changes under the emitter's trace
        return type(x) in leaf_classes() and not members_now(x)
    except Exception:  # noqa: BLE001
        return False


def shape(x) -> tuple:
    """`x`'s shape as the rows record a subject: its class as Manim names it, and its members' shapes, each
    kind once, sorted (how many members, and in what order, are not read: `GENERALISATIONS`), the members
    the object holds now, declaring none (a Text whose letters are not declared yet is Manim's Text of
    letter paths). A class
    not the SDK's own (an author's, even a subclass of one), or an object whose members cannot be read
    (a Text with no typesetting provider), is named as such, and so matches no row."""
    cls = type(x)
    module = getattr(cls, "__module__", "")
    own = module.startswith("palladion.") and ".tests" not in module
    name = _MANIM_NAMES.get(cls.__name__, cls.__name__) if own else f"{cls.__name__} (an author's class)"
    from palladion.mobject.membership import members_now
    from palladion.text.text import Text

    try:  # what is there, declaring nothing (a Text's letters are declared on demand)
        members = tuple(members_now(x)) if hasattr(x, "_submobjects") else ()
    except Exception:  # noqa: BLE001 - its members unreadable here: no row is known to match it
        return (f"{name} (its members unread)", ())
    if own and cls is Text and not members and getattr(x, "_glyphs", None) is None:
        return _TEXT  # its letters not declared yet: in Manim, its members, one path each
    if own and not members and cls.__name__ in _MANIM_TREES:
        return _MANIM_TREES[cls.__name__]
    kinds = {shape(m) for m in members}
    if own and _parts_undeclared(x, members):  # in Manim, its parts are its members: each a part of paths
        kinds.add(_PART)
    return (name, tuple(sorted(kinds)))


# The characters of a TeX string each of which Manim's MathTex draws as at least one path, wherever it stands
# alone or among the others (no control sequence, group, script, alignment or space): a part made of them holds
# paths, and its kind is `_PART`
_INKED = frozenset("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789=+-<>()[]|/*!?.,;:'")


def _parts_undeclared(x, members) -> bool:
    """Whether `x` is an equation of parts (the SDK's MathTex, Manim's MathTex of MathTexParts) whose parts it
    does not hold yet, and whose parts' tree its arguments alone fix: it declares them on demand, and what it
    holds now is only what was added to it (a Variable's "=" on its label). Its arguments fix that tree where
    each is a string of `_INKED` characters, so that Manim makes one part of paths for it (`_PART`), and nothing
    splits them further (no `substrings_to_isolate` or `tex_to_color_map`). Its `tex_strings` are already split
    at `{{ }}` groups as Manim splits them (`tex.source.split_double_braces`); braces a `{{` keeps where it opens
    no group are not `_INKED`. Any other equation keeps the members it holds, and matches no row."""
    from palladion.tex.mathtex import MathTex
    from palladion.tex.parts import TexSelection

    if not (isinstance(x, MathTex) and type(x)._PARTS) or any(isinstance(m, TexSelection) for m in members):
        return False
    if x.substrings_to_isolate or x.tex_to_color_map:
        return False
    return bool(x.tex_strings) and all(s and set(s) <= _INKED for s in x.tex_strings)


def _subject(name, x):
    """The object a play of class `name` draws, in Manim's role (TransformFromCopy's is its target)."""
    return getattr(x, "target_mobject" if name == "TransformFromCopy" else "mobject", None)


def _as_leaves(name, x, drawn) -> tuple:
    """`drawn` with a leaf subject read as its class row's square, and a morph's leaf target as its circle
    (`LEAF_NAMES`): the rows over a second leaf, a Dot (`d_`, `d2_`) and a Dot into a square (`d3_`), stand
    behind them."""
    obj = getattr(x, "target_mobject" if name == "TransformFromCopy" else "mobject", None)
    target = getattr(x, "mobject" if name == "TransformFromCopy" else "target_mobject", None)
    return (_SQUARE if obj is not None and _leaf(obj) else drawn[0],
            (_CIRCLE if _leaf(target) else drawn[1]) if name in _MORPHS and target is not None else drawn[1])


def _played_shape(name, x) -> tuple:
    """The `(subject, target)` a play of class `name` draws, in Manim's roles."""
    obj, target = getattr(x, "mobject", None), getattr(x, "target_mobject", None)
    if name == "TransformFromCopy":
        obj, target = target, obj
    return (None if obj is None else shape(obj), shape(target) if name in _MORPHS and target is not None else None)


# What the admission does not read, each with its reason and the test that holds it (`test_play_copies.py`)
GENERALISATIONS = {
    "run time and name": ("A play's run time and name decide when it draws, not which copies its class makes "
                          "or what they run; the rows' plays run one second.",
                          "test_a_plays_run_time_and_name_are_not_read_by_its_admission"),
    "argument values": ("A class's arguments are free where its same-channel row puts an argument other than its "
                        "default on the very channel the follower's updater writes (`SAME_CHANNEL`), the one place "
                        "an argument changes what the copies run against, or where its arguments write nothing of "
                        "what it draws of the object (`NO_ARGUMENTS`).",
                        "test_an_argument_beside_an_updater_on_its_channel_is_refused_or_manims_frames"),
    "any follow": ("The follow's own function is checked per call by the emitter's trace comparison (its "
                   "argument as the object against it as a copy), and where it writes what the play writes, the "
                   "same-channel rows prove the channel's overlap. Of the three kinds of updater whose calls "
                   "differ under copies, one without dt builds as Manim draws it under FadeIn, FadeOut and "
                   "Animation (`k_plain_`); one taking dt (`k_dt_`) and one keeping its state outside the object, "
                   "advanced once per live copy (`k_state_`), are excluded by name: the emitter refuses each "
                   "first (BAKE_NEEDS_RUNNER), so neither reaches the copies' admission.",
                   "test_each_kind_of_updater_builds_as_manim_draws_it_or_the_emitter_refuses_it"),
    "leaves": ("Copies and their updates are class-generic for a leaf with no members: a leaf (`LEAF_NAMES`, "
               "this build's own classes by identity, never an author's subclass) defines none of VMobject's copy, "
               "interpolation, become or family methods, here or in the release, so its class row's square stands "
               "for it, for each class whose rows over a second leaf, a Dot, draw Manim's frames (`LEAF_CLASSES`).",
               "test_each_leaf_defines_none_of_vmobjects_copy_interpolation_become_or_family_methods"),
    "member count": ("A subject's members are read by kind, not by number or order: Manim copies every member "
                     "alike, and the copies' rule reads each member's updaters on its own, so a Text of two "
                     "letters and one of twenty make the same kind of copies.",
                     "test_a_subject_is_its_class_and_its_members_kinds"),
}




def admits(compiler, item) -> tuple | None:
    """None where a play of `item` over an object or target that carries an updater is the one
    its class's CE rows record: `item` is exactly one of the SDK's classes that has a row
    (`placed`), plays the keywords that row was made with (`PROVED`) and arguments its rows
    prove (`SAME_CHANNEL`, `NO_ARGUMENTS`), over a subject (and target) of a shape its rows
    played (`SUBJECTS`), and every group above it plays at its class's default rate, not reversed. Else
    `(why, detail)`: "subclass" (detail: the nearest SDK class, or None), "class", a keyword's
    name, "subject" (detail: the `(subject, target)` shape), or "group" (detail: the group)."""
    from palladion import rate
    from palladion.timeline.animation import played

    x = played(item)
    name = manim_class(x)
    if isinstance(name, Unplaced):
        return ("subclass", name.nearest)
    if not placed(name):
        return ("class", None)
    if name in SDK_OWN:
        return None
    for key, want in PROVED[name].items():
        got = getattr(x, key, _BASE_KEYWORDS[key])
        if key == "rate_func":
            ok = got is getattr(rate, want) or (got is rate.linear and getattr(
                x, "suspend_mobject_updating", True) in LINEAR.get(name, {}))
        elif key == "suspend_mobject_updating" and got is False and name in NON_SUSPENDING:
            ok = True
        elif want == _FROM_LENGTH:
            ok = "_lag_ratio" not in vars(x) or _same(got, x._from_length()[1])
        else:
            ok = _same(got, want)
        if not ok:
            return (key, None)
    for attr, (_, default, _) in UNPROVED_ARGUMENTS.get(name, {}).items():
        if not _same(getattr(x, attr, default), default) and getattr(x, attr, default) != default:
            return ("argument", attr)
    drawn = _played_shape(name, x)
    if drawn not in SUBJECTS[name] and not (name in LEAF_CLASSES and _as_leaves(name, x, drawn) in SUBJECTS[name]):
        return ("subject", drawn)
    places = getattr(compiler, "places", {})
    place = places.get(id(item)) or places.get(id(x))
    g = place.parent if place is not None else None
    while g is not None:
        if getattr(g, "reverse_rate_function", False) or (
                getattr(g, "rate_func", None) is not None
                and (_registry().get(type(g)) not in _GROUPS or g.rate_func is not rate.linear)):
            return ("group", g)
        place = places.get(id(g))
        g = place.parent if place is not None else None
    return None


def _same(a, b) -> bool:
    """`a` is the value `b`: the same object, or equal values of one type (a bool is not 1)."""
    if a is b:
        return True
    if type(a) is not type(b) and not (isinstance(a, (int, float)) and isinstance(b, (int, float))
                                       and not isinstance(a, bool) and not isinstance(b, bool)):
        return False
    try:
        return bool(a == b)
    except (TypeError, ValueError):
        return False


# -- the births --------------------------------------------------------------------------------

def _given(model):
    """The object Manim's target is, for a class given one: `TransformFromCopy(source, target)` is
    `Transform(target, source)` (transform.py:310), so its target, the object `target_copy`
    copies, is the source, where the SDK's item holds it as `mobject`."""
    from palladion.timeline.animation import played

    if model.item is not None and manim_class(model.item) == "TransformFromCopy":
        return played(model.item).mobject
    return calls._Loop._target(model)


@dataclass(frozen=True, eq=False)
class CopyBirth:
    """One member of one copy a play makes (Manim's `Mobject.copy` of the object's family).

    - `order`: its place among the scene's births, in the release's order.
    - `child`: the index of the root child (`calls.root_children`) it is born in.
    - `play`: the SDK leaf item (as played) that makes it.
    - `made`: "construction" (the play's line), "begin", or "given" (a copy of the author's
      target, made at the begin).
    - `role`: the copy's kind ("start", "target", "target_copy", "outline", "ending").
    - `attribute`: Manim's attribute holding the copy.
    - `source`: a weak reference to the object this member copies.
    - `path`: the member's path inside the play's copy (indices down the members), `()` the
      copy itself.
    - `parent`: the role of the copy it is copied from (a target's copy from "target"), None
      where it is copied from the object.
    - `suspended`: Manim's `updating_suspended` it inherits.
    - `attached`: the member's updater list at its birth, in Manim's order, duplicates kept:
      `Attachment`s and functions alike.
    - `reads`: the channels the play's interpolation reads from this copy (`CONSUMES`),
      empty where none.
    - `recorded`: whether `reads` is the table's record of the class."""

    order: int
    child: int
    play: object
    made: str
    role: str
    attribute: str
    source: object
    path: tuple
    parent: str | None
    suspended: bool
    attached: tuple
    reads: frozenset
    recorded: bool = True


@dataclass(frozen=True, eq=False)
class Uncopied:
    """A carrier the play does not copy, holding the object it draws: a group whose updaters
    Manim's scene pass runs on it each frame after the play's `interpolate`. `path` is the
    play's object inside the carrier's family."""

    child: int
    play: object
    carrier: object  # weakref.ref
    path: tuple
    attached: tuple


@dataclass(frozen=True, eq=False)
class Flowed:
    """A play that moves its object's points itself each frame and leaves its updating
    running (`PhaseFlow`, `FLOWS`), on a member carrying an attachment that writes its place
    or shape: Manim runs the follow on the member after each step, on what the step left."""

    child: int
    play: object
    member: object  # weakref.ref
    attachment: object


# Manim's classes that step their object's own points each frame without copying it, their
# object's updaters left running (`suspend_mobject_updating=False` by default)
FLOWS = frozenset({"PhaseFlow"})

# Manim's classes whose copies this build has no row for: `FadeTransform` draws
# `Group(mobject, target_mobject.copy())` (transform.py:846), copied at its line, ghosted and
# copied again at its begin, each running what it carries; `FadeTransformPieces` its subclass.
# Refused by name where the object's family or its target's carries a live attachment
# (`Unmodelled`), until a row of the release places them.
UNMODELLED = frozenset({"FadeTransform", "FadeTransformPieces"})


@dataclass(frozen=True, eq=False)
class Unmodelled:
    """A play of a class this build has no row for (`UNMODELLED`, or one `placed` does not
    place), whose object's or target's family holds `member`, carrying the updater
    `attachment` (an `Attachment` or a stepped function) attached at `site`, suspended or not;
    or a play nested in a play (`nested`), its member not suspended, carrying an `Attachment`."""

    child: int
    play: object
    member: object  # weakref.ref
    attachment: object
    site: tuple = ("<unknown>", 0)
    nested: bool = False
    why: str = "class"  # what `admits` gives: "class", "subclass", a keyword's name, or "group"
    detail: object = None  # the nearest SDK class's name, or the group


@dataclass(frozen=True, eq=False)
class Stopped:
    """An attachment Manim stops outside a `SuspendUpdating` item's span, its carrier then
    drawn: cleared (`clear_updaters()`, `ClearUpdaters`) or suspended on the handle
    (`suspend_updating()`) at `site`, before the root child `play` at index `child`, which
    neither resumes nor suspends the carrier itself."""

    child: int
    play: object
    carrier: object  # weakref.ref
    attachment: object
    how: str  # "cleared" | "suspended"
    site: tuple
    survivors: tuple = ()  # the attachments the carrier runs still, attached after the clear


@dataclass
class Lifecycle:
    births: list
    uncopied: list
    flowed: list = None
    stopped: list = None
    unmodelled: list = None
    # the `.animate` plays whose object is suspended as they begin (by their group's begin): where
    # Manim's ApplyMethod form, which makes its target there, draws the play alone
    held_at_begin: frozenset = frozenset()


class _Replay(calls._Loop):
    """The producer's executor (`calls._Loop`) run for the births: every attached function
    counts (an `.always` included), no call is made or placed, no class is refused for its
    calls, and a play's frames drive only the groups' control (a `Succession`'s hand-offs)."""

    def __init__(self, compiler, kids, handles: dict):
        super().__init__(compiler, None, kids, handles)
        self.births: list = []
        self.uncopied: list = []
        self.flowed: list = []
        self.stopped: list = []
        self.unmodelled: list = []
        self._item_held: set = set()  # ids a `SuspendUpdating` item suspends, until resumed
        self._stop_site: dict = {}  # id(carrier) -> the site of the clear or suspension that stops it
        self._order = itertools.count()
        self._made: dict = {}  # (id(leaf), kind) -> the births of that copy, for its copy's (`recopy`)
        self._playing: list = []  # the leaves begun in the current root child
        self.held_at_begin: set = set()  # `Lifecycle.held_at_begin`
        from .updaters import attachments

        # (id(carrier), id(updater)) -> where it was attached, from the one record (a timeline item's site included)
        self._added_at = {(id(u.h), id(u.fn)): u.site for u in attachments(compiler, list(handles.values()))}

    # the producer's seams
    def counts(self, fn) -> bool:
        return True

    def row(self, name: str):
        return ROWS.get(name)

    def _unbound(self, model, name: str, what: str, objs=None) -> None:
        return None

    def stop(self) -> None:
        self.lists_stopped = True

    def call(self, handle, fn, bound, dt: float, role: str) -> None:
        return None

    def count(self, child):
        from palladion.timeline.animation import Wait

        self._check_stopped(child)
        if isinstance(child, Wait):
            return 0
        try:
            return self.c.frames(child)
        except ValueError:  # an elastic length: the solve's; the hand-offs are sampled instead
            return None

    def static(self, child) -> bool:
        return True

    def name_of(self, item) -> str:
        return manim_class(item)

    def update(self, obj, dt: float, recursive: bool = True) -> None:
        return None

    def update_copy(self, cp, dt: float) -> None:
        return None

    def begin(self, a) -> None:
        if isinstance(a, calls._Leaf):
            self._check_unmodelled(a)  # before the begin suspends its object
        super().begin(a)
        if isinstance(a, calls._Leaf):
            self._check_flowed(a)
            self._playing.append(a)
            if self._in_frames:
                self._check_uncopied(a)

    _in_frames = False

    def frames(self, child, anims: list, n) -> None:
        for a in self._playing:
            self._check_uncopied(a)
        self._in_frames = True
        steps = n if n is not None else 1024
        for j in range(steps):
            for a in anims:
                if n is None:
                    alpha = j / steps
                else:
                    alpha = j * self.T / a.run_time if a.run_time else 1.0
                self.interpolate(a, alpha, j)
        self._in_frames = False
        self._playing = []
        self.frame += steps

    def end(self, anims: list) -> None:
        super().end(anims)
        self._playing = []

    # the births
    def born(self, a, made: str) -> None:
        name = manim_class(a.item)
        if made == "begin" and name == "_MethodAnimation" and a.subject is not None and self.susp.get(id(a.subject)):
            self.held_at_begin.add(id(a.item))
        reads, recorded = consumes(name)
        copies = [c for c in a.row.copies if c[2] == made or (made == "begin" and c[2] == "given")]
        if made == "begin":  # Manim's order: `Transform.begin` and `DrawBorderThenFill.begin` copy first
            copies.sort(key=lambda c: c[1] == "start")
        for attribute, kind, how in copies:
            if how == "given" and kind == "target":
                continue  # the author's target itself, not a copy
            if kind == "target_copy" and how != "given":
                out = [self._birth(b.source(), a, how if how != "construction" else "begin", kind, attribute, b.path,
                                   "target", b.suspended, b.attached, reads, recorded)
                       for b in self._made.get((id(a), "target"), ())]
            elif how == "given":
                target = _given(a.model)
                out = [] if target is None else self._walk(a, target, "given", kind, attribute, "target", reads,
                                                           recorded)
            else:
                out = self._walk(a, a.subject, how, kind, attribute, None, reads, recorded)
            self._made[(id(a), kind)] = out
            self.births.extend(out)

    def _walk(self, a, obj, made, kind, attribute, parent, reads, recorded) -> list:
        out = []

        def walk(x, path) -> None:
            out.append(self._birth(x, a, made, kind, attribute, path, parent, bool(self.susp.get(id(x))),
                                   tuple(self.ups.get(id(x), ())), reads, recorded))
            for i, m in enumerate(self.members(x)):
                walk(m, path + (i,))

        if obj is not None:
            walk(obj, ())
        return out

    def _birth(self, x, a, made, kind, attribute, path, parent, suspended, attached, reads, recorded) -> CopyBirth:
        return CopyBirth(next(self._order), self.at, a.item, made, kind, attribute, _ref(x), tuple(path), parent,
                         suspended, tuple(attached), frozenset(reads.get(kind, ())), recorded)

    # the lifecycle's edits that stop an attachment, read for `Stopped`
    def start(self) -> None:
        from .updaters import _events

        for h in self.handles.values():
            for e in _events(h):
                if e.kind in ("clear", "suspend") and not e.item:
                    self._stop_site[id(h)] = e.site
        super().start()

    def body(self, item) -> None:
        from .updaters import _family, _UpdaterItem

        super().body(item)
        if isinstance(item, _UpdaterItem) and item.kind in ("clear", "suspend", "resume"):
            for m in _family(item.mobject, item.recursive):
                if item.kind == "suspend":
                    self._item_held.add(id(m))
                elif item.kind == "resume":
                    self._item_held.discard(id(m))
                else:
                    self._stop_site[id(m)] = item.site

    def resume(self, obj) -> None:
        self._item_held.discard(id(obj))
        super().resume(obj)

    def _check_stopped(self, child) -> None:
        """Before a root child of positive length: an attachment that Manim no longer runs
        (cleared, or its carrier suspended other than by a `SuspendUpdating` item, whose span
        the suspension's hold covers), its carrier on the lists, while the child does not
        suspend the carrier itself (a play on it, whose freeze is Manim's frame)."""
        from .updaters import _events, _expr_form

        on = self.sl.get_mobject_family_members()
        held = None
        for cid, x in self.handles.items():
            if cid not in on:
                continue
            ever = [e.fn for e in _events(x) if e.kind == "add" and _expr_form(e.fn)]
            if not ever:
                continue
            now = [f for f in self.ups.get(cid, ()) if _expr_form(f)]
            gone = [f for f in ever if not any(f is g for g in now)]  # cleared, whatever was attached after
            how = "cleared" if gone else "suspended" if self.susp.get(cid) and cid not in self._item_held else None
            if how is None:
                continue
            if held is None:  # a play on the carrier: its freeze is Manim's frame there
                held = {id(h) for h in calls.finish_resumed(child)}
            if cid in held:
                continue
            self.stopped.append(Stopped(self.at, child, weakref.ref(x), (gone or now)[0], how,
                                        self._stop_site.get(cid, ("<unknown>", 0)), tuple(now) if gone else ()))

    # a play stepping its object's points, its updating left running
    def _check_flowed(self, a) -> None:
        from .updaters import _expr_form

        if manim_class(a.item) not in FLOWS or a.suspends or a.subject is None:
            return
        stack = [a.subject]
        while stack:
            x = stack.pop()
            stack.extend(self.members(x))
            if self.susp.get(id(x)):
                continue
            for f in self.ups.get(id(x), ()):
                if _expr_form(f) and any(channel(prop) == "points" for _, prop, _ in f.writes):
                    self.flowed.append(Flowed(self.at, a.item, _ref(x), f))
                    return

    # a play its class's CE row does not record, on a family that carries a follow
    def _check_unmodelled(self, a) -> None:
        from palladion.timeline.animation import Parallel, Sequential, played

        from .updaters import _expr_form

        it = played(a.item)
        nested = isinstance(it, (Parallel, Sequential))  # a container inside a play: its leaves are not placed
        why = None if nested else admits(self.c, a.item)
        point = not nested and why is None and manim_class(it) in POINT_FUNCTIONS
        if not nested and why is None and not point:
            return
        if point:  # admitted, but no form of it over a follower of its place builds (`POINT_FUNCTIONS`)
            why = ("point", None)
        stack = [x for leaf in (_items(it) if nested else [it])
                 for x in (getattr(leaf, "mobject", None), getattr(leaf, "target_mobject", None)) if x is not None]
        while stack:
            x = stack.pop(0)
            stack.extend(self.members(x))
            if point:  # a follow that writes its points, or one whose writes this build cannot read
                f = next((f for f in self.ups.get(id(x), ())
                          if getattr(f, "writes", None) is None
                          or any(channel(prop) == "points" for _, prop, _ in f.writes)), None)
            elif nested:  # the members' copies are suspended with them: the remedy's
                if self.susp.get(id(x)):
                    continue
                f = next((f for f in self.ups.get(id(x), ()) if _expr_form(f)), None)
            else:  # not recorded: whatever it copies runs any updater, suspended or not, unknown
                f = next(iter(self.ups.get(id(x), ())), None)
            if f is not None:
                self.unmodelled.append(Unmodelled(self.at, a.item, _ref(x), f, self._site(x, f), nested,
                                                  *(why or ("class", None))))
                return

    def _site(self, x, f) -> tuple:
        """Where `f` was attached to `x`: its own line, else the one record's (`attachments`:
        the handle's call or the timeline's item that added it)."""
        return getattr(f, "site", None) or self._added_at.get((id(x), id(f)), ("<unknown>", 0))

    # a group holding the play's object, not copied by the play
    def _check_uncopied(self, a) -> None:
        from .updaters import _expr_form

        subject = a.subject
        if subject is None or not reads_any(a):
            return
        on = self.sl.get_mobject_family_members()
        for cid, carrier in self.handles.items():
            if carrier is subject or self.susp.get(cid) or cid not in on:
                continue
            fns = tuple(f for f in self.ups.get(cid, ()) if _expr_form(f))
            if not fns:
                continue
            path = self._path(carrier, subject)
            if not path:
                continue
            if any(q[:len(path)] == path or path[:len(q)] == q for f in fns for q, _, _ in f.writes):
                self.uncopied.append(Uncopied(self.at, a.item, weakref.ref(carrier), path, fns))

    def _path(self, top, x):
        """`x`'s path inside `top`'s family as the lists hold it, None where it is not in it."""
        stack = [(top, ())]
        seen = set()
        while stack:
            y, p = stack.pop()
            if y is x:
                return p
            if id(y) in seen:
                continue
            seen.add(id(y))
            stack.extend((m, p + (i,)) for i, m in enumerate(self.members(y)))
        return None


def reads_any(a) -> bool:
    """Whether leaf `a`'s class draws its object (a play the object's family is drawn by)."""
    reads, _ = consumes(manim_class(a.item))
    return bool(reads) and a.suspends


def _ref(x):
    try:
        return weakref.ref(x)
    except TypeError:
        return lambda: x


def _handles(compiler, handles) -> dict:
    """Every handle whose log the lifecycle reads: the scene's handles and their families,
    and the objects of the timeline's updater items."""
    from .updaters import _LOG, _UpdaterItem

    out: dict = {}
    tops = [*handles, *(it.mobject for it in compiler.items if isinstance(it, _UpdaterItem))]
    for h in tops:
        for x in h.get_family():
            if id(x) not in out and (x.__dict__.get(_LOG) or x is h):
                out[id(x)] = x
    return out


def replay(compiler, handles=None) -> Lifecycle:
    """The scene's copies' births in the release's order (`CopyBirth`), and the carriers its
    plays do not copy (`Uncopied`): one run per compile, of the producer's executor."""
    got = compiler.__dict__.get("_copies_lifecycle")
    if got is not None:
        return got
    if handles is None:  # the plan's (`refuse`, asked first)
        handles = compiler.__dict__.get("_copies_handles", ())
    loop = _Replay(compiler, calls.root_children(compiler), _handles(compiler, handles))
    loop.run()
    got = compiler.__dict__["_copies_lifecycle"] = Lifecycle(loop.births, loop.uncopied, loop.flowed, loop.stopped,
                                                             loop.unmodelled, frozenset(loop.held_at_begin))
    return got


def resolve(compiler, item) -> list:
    """The births of `item`'s leaves whose copy the member's interpolation reads (`reads`
    not empty), in the release's order."""
    leaves = _leaves(item)
    return [b for b in replay(compiler).births if id(b.play) in leaves and b.reads]


def _items(item) -> list:
    """`item` and every item it holds, as played."""
    from palladion.timeline.animation import played

    out, stack = [], [item]
    while stack:
        x = played(stack.pop())
        out.append(x)
        stack.extend((*getattr(x, "items", ()), *getattr(x, "animations", ())))
    return out


def _leaves(item) -> set:
    from palladion.timeline.animation import played

    out, stack = set(), [item]
    while stack:
        x = played(stack.pop())
        out.add(id(x))
        stack.extend((*getattr(x, "items", ()), *getattr(x, "animations", ())))
    return out


# -- the boundary ------------------------------------------------------------------------------

def _carriers(compiler, handles, stepped: bool = False) -> bool:
    """Whether a handle carries an `Attachment`, or with `stepped` any updater: a handle's or
    one the timeline adds (`AddUpdater`), read from the scene's one record of what is attached
    (`updaters.attachments`)."""
    from .updaters import _expr_form, attachments

    return any(stepped or _expr_form(u.fn) for u in attachments(compiler, list(_handles(compiler, handles).values())))


def note(compiler, handles) -> None:
    """At the plan: the handles the replay reaches (`replay`), the scene's in update order."""
    compiler.__dict__["_copies_handles"] = list(handles)


def refuse(compiler, handles) -> None:
    """Refuses, by name, the first play (in the release's order of births) that draws from a
    copy running an attachment on a channel it reads from that copy, or whose object's
    uncopied holder runs one that writes it (this module's docstring), where that follow may
    draw other than the play's freeze (`_differs`). Asked once the leaves' clips are written,
    which the two predicates read. Nothing where no handle carries an attachment."""
    compiler.__dict__.setdefault("_copies_handles", list(handles))
    if not _carriers(compiler, handles, stepped=True):
        return
    from .updaters import _expr_form

    life = replay(compiler, handles)
    found = []  # (root child, kind's rank, the refusal): the earliest play's first
    for b in life.births:
        if b.suspended or not b.reads:
            continue
        for f in b.attached:
            if not _expr_form(f):
                parent = next((p for p in life.births if p.play is b.play and p.child == b.child
                               and p.role == b.parent and p.path == b.path), None) if b.parent else None
                hit = _stepped_hit(compiler, b, parent, life)
                if hit:
                    found.append((b.child, 0, CopyRefused(_stepped_birth_text(b, f, hit, parent, life), b.play.site)))
                    break
                continue
            hit = [(q, prop, k) for q, prop, k in f.writes if channel(prop) in b.reads]
            why = _differs(compiler, f, b.play, carries(manim_class(b.play), b.role)) \
                if hit else None
            if why is not None:
                parent = next((p for p in life.births if p.play is b.play and p.child == b.child
                               and p.role == b.parent and p.path == b.path), None) if b.parent else None
                if id(b.play) in life.held_at_begin and "construction" in (b.made, parent and parent.made):
                    why += _GROUP_FORMS
                found.append((b.child, 0, CopyRefused(_birth_text(b, f, hit, parent) + why, f.site)))
                break
    for u in life.uncopied:
        why = next((w for w in (_differs(compiler, f, u.play, _PLAY) for f in u.attached) if w is not None), None)
        if why is not None:
            found.append((u.child, 1, CopyRefused(_uncopied_text(u) + why, u.attached[0].site)))
    found += [(w.child, 2, CopyRefused(_flowed_text(w), w.attachment.site)) for w in life.flowed or ()]
    # a class no row places comes first at its play: no form of it builds, whatever else is refused there
    found += [(w.child, 2 if w.nested else -1, (CopyRefused if w.nested else UnmodelledRefused)(
        _unmodelled_text(w), w.site)) for w in life.unmodelled or ()]
    found += [(w.child, 3, StoppedRefused(_stopped_text(w), w.site)) for w in life.stopped or ()]
    found += _constant_restores(compiler, handles)  # no form of it builds: first at its play
    if found:
        raise min(found, key=lambda x: x[:2])[2]


# -- where a follow on the copies draws other than the freeze ---------------------------------

def _stepped_hit(compiler, b: CopyBirth, parent, life) -> list:
    """The properties of the copied member that a stepped updater (an `add_updater` callback,
    not an `.always`) writes and the play reads, where the copy is a group member's target made
    at the play's line, before its group suspends the object (`held_at_begin`): Manim runs the
    callback on that copy every frame of the group, which this build's step, split around the
    group's freeze, does not (the stepped emitter places a live play's own copies itself)."""
    if id(b.play) not in life.held_at_begin or "construction" not in (b.made, parent and parent.made):
        return []
    member = b.source()
    if member is None:
        return []
    keys = compiler.__dict__.get("_stepped", set())
    return sorted({prop for n, _ in _paths(member).values() for x in _subtree(n) for nid, prop in keys
                   if nid == id(x) and channel(prop) in b.reads})


def _differs(compiler, f, play, carried) -> str | None:
    """Why attachment `f`, running on a copy of `play` that carries `carried` of the play's
    own change (`carries`; on the holder the play does not copy, "play"), may draw other than
    the play's freeze, as a sentence of fact; None where it cannot, and the freeze is Manim's
    frame. It can where (i) the copy carries the play's change in a channel the follow writes
    over (with "play", a channel the play writes on the follow's carrier), or (ii) something
    the follow reads may change over the play's window
    (the copy follows it there, the freeze does not): a writer of it that the timeline's
    structure does not order before or after the play (the play's own clips included), the
    scene's time, an updater that steps it, or a value this compile cannot read as still,
    which is named as such. A play of one frame is asked the same as any other."""
    carrier = f.carrier() if f.carrier is not None else None
    if carrier is None:
        return None
    from palladion.timeline.animation import played

    from .updaters import _play

    at = compiler.member_group.get(id(play), play)
    nodes = {p: n for n, p in _paths(carrier).values()}
    family = {id(x): x for n in nodes.values() for x in _subtree(n)}
    wrote = {channel(prop) for _, prop, _ in f.writes} - {None}

    def its(w) -> bool:
        return w is play or played(w) is play

    # (i) the play's own change, carried in the copy, in a channel the follow writes over
    over = set(wrote)
    if carried == _PLAY and _restates_number(f, carrier) and _whole(play):
        over = set()  # a still number's place, size and style, restated as the copy wears them
    if carried == _PLAY:
        for (nid, prop), ws in getattr(compiler, "authors", {}).items():
            if nid in family and channel(prop) in over and any(its(w) for w in ws):
                return (f" {_play(play)} itself writes {_node_name(family[nid], compiler)}'s {prop}, in the "
                        f"{_CHANNEL[channel(prop)]} the follow writes over on the copy each frame.")
    elif carried & over:
        ch = sorted(carried & over)[0]
        out = (f" {_play(play)} makes that copy with its own {_CHANNEL[ch]}, which the follow writes over each "
               "frame.")
        if ch == "paint" and _restates_number(f, carrier):
            # the release's row `n_num_write`: set_value's init_colors() (numbers.py:308) puts the
            # number's own stroke, width 0, on the outline's digits
            out += (" So Manim's own frame draws the outline at width 0, and the remedy's at its stroke width, "
                    "2 by default, as this build does.")
        return out
    # (ii) what the follow reads, over the play's window
    def overlaps(w) -> bool:
        return its(w) or not (compiler.before(w, at) or compiler.before(play, w))

    return _reads_varying(compiler, f, nodes, overlaps, its, "while the play may run", "over the play")


def _reads_varying(compiler, f, nodes, overlaps, its, when: str, over: str) -> str | None:
    """Why what attachment `f` (its carrier's nodes by member path, `nodes`) reads may change in
    a window, as a sentence of fact; None where it cannot: a writer of it that `overlaps` says
    may run in the window (`its`: the window's own play, named without its line), the scene's
    time, an updater that steps it, or a value this compile cannot read as still. `when` names
    a writer's place in the window, `over` the window."""
    from .updaters import _play

    roots = []
    for q, prop, _ in f.writes:
        n = nodes.get(q)
        if n is not None:
            roots += _exprs_of(n, prop)
    own = {(id(nodes[q]), prop) for q, prop, _ in f.writes if q in nodes}
    varies = _stepped(compiler)
    seen: set = set()
    stack = [(e, None) for e in _live_reads(roots)]
    while stack:
        e, via = stack.pop()
        what = "the scene's time" if e.owner is None or getattr(e, "op", None) == _time_op() else None
        if what is not None:
            return f" The follow reads the scene's time{_via(via, compiler)}, which changes {over}."
        for node, prop in _inputs(e.owner):
            key = (id(node), prop)
            if key in seen:
                continue
            seen.add(key)
            for w in compiler.writers(node, prop):
                if overlaps(w):
                    by = "" if its(w) else f" at {_site(w)}"
                    return (f" The follow reads {_node_name(node, compiler)}'s {prop}{_via(via, compiler)}, which "
                            f"{_play(w)}{by} writes {when}.")
            if varies(node, prop):
                return (f" The follow reads {_node_name(node, compiler)}'s {prop}{_via(via, compiler)}, which an "
                        "updater steps each frame.")
            if key in own:
                continue  # the follow's own output: still where what it reads is
            inner = _exprs_of(node, prop)
            if inner:
                stack += [(x, via or (node, prop)) for x in _live_reads(inner)]
            elif len(node.clips(prop) if prop != "geometry" else ()) > len(compiler.written.get(key, ())):
                return (f" The follow reads {_node_name(node, compiler)}'s {prop}{_via(via, compiler)}, which a clip "
                        f"this build cannot read as still {over} writes.")
    return None


_CHANNEL = {"points": "place and shape", "paint": "paint"}

# a group's `.animate` member, its object suspended by the group as it begins: Manim's two forms of
# the play draw differently there (`Transform.begin` makes ApplyMethod's target, transform.py:203,
# after `AnimationGroup.begin` suspends the group, composition.py:94)
_GROUP_FORMS = (" In Manim, .animate makes this target at its line, before the group begins and suspends the "
                "object, so Manim's own frame follows during the play, and the remedy freezes it there. Written as "
                "ApplyMethod, the target is made as the group begins, once it has suspended the object, so Manim's "
                "frame is the play alone already, and the remedy leaves it so.")


def _restates_number(f, carrier) -> bool:
    """Whether attachment `f` is a number's `set_value` (`WHOLE`'s note)."""
    from palladion.tex.numbers import DecimalNumber

    return f.name == "set_value" and isinstance(carrier, DecimalNumber)


def _whole(play) -> bool:
    """Whether `play` changes the copy a number's follow runs on only as a whole (`WHOLE`):
    one of the release's classes that do, or `.animate` whose every method does (a scale by
    one factor, and no method told to leave the family out)."""
    if manim_class(play) in WHOLE:
        # Indicate's and a fade's scale (`scale_factor`) by a factor proven positive: a negative
        # one flips the copy, which the number's rebuilt digits do not wear (`x_number_scale_negative`)
        return _positive(getattr(play, "scale_factor", 1))
    calls = getattr(play, "_calls", None)
    if manim_class(play) != "_MethodAnimation" or not calls:
        return False
    for name, args, kwargs in calls:
        if name not in WHOLE_METHODS or kwargs.get("family", True) is False:
            return False
        if name == "scale" and not (len(args) == 1 and _positive(args[0])):
            return False
    return True


def _positive(v) -> bool:
    """Whether `v` is a number this compile reads as positive (an expression is not)."""
    import numbers

    return isinstance(v, numbers.Real) and not isinstance(v, bool) and v > 0


def _via(via, compiler=None) -> str:
    return "" if via is None else f" (through {_node_name(via[0], compiler)}'s {via[1]}, which follows it)"


def _site(item) -> str:
    from .updaters import _where

    return _where(getattr(item, "site", None) or ("<unknown>", 0))


def _node_name(node, compiler=None) -> str:
    """The handle whose node `node` is, as the texts name objects (`<Dot key='dot'>`), else the
    compile's name of the node."""
    from palladion.timeline.compile import _name

    if compiler is not None:
        names = compiler.__dict__.get("_copies_names")
        if names is None:
            names = compiler.__dict__["_copies_names"] = {}
            for h in _handles(compiler, compiler.__dict__.get("_copies_handles", ())).values():
                for x, _ in _paths(h).values():
                    names.setdefault(id(x), h)
            for h in list(names.values()):
                names[id(h.node)] = h
        h = names.get(id(node))
        if h is not None and getattr(h, "node", None) is node:
            return repr(h)
    return _name(node)


def _subtree(node) -> list:
    out, stack = [], [node]
    while stack:
        x = stack.pop()
        out.append(x)
        stack.extend(getattr(x, "children", ()))
    return out


def _time_op():
    from palladion import expr as X

    return X.Op.Time


def _live_reads(roots) -> list:
    from ._warp import live_reads

    return live_reads(roots)


def _inputs(target) -> list:
    from .phaseflow import _inputs as inputs

    return inputs(target)


def _exprs_of(node, prop) -> list:
    """The expressions `node.prop`'s authored value holds (a path's points for "geometry")."""
    from palladion.expr import Expr

    if prop == "geometry":
        v = getattr(node, "points", None)
        v = v if isinstance(v, tuple) else ()
    else:
        try:
            v = node.base(prop)
        except (AttributeError, KeyError, ValueError):
            return []
        v = v if isinstance(v, tuple) else (v,)
    out = []
    for x in v:
        if isinstance(x, Expr):
            out.append(x)
        elif isinstance(x, (tuple, list)):
            out += [y for y in x if isinstance(y, Expr)]
    return out


_PLACES = frozenset({"translation", "rotation", "angle", "scale"})  # a parent's, which moves its members


def _stepped(compiler):
    """`varies(node, prop)`: whether an updater this build steps (not an `Attachment`), on a
    handle or added by the timeline (`AddUpdater`), writes `node.prop` or the place of a node
    above it, anywhere on the timeline. Read from the writes the emitter traced and declared
    (`Compiler.stepped`); where the scene bakes, which traces nothing, every node of a handle
    that carries such an updater varies, whatever it writes."""
    from . import bake
    from .updaters import _attached

    if compiler not in bake._PLANS:
        keys = compiler.__dict__.get("_stepped", set())

        def varies(node, prop) -> bool:
            if (id(node), prop) in keys:
                return True
            up = getattr(node, "parent", None)
            while up is not None:
                if any((id(up), q) in keys for q in _PLACES):
                    return True
                up = getattr(up, "parent", None)
            return False
        return varies
    out = set()
    hs = list(_handles(compiler, compiler.__dict__.get("_copies_handles", ())).values())
    stepped = {id(u.h): u.h for u in _attached(compiler, hs)}.values()
    for h in stepped:
        out |= {id(x) for n, _ in _paths(h).values() for x in _subtree(n)}
    return lambda node, prop: id(node) in out


# -- the texts ---------------------------------------------------------------------------------

class CopyRefused(UpdaterRefused, DiagnosticError):
    """`FOLLOW_ON_PLAY_COPY` (cpp/ir/diagnostics/c3.toml): a play drawn from copies that run a
    follow this build does not run on them; the registry's diagnostic, its fix appended."""

    def __init__(self, message: str, site):
        file, line = site if site is not None else (None, None)
        DiagnosticError.__init__(self, "FOLLOW_ON_PLAY_COPY", message, file, line)


class UnmodelledRefused(UpdaterRefused, DiagnosticError):
    """`PLAY_COPIES_UNMODELLED` (cpp/ir/diagnostics/c3.toml): a play of a class whose copies no row
    places, on an object or target that carries an updater; the registry's diagnostic, its fix
    appended."""

    def __init__(self, message: str, site):
        file, line = site if site is not None else (None, None)
        DiagnosticError.__init__(self, "PLAY_COPIES_UNMODELLED", message, file, line)


class HeldIntoRefused(UpdaterRefused, DiagnosticError):
    """`FOLLOW_HELD_INTO_PLAY` (cpp/ir/diagnostics/c3.toml): a suspension that holds a follow's
    output into a later play of it, while what the follow reads may move before that play."""

    def __init__(self, message: str, site):
        file, line = site if site is not None else (None, None)
        DiagnosticError.__init__(self, "FOLLOW_HELD_INTO_PLAY", message, file, line)


class ConstantRefused(UpdaterRefused, DiagnosticError):
    """`FOLLOW_CONSTANT_RESTORED` (cpp/ir/diagnostics/c3.toml): a play that writes what a
    constant `.always` sets, under a suspension a later resume ends (`_constant_restores`)."""

    def __init__(self, message: str, site):
        file, line = site if site is not None else (None, None)
        DiagnosticError.__init__(self, "FOLLOW_CONSTANT_RESTORED", message, file, line)


class StoppedRefused(UpdaterRefused, DiagnosticError):
    """`FOLLOW_STOPPED` (cpp/ir/diagnostics/c3.toml): a follow Manim stops, which this build's
    expression would go on following."""

    def __init__(self, message: str, site):
        file, line = site if site is not None else (None, None)
        DiagnosticError.__init__(self, "FOLLOW_STOPPED", message, file, line)


_ROLE = {"start": "starting copy", "target": "target", "target_copy": "copy of its target", "outline": "outline",
         "ending": "ending copy"}
_MADE = {"begin": "made as the play begins", "construction": "made at the play's line, before it begins",
         "given": "made as the play begins, of the target it is given"}
_AXES = "xyz"


def _written(hit) -> str:
    """The properties written, each with its components where it is a part of one, in name order
    (`hit` comes from a set, whose order the process's hash seed sets)."""
    by: dict = {}
    for _, prop, k in hit:
        by.setdefault(prop, set()).add(k)
    out = []
    for prop, ks in by.items():
        n = _components().get(prop, 1)
        if None in ks or len(ks) >= n:
            out.append("points" if prop == "geometry" else prop)
        elif prop in ("translation", "scale"):
            out.append(f"{prop} ({', '.join(_AXES[k] for k in sorted(ks))})")
        else:
            out.append(f"{prop} (component {', '.join(str(k) for k in sorted(ks))})")
    return ", ".join(sorted(out))


def _components() -> dict:
    """Each node property's number of components, by name, over the core's node classes."""
    from palladion.core import nodes

    out: dict = {}
    for cls in vars(nodes).values():
        if isinstance(cls, type):
            for k, v in vars(cls).items():
                if isinstance(v, nodes.Prop):
                    out.setdefault(k, v.components)
    return out


def _channels(reads) -> str:
    return " and ".join({"points": "place and shape", "paint": "paint"}[c] for c in sorted(reads, reverse=True))


def _birth_text(b: CopyBirth, f, hit, parent=None) -> str:
    from .updaters import _play, _where

    item = b.play
    member = b.source()
    play = _play(item)
    whose = f"{member!r}" if member is not None else "its object"
    reads = (f"which {play} reads from that copy (its {_channels(b.reads)})" if b.recorded else
             f"and this build does not know which channels {play} reads from that copy")
    made = _MADE[b.made] if parent is None or parent.made != "construction" else \
        f"made as the play begins from its target, which was {_MADE[parent.made]}"
    return (f"{play} at {_where(item.site)} draws {whose} from its {_ROLE[b.role]}, {made}, which is not "
            f"suspended then and carries {f.shown()}, attached at {_where(f.site)}: Manim runs it on that copy every "
            f"frame of the play, and it writes the copy's {_written(hit)}, {reads}. This build does not run a "
            "follow on a play's copies.")


def _stepped_birth_text(b: CopyBirth, f, hit, parent, life) -> str:
    from .updaters import _play, _updater_name, _where

    item = b.play
    member = b.source()
    play = _play(item)
    whose = f"{member!r}" if member is not None else "its object"
    made = "made at the play's line" if b.made == "construction" else \
        "made as the play begins from its target, which was made at the play's line"
    return (f"{play} at {_where(item.site)}, a member of a group that suspends {whose} as it begins, draws it from "
            f"its {_ROLE[b.role]}, {made}, before the group suspends it, which is not suspended then and carries "
            f"{_updater_name(f)}: Manim runs it on that copy every frame of the "
            f"group, and it writes the copy's {', '.join(hit)}, which the play reads from it. This build freezes "
            "that updater over the group.")


def _flowed_text(w: Flowed) -> str:
    from .updaters import _play, _where

    item, member, f = w.play, w.member(), w.attachment
    play = _play(item)
    hit = [x for x in f.writes if channel(x[1]) == "points"]
    return (f"{play} at {_where(item.site)} moves the points of {member!r} itself each frame and leaves its "
            f"updating running, and {member!r} carries {f.shown()}, attached at {_where(f.site)}, which writes its "
            f"{_written(hit)}: Manim runs that follow on {member!r} after each step of {play}, on what the step "
            "left. This build does not run a follow after a play's step.")


def _unmodelled_text(w: Unmodelled) -> str:
    from palladion.timeline.animation import played

    from .updaters import Attachment, _play, _updater_name, _where

    item, member, f = w.play, w.member(), w.attachment
    play = _play(item)
    shown = f.shown() if isinstance(f, Attachment) else _updater_name(f)
    if w.nested:
        return (f"{play} at {_where(item.site)} draws {member!r} from copies Manim makes of it, which are not "
                f"suspended then and carry {shown}, attached at {_where(w.site)}: Manim runs it on those copies "
                f"every frame of the play. This build has not compared the copies the plays inside "
                f"{type(played(item)).__name__} make with Manim CE, and does not run a follow on a play's copies.")
    head = (f"{play} at {_where(item.site)} draws {member!r}, which carries {shown}, attached at {_where(w.site)}: "
            "Manim draws the play from copies of its object and its target that it makes and updates each frame, "
            "suspended or not, and ")
    x = played(item)
    name = manim_class(x)
    if w.why == "subclass":
        if w.detail is None:
            return head + (f"{name} is none of this build's own classes, and this build has not compared the copies "
                           "it makes with Manim CE.")
        return head + (f"{name} is an author's subclass of {w.detail}, which this build does not take for "
                       f"{w.detail}, even where it changes nothing: Manim draws it from what its own code does with "
                       "those copies, which this build has not compared with Manim CE.")
    if w.why == "class":
        return head + f"this build has not compared the copies {name} makes with Manim CE."
    if w.why == "point":
        return head + (f"{member!r}'s follow writes its place, and this build draws the frame after a {name} "
                       "with the object where the function left it, off the follow Manim's finish resumes there, "
                       "with or without a suspension around the play.")
    if w.why == "argument":
        shown, default, _row = UNPROVED_ARGUMENTS[name][w.detail]
        return head + (f"this build has compared {name} beside an updater with Manim CE only at {shown}={default!r} "
                       f"(at another {shown} it draws the play's {shown} about another point than Manim's copy), "
                       f"and this play has {shown}={getattr(x, w.detail, None)!r}.")
    if w.why == "subject":
        kinds = " or ".join(_shown(o, t) for o, t in SUBJECTS[name])
        if name in LEAF_CLASSES and any(o == _SQUARE for o, _ in SUBJECTS[name]):
            kinds = f"a leaf of one path with no members ({', '.join(LEAF_NAMES)}) or " + kinds
        return head + (f"this build has compared {name}'s copies with Manim CE only over {kinds}, and this play "
                       f"draws {_shown(*w.detail)}.")
    if w.why == "group":
        g = w.detail
        return head + (f"it plays inside {_play(g)} at {_where(g.site)}, whose rate function is not that group's "
                       f"default or which is reversed, where this build has compared {name}'s copies with Manim CE "
                       "only inside groups at their default rate, not reversed.")
    want, got = PROVED[name][w.why], getattr(x, w.why, None)
    if w.why == "rate_func":
        proved, given = f"its own rate function, rate.{want}", f"another, {getattr(got, '__name__', repr(got))}"
    elif want == _FROM_LENGTH:
        proved, given = "the lag ratio counted from its members", f"lag_ratio={got!r}"
    else:
        proved, given = f"{w.why}={want!r}", f"{w.why}={got!r}"
    return head + (f"this build has compared {name}'s copies with Manim CE only for {proved}, and this play has "
                   f"{given}.")


def _shown(obj, target=None) -> str:
    """A `(subject, target)` shape in this build's names (a glyph path an equation's glyph inside
    an equation's part, else a Text's)."""
    sdk = {v: k for k, v in _MANIM_NAMES.items() if k != "TexGlyph"}

    def one(s, parent=None) -> str:
        name, members = s
        name = "TexGlyph" if (name, parent) == ("VMobjectFromSVGPath", "MathTexPart") else sdk.get(name, name)
        return name + (f" of {' and '.join(one(m, s[0]) for m in members)}" if members else "")
    return ("nothing" if obj is None else f"a {one(obj)}") + (f" into a {one(target)}" if target else "")


def _stopped_text(w: Stopped) -> str:
    from .updaters import _play, _where

    x, f, child = w.carrier(), w.attachment, w.play
    verb = {"cleared": "clears its updaters", "suspended": "suspends its updating"}[w.how]
    return (f"{x!r} carries {f.shown()}, attached at {_where(f.site)}, and the line at {_where(w.site)} {verb}: "
            f"Manim stops that follow there, so {x!r} stays as it was while {_play(child)} at {_where(child.site)} "
            f"draws it, and this build lowers the follow to an expression of what it follows, which goes on "
            "following." + _survivors_text(w))


def _survivors_text(w: Stopped) -> str:
    """Where a follow attached after the clear runs still: what the suspension remedy would
    stop with it, and the form that keeps it."""
    if not w.survivors:
        return ""
    x, f, later = w.carrier(), w.attachment, w.survivors[0]
    return (f" {later.shown()}, attached after the clear, goes on in Manim, and a suspension in the clear's place "
            "would stop it too: where the clear stands before the timeline, the form that builds is the cleared "
            f"call made once, as a plain call ({x!r}.{f.name}(...) in place of {f.shown()} and the clear), which "
            "leaves the object as Manim's clear does, with the later follow kept as it is.")


def _uncopied_text(u: Uncopied) -> str:
    from .updaters import _play, _where

    item, carrier, f = u.play, u.carrier(), u.attached[0]
    play = _play(item)
    subject = getattr(item, "mobject", None)
    hit = [w for w in f.writes if w[0][:len(u.path)] == u.path or u.path[:len(w[0])] == w[0]]
    return (f"{play} at {_where(item.site)} draws {subject!r}, which {carrier!r} holds, and {carrier!r} carries "
            f"{f.shown()}, attached at {_where(f.site)}, and is not suspended by the play: Manim copies only "
            f"{subject!r} for the play and runs that follow on {carrier!r} itself each frame, after the play draws "
            f"{subject!r}, writing {carrier!r}'s {_written(hit)} (the path {list(u.path)} inside it is {subject!r}). "
            "This build does not run a follow on what a play draws.")


# -- the remedy's hold ------------------------------------------------------------------------

def hold(compiler, handles) -> None:
    """What a `SuspendUpdating` of an attachment's carrier holds, from the item to the next
    `ResumeUpdating` of it or the finish of a play that resumes it: every property its
    attachments write that follows an expression, points included, at its value at the
    suspension, where no animation in the span writes it. Where the span is a play that
    suspends the carrier itself, the compile's freeze holds what the play does not write,
    points excepted, which are held here. Where the span holds such a play and other time too,
    the hold is over the whole span, and the freeze leaves the play to it
    (`Compiler.hold_over`)."""
    if not _carriers(compiler, handles):
        return
    for node, prop, s0, s1, site, over in _held(compiler, handles):
        for item in over:  # the span's plays that suspend the carrier: this hold is theirs too
            compiler.hold_over(node, prop, item)
        _write_hold(compiler, node, prop, s0, s1, site)


def _held(compiler, handles) -> list:
    """`(node, prop, start point, end point, site, items the freeze leaves to it)` for each
    hold: of a mixed span, every item of its plays that suspend the carrier."""
    from palladion.timeline.compile import _follows

    from .schedule import END, _Clock, _Pt
    from .updaters import _events, _expr_form, _UpdaterItem

    kids = calls.root_children(compiler)
    if not any(isinstance(k, _UpdaterItem) and k.kind == "suspend" for k in kids):
        return []
    clock = _Clock(compiler)
    positive = [not isinstance(k, _UpdaterItem) and clock.length(k) != 0 for k in kids]
    resumes = {i: {id(h) for h in calls.finish_resumed(k)} for i, k in enumerate(kids) if positive[i]}
    out = []
    for x in _handles(compiler, handles).values():
        fns = [e.fn for e in _events(x) if e.kind == "add" and _expr_form(e.fn)]
        if not fns:
            continue
        nodes = {p: n for n, p in _paths(x).values()}
        for first, end, site in _spans(kids, x, resumes):
            inside = [k for i, k in enumerate(kids[first:end], first) if positive[i]]
            if not inside:
                continue
            playing = [k for k in inside if id(x) in resumes.get(kids.index(k), ())]  # plays that suspend x
            s0, s1 = _Pt(inside[0], "start"), END if end is None else _Pt(inside[-1], "end")
            done = set()
            for f in fns:
                for q, prop, _ in f.writes:
                    node = nodes.get(q)
                    if node is None or (id(node), prop) in done or not _follows(node, prop):
                        continue
                    done.add((id(node), prop))
                    writers = _writers_in(compiler, node, prop, inside)
                    if writers:
                        if not any(clock.same(_begins(compiler, w), s0) for w in writers):
                            _refuse_held_into(compiler, clock, x, f, nodes, prop, site, inside[0], writers)
                        continue  # the first writer's clip shows, from the value at its start
                    if prop != "geometry" and len(playing) == len(inside) and not any(map(_hands_on, playing)):
                        continue  # the freeze holds it over the play, which is the whole span
                    over = [] if prop == "geometry" else [y for k in playing for y in _items(k)]
                    out.append((node, prop, s0, s1, site, over))
    return out


def _spans(kids, x, resumes) -> list:
    """`(first child index, end child index or None, the suspension's site)` of each span over
    which a `SuspendUpdating` item holds handle `x` (root children `kids`): to the next
    `ResumeUpdating` of it, or past the finish of a child that resumes its family (`resumes`,
    by child index), or to the timeline's end (None)."""
    from .updaters import _family, _UpdaterItem

    spans, open_at = [], None
    for i, k in enumerate(kids):
        if isinstance(k, _UpdaterItem):
            if k.kind in ("suspend", "resume") and any(m is x for m in _family(k.mobject, k.recursive)):
                if k.kind == "suspend" and open_at is None:
                    open_at = (i, k.site)
                elif k.kind == "resume" and open_at is not None:
                    spans.append((open_at[0], i, open_at[1]))
                    open_at = None
        elif open_at is not None and id(x) in resumes.get(i, ()):  # its finish resumes the family
            spans.append((open_at[0], i + 1, open_at[1]))
            open_at = None
    if open_at is not None:
        spans.append((open_at[0], None, open_at[1]))
    return spans


def _constant_restores(compiler, handles) -> list:
    """`(root child index, rank, refusal)` for the first play that writes a property an
    `.always` of its object sets to a value that follows nothing (not `_follows`: the compile
    writes the play's clip unreleased), while the object's updating is suspended, by a
    `SuspendUpdating` span or by the play itself, with a resume of it after the play (a
    `ResumeUpdating`, or the finish of a child that resumes its family), where the play does
    not take the object off. Manim's resume runs the call again (`Mobject.resume_updating`'s
    `update(0)`) and puts its value back; this build keeps the play's (CE rows
    `z_constant_restored_at_resume`, `x_constant_restored_by_finish`). A play that takes the
    object off is left: Manim's resume runs on it off screen, and an entry after it draws the
    restored value, as this build draws the object's base there (`x_constant_faded_out_then_added`).
    A number's own `set_value` is left to its rows (`_restates_number`)."""
    from palladion.timeline.animation import manim_flags, played
    from palladion.timeline.compile import _follows

    from .updaters import _events, _expr_form, _family, _UpdaterItem

    kids = calls.root_children(compiler)
    resumes = {i: {id(h) for h in calls.finish_resumed(k)} for i, k in enumerate(kids)
               if not isinstance(k, _UpdaterItem)}
    child_of = {lid: i for i, k in enumerate(kids) for lid in _leaves(k)}
    writers = getattr(compiler, "leaf_writers", {})
    out = []
    for x in _handles(compiler, handles).values():
        fns = [e.fn for e in _events(x) if e.kind == "add" and _expr_form(e.fn) and not _restates_number(e.fn, x)]
        if not fns:
            continue
        nodes = {p: n for n, p in _paths(x).values()}
        spans = _spans(kids, x, resumes)
        family = {id(m) for m in x.get_family()}

        def attached(f, i) -> bool:  # `f` on `x` as child `i` plays: not cleared or removed before it
            on = False
            for e in _events(x):
                if e.kind == "add" and e.fn is f:
                    on = True
                elif e.kind == "clear" or e.kind == "remove" and e.fn is f:
                    on = False
            for k in kids[:i]:
                if isinstance(k, _UpdaterItem) and (
                        k.kind == "clear" and any(m is x for m in _family(k.mobject, k.recursive))
                        or k.kind == "remove" and k.mobject is x and k.update_function is f):
                    on = False
            return on

        def resumed(i):  # the first resume of `x` at or after child `i`'s finish
            for j in range(i, len(kids)):
                k = kids[j]
                if isinstance(k, _UpdaterItem):
                    if j > i and k.kind == "resume" and any(m is x for m in _family(k.mobject, k.recursive)):
                        return k
                elif id(x) in resumes.get(j, ()):
                    return k
            return None

        for f in fns:
            # each output on its own: one that follows something is lowered to an expression the
            # release restores; the rest are constants the resume puts back
            outs = [(nodes[q], prop) for q, prop, _ in f.writes
                    if q in nodes and prop != "geometry" and not _follows(nodes[q], prop)]
            for node, prop in outs:
                for w in writers.get((id(node), prop), ()):
                    i = child_of.get(id(w))
                    if i is None or not attached(f, i):
                        continue
                    span = next((sp for sp in spans if sp[0] < i and (sp[1] is None or i < sp[1])), None)
                    if span is None and id(node) not in {id(n) for n in compiler.suspended(w)}:
                        continue  # its follow runs over the play: not this check's
                    if manim_flags(played(w))[1] and id(getattr(played(w), "mobject", None)) in family:
                        # the play takes the object off: its resume draws nothing, and a later
                        # entry draws the object from its base, as Manim's restored value
                        # (`x_constant_faded_out_then_added`)
                        continue
                    r = resumed(i)
                    if r is None:
                        continue
                    out.append((i, -1, ConstantRefused(_constant_text(x, f, prop, w, span, r, kids[i]), w.site)))
                    break
                else:
                    continue
                break
    return out


def _constant_text(x, f, prop, w, span, r, child) -> str:
    from palladion.timeline.animation import played

    from .updaters import _play, _UpdaterItem, _where

    by = f"SuspendUpdating({x!r}) at {_where(span[2])}" if span is not None else "the play itself"
    if isinstance(r, _UpdaterItem):
        again = f"at ResumeUpdating({x!r}) at {_where(r.site)}"
    elif r is child or played(r) is played(child):
        again = "at the play's finish"
    else:
        again = f"at the finish of {_play(r)} at {_where(r.site)}"
    return (f"{_play(w)} at {_where(w.site)} writes {x!r}'s {prop} while {by} suspends its updating, and {x!r} "
            f"carries {f.shown()}, attached at {_where(f.site)}, which sets it to a value that follows nothing: "
            f"Manim runs that call again where {x!r}'s updating resumes, {again}, and puts its {prop} back. This "
            "build keeps the play's value from there.")


def _paths(handle) -> dict:
    from .updaters import _paths as paths

    return paths(handle)


def _writers_in(compiler, node, prop, kids) -> list:
    """The leaves of `kids` that write `node.prop` (`Compiler.leaf_writers`)."""
    ids = set().union(*(_leaves(k) for k in kids))
    return [w for w in getattr(compiler, "leaf_writers", {}).get((id(node), prop), ()) if id(w) in ids]


def _begins(compiler, w):
    """Where Manim begins leaf `w`, taking its starting copy: a lagged group's member at its
    outermost group's start (`AnimationGroup.begin` begins every member; the compile's clip of
    it captures there too, `Compiler.member_group`), any other leaf at its own start."""
    from .schedule import _Pt

    return _Pt(compiler.member_group.get(id(w), w), "start")


def _hands_on(item) -> bool:
    """Whether `item` holds a `Succession`, whose members Manim begins one at a time
    (`Succession.begin`), so a member that suspends the object does so at its hand-off, not
    at the play's start: the compile's freeze of such a member does not cover the span."""
    from palladion.timeline.animation import played
    from palladion.timeline.composition import Succession

    stack = [item]
    while stack:
        x = played(stack.pop())
        if isinstance(x, Succession):
            return True
        stack.extend((*getattr(x, "items", ()), *getattr(x, "animations", ())))
    return False


def _refuse_held_into(compiler, clock, x, f, nodes, prop, site, first, writers) -> None:
    """A span that holds `x.prop` from its start up to a later play of it, the span's first
    item not being that play, or a group member's hand-off (CE rows `z_hold_split_at_writer`,
    `z_held_into_succession_member`): Manim starts that play from the held value and lets the
    follow run again at its finish. The engine reads a clip's start from the latest unreleased
    clip before it and shows that clip again after a released one (eval/tracks.h), so no hold
    both feeds the play and gives way to the follow after it: refused where what the follow
    reads may change between the span's start and that play's (`_reads_varying`); where it
    cannot, the follow's value at the play's start is the held one. A resume before the play
    leaves its target's copy following, refused on its copies (`FOLLOW_ON_PLAY_COPY`)."""
    from .schedule import _Pt
    from .updaters import _play, _where

    def before_writer(w) -> bool:  # `w` may run between the span's start and every writer's
        if compiler.before(w, first):
            return False
        for v in writers:
            if w is v or compiler.before(v, w) or clock.same(_Pt(w, "start"), _begins(compiler, v)):
                return False
            a, b = clock.time(_Pt(w, "start")), clock.time(_begins(compiler, v))
            if a is not None and b is not None and a >= b:
                return False
        return True

    why = _reads_varying(compiler, f, nodes, before_writer, lambda _w: False, "before that play",
                         "over the span before it")
    if why is None:
        return
    def begun(v) -> tuple:
        t = clock.time(_begins(compiler, v))
        return (t is None, t or 0)

    writer = min(writers, key=begun)
    raise HeldIntoRefused(
        f"{x!r} carries {f.shown()}, attached at {_where(f.site)}, and SuspendUpdating({x!r}) at {_where(site)} "
        f"holds its {prop} until {_play(writer)} at {_where(writer.site)}, which writes it and is not where the span "
        f"starts: Manim keeps {x!r}'s {prop} as it was at the suspension until that play, starts the play from it, "
        f"and runs the follow again at the play's finish.{why} This build cannot hold a value into a later play and "
        "let the follow show after it.", writer.site)


def _write_hold(compiler, node, prop, s0, s1, site) -> None:
    """The hold as a clip over `[s0, s1)`: released where a resume ends it, so the property
    follows again from there; held past its end where nothing resumes it (`s1` the
    timeline's end), so the last frame, at that end, shows the hold too."""
    from .schedule import END, _Clock, _span

    iv = _span(compiler, _Clock(compiler), s0, s1, None)
    release = s1 is not END
    enroll = getattr(compiler, "_enroll", None)
    if enroll is not None:
        enroll(node)
    if prop == "geometry":  # the points captured at the clip's start, mapped to themselves
        clip = node.warp(lambda p, x, y: (x, y), during=iv, release=release, site=site)
    else:
        clip = node.progress(prop, lambda p, *cur: cur, during=iv, release=release, site=site)
    exprs = getattr(compiler, "_exprs", None)
    if exprs is not None:
        exprs(clip)


__all__ = ["ALL", "CARRIES", "CONSUMES", "ConstantRefused", "CopyBirth", "CopyRefused", "FLOWS", "Flowed", "HeldIntoRefused", "Lifecycle", "POINTS",
           "ROWS", "Stopped", "StoppedRefused", "Uncopied", "UnmodelledRefused", "WHOLE", "WHOLE_METHODS", "carries",
           "channel", "consumes", "hold", "refuse", "replay", "resolve"]
