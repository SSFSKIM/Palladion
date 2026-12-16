"""One play, one drawn receiver: when independent property clips cannot compose.

CE 0.20.1 scene/scene.py:1687-1699 interpolates in list order. In particular
animation/transform.py:231-248 interpolates each family member *from the
copies*, replacing points and paint, even if the AnimationBuilder only
requested a change of colour. Moving the original beforehand does not move
those copies. Presence at cleanup, read arguments, and private copies are
not additional receivers. The manim clock separately checks these and
non-simultaneous handoffs in Compiler._f1_cowrites.
"""

from functools import cache

from .animation import Parallel, Sequential, played
from .composition import AnimationGroup, _exact
from .presence import _name


class PlayCoWrite(NotImplementedError):
    code = "PLAY_COWRITE"


# Each row names the writer of the author's receiver, not what an SDK clip
# happens to update. Sources relative to CE 0.20.1 manim/animation/. "whole"
# includes Transform subclasses (transform.py:231-248). "points" restores
# from a copy, "move" and "flow" use current geometry, "members" changes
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
    "MoveAlongPath": "move",  # movement.py:200-202 (move_to)
    "PhaseFlow": "flow",  # movement.py:164-171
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
    if x._at is not None or isinstance(x, Sequential):
        return
    if isinstance(x, Parallel):
        for child in x.items:
            yield from _leaves(child, start, scale)
        return
    kind = _writers().get(type(x))
    if kind == "children" or (isinstance(x, AnimationGroup) and type(x).__name__ not in WRITES):
        if x.max_end_time:
            unit = scale * _exact(x.run_time) / x.max_end_time
            for child, (s, _) in zip(x.animations, x.timings, strict=True):
                yield from _leaves(child, start + unit * s, unit)
    elif kind and x.length[0] == "fixed" and x.run_time > 0:
        yield x, start, start + scale * _exact(x.run_time), kind


def _composes(first, kind):
    """CE controls in test_clock_t: a paint change survives a later live
    move or point reset; a geometry change need not. No converse: even
    .animate.set_fill is a full Transform when listed last."""
    from palladion.mobject.animate import AnimationBuilder

    return (kind in ("points", "move") and type(first) is AnimationBuilder and
            all(name in ("set_fill", "set_stroke", "set_color", "set_opacity")
                for name, _, _ in first._calls))


def check(compiler):
    from .compile import _line

    for play in compiler._root_children()[0]:
        if not isinstance(play, (Parallel, AnimationGroup)):
            continue
        leaves = list(_leaves(play))
        if len(leaves) < 2:
            continue
        # Index just the receiver's family. _grouped_mobjects selects
        # TransformFromCopy's target and excludes MoveAlongPath's path.
        seen = {}
        for last, start, end, kind in leaves:
            nodes = {id(n): n for h in last._grouped_mobjects() for n in h.family_nodes()}
            for key, node in nodes.items():
                for first, lo, hi in seen.get(key, ()):
                    if hi <= start or end <= lo or _composes(first, kind):
                        continue
                    a, b = type(first).__name__, type(last).__name__
                    who = f"{a} at {_line(first)} and {b} at {_line(last)} both write {_name(node)}"
                    direct = isinstance(play, Parallel) and len(play.items) == 2 and \
                        play.items[0] is first and play.items[1] is last
                    detail = compiler._cowrite_remedy(first, last) if direct else ""
                    reason = ("Manim's later animation rewrites the object from its copies."
                              if kind == "whole" else
                              "This build cannot combine these writes in Manim's order.")
                    message = (f"{who} in the play at {_line(play)}: {reason}{detail} To show both animations, "
                               "put them in separate plays, one after the other in a root Sequential. "
                               "This changes the frames.")
                    raise PlayCoWrite(message)
                seen.setdefault(key, []).append((last, start, end))
