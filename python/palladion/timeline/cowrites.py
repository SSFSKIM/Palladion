"""One play, one drawn receiver: when independent property clips cannot compose.

CE 0.20.1 scene/scene.py:1687-1699 interpolates in list order. In particular
animation/transform.py:231-248 interpolates each family member *from the
copies*, replacing points and paint, even if the AnimationBuilder only
requested a change of colour. Moving the original beforehand does not move
those copies. Presence at cleanup, read arguments, and private copies are
not additional receivers. The manim clock refuses via Compiler._f1_cowrites;
the exact clock keeps per-property composition (AD18) and names the difference.
"""

from functools import cache
from typing import NoReturn
import warnings

from .animation import Parallel, Sequential, played
from .composition import AnimationGroup, Succession, _exact
from .presence import _name, _subtree


class PlayCoWrite(NotImplementedError):
    code = "PLAY_COWRITE"


class PlayComposedWarning(UserWarning):
    code = "PLAY_COWRITE_COMPOSED"

    def __init__(self, message: str):
        self.text = message
        super().__init__(message)  # the args rebuild it (`type(w)(*w.args)`, as pytest-xdist does)

    def __str__(self) -> str:
        return f"{self.code}: {self.text}"


def refuse(message: str) -> NoReturn:
    raise PlayCoWrite(message)


# Each row names the writer of the author's receiver, not what an SDK clip
# happens to update. Sources relative to CE 0.20.1 manim/animation/. "whole"
# includes Transform subclasses (transform.py:231-248). "points" restores
# from a copy, "absolute" sets the centre on current geometry, "incremental" adds
# one step to it (so a preceding rewrite loses history). "members" changes
# the visible subset. None: no author receiver, or no CE play (SDK only).
WRITES = {
    "AnimationBuilder": "whole",  # transform.py:405,442-450 (_MethodAnimation)
    "ReplacementTransform": "whole",  # transform.py:296-303
    "TransformFromCopy": "whole",  # transform.py:306-313 (target, backwards)
    "ClockwiseTransform": "whole",  # transform.py:316
    "CounterclockwiseTransform": "whole",  # transform.py:356
    "ApplyPointwiseFunction": "whole",  # transform.py:502
    "ApplyPointwiseFunctionToCenter": "whole",  # transform.py:533-541 (as written)
    "ApplyMatrix": "whole",  # transform.py:637
    "MatrixTransform": "whole",  # SDK alias for ApplyMatrix, transform.py:637
    "ApplyComplexFunction": "whole",  # transform.py:688
    "FadeToColor": "whole",  # transform.py:543
    "ScaleInPlace": "whole",  # transform.py:561
    "ShrinkToCenter": "whole",  # transform.py:579
    "CyclicReplace": "whole",  # transform.py:703 (group)
    "Swap": "whole",  # transform.py:749
    "FadeTransform": "whole",  # transform.py:837-888 (source and private copy)
    "FadeTransformPieces": "whole",  # transform.py:894,924
    "TransformMatchingShapes": "whole",  # transform_matching_parts.py:95-141,172
    "FadeIn": "whole",  # fading.py:34,98,139-144
    "FadeOut": "whole",  # fading.py:34,146,187-192
    "GrowFromPoint": "whole",  # growing.py:49,90
    "GrowFromCenter": "whole",  # growing.py:102
    "GrowFromEdge": "whole",  # growing.py:136
    "GrowArrow": "whole",  # growing.py:176,206
    "SpinInFromNothing": "whole",  # growing.py:214
    "Rotate": "whole",  # rotation.py:115
    "Rotating": "whole",  # rotation.py:105-107 (become)
    "Indicate": "whole",  # indication.py:125
    "DrawBorderThenFill": "whole",  # creation.py:274-289 (match_style/interpolate)
    "Write": "whole",  # creation.py:291,360
    "Unwrite": "whole",  # creation.py:371
    "SpiralIn": "whole",  # creation.py:458-490 (restore)
    "Create": "points",  # creation.py:126-136,140
    "Uncreate": "points",  # creation.py:180
    "ShowPassingFlash": "points",  # indication.py:274; creation.py:126-136
    "Homotopy": "points",  # movement.py:97-105
    "SmoothedVectorizedHomotopy": "points",  # movement.py:111-122
    "ComplexHomotopy": "points",  # movement.py:124
    "ApplyWave": "points",  # indication.py:358
    "Wiggle": "points",  # indication.py:553-569
    "MoveAlongPath": "absolute",  # movement.py:200-202 (move_to)
    "PhaseFlow": "incremental",  # movement.py:164-171
    "ShowIncreasingSubsets": "members",  # creation.py:527-537
    "ShowSubmobjectsOneByOne": "opacity",  # creation.py:633-650
    "Blink": "opacity",  # indication.py:701-721 (UpdateFromFunc)
    "ChangingDecimal": "value",  # numbers.py:70-71
    "ChangeDecimalToValue": "value",  # numbers.py:74
    "AnimationGroup": "children",  # composition.py:86-121,162
    "LaggedStart": "children",  # composition.py:297
    "LaggedStartMap": "children",  # composition.py:351
    "Succession": "children",  # composition.py:198,238-286
    "ChangeSpeed": "held",  # speedmodifier.py:279-289; played() unwraps it
    "FocusOn": None,  # indication.py:72 (new dot)
    "Flash": None,  # indication.py:171 (new lines)
    "Circumscribe": None,  # indication.py:571 (new frame)
    "Broadcast": None,  # specialized.py:15 (copies)
    "ShowPassingFlashWithThinningStrokeWidth": None,  # indication.py:328 (copies)
    "Wait": None,  # animation.py:584-637
    "Add": None,  # animation.py:709-721
    "SpringTo": None,  # SDK only: animation/spring.py:61
    "Hold": None,  # SDK only: timeline/animation.py:591
    "Do": None,  # SDK instant: animation/do.py:21
    "AddUpdater": None,  # SDK instant: animation/updaters.py:844
    "RemoveUpdater": None,  # SDK instant: animation/updaters.py:860
    "ClearUpdaters": None,  # SDK instant: animation/updaters.py:873
    "SuspendUpdating": None,  # SDK instant: animation/updaters.py:885
    "ResumeUpdating": None,  # SDK instant: animation/updaters.py:899
}


@cache
def _writers():
    import palladion as p
    from palladion.mobject.animate import AnimationBuilder

    return {AnimationBuilder if name == "AnimationBuilder" else getattr(p, name): kind
            for name, kind in WRITES.items() if kind}


def _leaves(x, start=0, scale=1):
    """In interpolation order, with half-open windows in the play's own time.

    Root Sequential children are separate plays. A nested Sequential or a
    pin schedules SDK plays, not CE members sharing a play. A group's own
    run time stretches its children's windows, including a Succession's.
    """
    x = played(x)
    if isinstance(x, Sequential):
        return
    if isinstance(x, Parallel):
        for child in x.items:
            if child._at is None:
                yield from _leaves(child, start, scale)
        return
    kind = _writers().get(type(x))
    if kind == "children" or (isinstance(x, AnimationGroup) and type(x).__name__ not in WRITES):
        if x.max_end_time:
            unit = scale * _exact(x.run_time) / x.max_end_time
            for i, (child, (s, end)) in enumerate(zip(x.animations, x.timings, strict=True)):
                if isinstance(x, Succession) and i + 1 < len(x.timings):
                    # A Succession finishes one child before beginning the
                    # next, even at lag 0 (composition.py:238-286).
                    end = x.timings[i + 1][0]
                if end > s and child.run_time:
                    yield from _leaves(child, start + unit * s, unit * (end - s) / _exact(child.run_time))
    elif kind and x.length[0] == "fixed" and x.run_time > 0:
        yield x, start, start + scale * _exact(x.run_time), kind


def _composes(first, kind):
    """CE controls in test_clock_t: a paint change survives a later live
    move or point reset; a geometry change need not. No converse: even
    .animate.set_fill is a full Transform when listed last."""
    from palladion.animation.fading import FadeIn, FadeOut
    from palladion.mobject.animate import AnimationBuilder

    if kind not in ("points", "absolute"):
        return False
    if type(first) in (FadeIn, FadeOut):
        return (first.shift_vector is None and not first.point_target and
                type(first.scale_factor) in (float, int) and first.scale_factor == 1)
    return (type(first) is AnimationBuilder and
            all(name in ("set_fill", "set_stroke", "set_color", "set_opacity")
                for name, _, _ in first._calls))


def _covered(first, last, node, writes):
    """A later member owns all the earlier member's keys throughout.

    CE's begin() first interpolates at zero, before the next member
    takes its copy. A FadeIn has already changed that copy; a default
    FadeOut hasn't. Never sample an author's rate function to decide.
    Morph progress lives on private nodes: an empty set of known keys
    on the receiver is not evidence of coverage.
    """
    from palladion.rate import linear, smooth, there_and_back

    if (getattr(first, "introducer", False) or getattr(first, "reverse_rate_function", False)
            or first.lag_ratio < 0 or not any(first.rate_func is f for f in (smooth, linear, there_and_back))):
        return False
    earlier = writes(id(first), id(node))
    return bool(earlier) and earlier <= writes(id(last), id(node))


def _differs(first, lo, hi, last, start, end, kind, node, writes) -> bool:
    """Whether the exact clock draws `first` (listed earlier, in [lo, hi)) and `last` (in
    [start, end), writing as `kind`) on `node` other than Manim's frames: their windows
    overlap, `first`'s change does not survive `last`'s kind (`_composes`), and `last` does
    not cover it (`_covered`). The one test behind PLAY_COWRITE_COMPOSED and a read the
    script state answered as Manim's last `.animate` chain leaves it (`composed`)."""
    from palladion.morph.transform import ReplacementTransform

    if hi <= start or end <= lo or _composes(first, kind):
        return False
    if kind not in ("whole", "points", "incremental"):
        return False
    replaces = type(first) is type(last) is ReplacementTransform and first.mobject is last.mobject
    return replaces or not (kind == "whole" and start <= lo and hi <= end and _covered(first, last, node, writes))


def _nodes(item) -> dict:
    # family_nodes() includes a rigid owner's node, not its children. Walk
    # those too, without treating two siblings as the same receiver.
    return {id(n): n for h in item._grouped_mobjects() for root in h.family_nodes() for n in _subtree(root)}


def _difference(play, leaves, compiler, writes):
    from palladion.animation.fading import FadeIn, FadeOut
    from palladion.morph.transform import ReplacementTransform
    from palladion.rate import linear, smooth

    from .compile import _line

    seen = {}
    for last, start, end, kind in leaves:
        if end <= start:
            continue
        for key, node in _nodes(last).items():
            for first, lo, hi in seen.get(key, ()):
                if not _differs(first, lo, hi, last, start, end, kind, node, writes):
                    continue
                replaces = type(first) is type(last) is ReplacementTransform and first.mobject is last.mobject
                a, b = type(first).__name__, type(last).__name__
                pair = (isinstance(play, Parallel) and len(play.items) == 2 and
                        play.items[0] is first and play.items[1] is last)
                detail = compiler._cowrite_remedy(first, last) if pair else ""
                if detail.startswith(" Manim shows"):
                    detail += " This changes the frames."
                if replaces:
                    reason = ("Manim draws the last listed replacement during the overlap, then raises at cleanup "
                              "when the second replacement cannot find the original.")
                    if first.target_mobject is not last.target_mobject:
                        reason += " The exact clock draws two morph nodes and keeps both targets."
                elif (type(play) is AnimationGroup and len(play.animations) == 2 and play.rate_func is linear
                      and type(first) is FadeIn and type(last) is FadeOut and first.mobject is last.mobject
                      and lo == start and hi <= end and all(f.rate_func is smooth and not f.reverse_rate_function
                      and not f.lag_ratio for f in (first, last))):
                    reason = ("Manim's FadeOut copies FadeIn's transparent start. For an initially opaque object "
                              "Manim keeps alpha 0 throughout the play; the exact clock fades it from 1 to 0.")
                elif kind == "whole":
                    reason = "Manim shows the last listed animation on that object during the overlap."
                elif kind == "points":
                    reason = "Manim takes the points from the last listed animation, losing the earlier motion."
                else:
                    reason = "Manim applies just one incremental step after each rewrite, not the accumulated motion."
                return (f"{a} at {_line(first)} and {b} at {_line(last)} both write {_name(node)} in the play at "
                        f"{_line(play)}. On the exact clock each keeps its own change. {reason}{detail}")
            seen.setdefault(key, []).append((last, start, end))
    return None


def _writes(compiler):
    """`writes(author id, node id)`: the properties the author writes on the node, the
    compiler's per-property authors inverted only when a coverage proof first asks."""
    keys = None

    def writes(author, node):
        nonlocal keys
        if keys is None:
            keys = {}
            for (nid, prop), authors in compiler.authors.items():
                for a in authors:
                    keys.setdefault((id(a), nid), set()).add(prop)
        return keys.get((author, node), set())

    return writes


def composed(play, first, last, writes) -> str | None:
    """Where the exact clock does not draw Manim's end of two `.animate` chains on one
    subject in `play`, `first` listed before `last` (Manim's last decides): the name of a
    node it draws otherwise, else None. Drawn as Manim's only where `last`'s window holds
    `first`'s and every node both write is one `_differs` passes (`last` covers `first`);
    a chain the walk of the play does not reach (`_leaves`) is not proved."""
    windows = {id(x): (s, e, k) for x, s, e, k in _leaves(play)}
    if id(first) not in windows or id(last) not in windows:
        return repr(last.mobjects[0])
    lo, hi, _ = windows[id(first)]
    start, end, kind = windows[id(last)]
    if not (start <= lo and hi <= end):
        return repr(last.mobjects[0])
    mine = _nodes(first)
    for key, node in _nodes(last).items():
        if key in mine and _differs(first, lo, hi, last, start, end, kind, node, writes):
            return _name(node)
    return None


def refuse_composed_reads(compiler) -> None:
    """A read the script state answered as Manim's last `.animate` chain on a subject leaves
    it (`script_state._settle`) is refused here where the build does not draw that end
    (`composed`): the read would match neither the frames nor what later plays move."""
    from palladion.ir.diagnostics import DiagnosticError

    from .compile import _line
    from .script_state import CODE, _read, _remedy

    script = compiler.s.__dict__.get("_script")
    if script is None or not script.overwrites:
        return
    writes = _writes(compiler)
    for cond in script.overwrites:
        if cond.read is None:
            continue
        for first in cond.firsts:
            where = composed(cond.play, first, cond.last, writes)
            if where is None:
                continue
            h, name, (file, line) = cond.read
            raise DiagnosticError(
                CODE, f"{h!r}.{_read(name)} was read as Manim's play at {_line(cond.play)} leaves it, where the last "
                      f"`.animate` chain on {cond.subject!r} ({_line(cond.last)}) overwrites the one at {_line(first)}; "
                      f"this build draws both changes on {where} (PLAY_COWRITE_COMPOSED), so the read matches neither "
                      f"its frames nor what later plays move. {_remedy(h, name)}.", file, line)


def warn_composed(compiler):
    """One warning per play, even when the shared family has many members."""
    writes = _writes(compiler)
    for play in compiler.items:
        if not isinstance(play, (Parallel, AnimationGroup)):
            continue
        if play._at is None and isinstance(compiler.places[id(play)].parent, (Parallel, AnimationGroup)):
            continue  # part of a larger play, checked there
        leaves = list(_leaves(play))
        if len(leaves) < 2:
            continue
        message = _difference(play, leaves, compiler, writes)
        if message:
            file, line = getattr(play, "_play_site", None) or play.site or ("<play>", 1)
            warnings.warn_explicit(PlayComposedWarning(message), PlayComposedWarning, file, line)
