"""The pinned Manim's end states of `test_play_ends`' cases: where each object stands, as a
plain read gives it, before the case's plays and after them (C3 V3's proved list,
`timeline/script_state.py`). Per case and object: the centre, the width and height, the
start and end of the open paths, the fill and stroke opacity and the stroke colour.
Run by the pinned Manim's interpreter at 10 fps, outside the tests (which never import
Manim); `play_ends_manim.json` holds what it wrote.
Usage: <pinned python> play_ends_manim.py play_ends_manim.json"""
import json
import sys

import manim as M

M.config.dry_run = True
M.config.disable_caching = True
M.config.verbosity = "ERROR"
M.config.progress_bar = "none"
M.config.frame_rate = 10
OPEN = ("line", "path")  # the objects whose start and end are read
out = {}


def _r(v):
    return [round(float(x), 6) for x in v]


def reads(s):
    got = {}
    for name in ("a", "b", "c", "line", "dot", "path", "f", "arr"):
        m = getattr(s, name)
        d = {"center": _r(m.get_center()), "width": round(float(m.width), 6), "height": round(float(m.height), 6),
             "fill_opacity": round(float(m.get_fill_opacity()), 6),
             "stroke_opacity": round(float(m.get_stroke_opacity()), 6),
             "stroke_color": M.ManimColor(m.get_stroke_color()).to_hex().lower()}
        if name in OPEN:
            d["start"], d["end"] = _r(m.get_start()), _r(m.get_end())
        got[name] = d
    return got


def run(name, body):
    record = {}

    class S(M.Scene):
        def construct(self):
            self.a = M.Square().shift(0.3 * M.RIGHT)
            self.b = M.Circle(radius=0.5).shift(M.LEFT)
            self.c = M.Triangle().shift(2 * M.DOWN)
            self.line = M.Line(M.LEFT, M.RIGHT)
            self.dot = M.Dot()
            self.path = M.Line(2 * M.LEFT, 2 * M.RIGHT + M.UP)
            self.f = M.Square(side_length=1).set_fill(M.BLUE, 0.5).shift(2 * M.UP)
            self.arr = M.Arrow(M.LEFT, M.RIGHT).shift(3 * M.DOWN)
            self.add(self.a, self.b, self.c, self.line, self.dot, self.path, self.f)
            record["before"] = reads(self)
            for step in body(self):
                if step == "wait":
                    self.wait(0.5)
                elif callable(step):
                    step()
                else:
                    self.play(*step)
            record["after"] = reads(self)

    S().render()
    out[name] = record


there_and_back = M.there_and_back
CASES = {
    # nothing to end
    "wait": lambda s: ["wait"],
    "add": lambda s: [[M.Add(s.arr, run_time=0.5)]],
    # own shapes or copies
    "flash": lambda s: [[M.Flash(s.a)]],
    "circumscribe": lambda s: [[M.Circumscribe(s.a)]],
    "broadcast": lambda s: [[M.Broadcast(s.b)]],
    "passing_flash_thinning": lambda s: [[M.ShowPassingFlashWithThinningStrokeWidth(s.line)]],
    "focus_on": lambda s: [[M.FocusOn(s.a)]],
    "passing_flash": lambda s: [[M.ShowPassingFlash(s.line, time_width=0.3)]],
    "passing_flash_there_and_back": lambda s: [[M.ShowPassingFlash(s.line, time_width=0.3,
                                                                   rate_func=there_and_back)]],
    "fade_transform": lambda s: [[M.FadeTransform(s.a, s.b)]],
    "fade_transform_there_and_back": lambda s: [[M.FadeTransform(s.a, s.b, rate_func=there_and_back)]],
    "fade_transform_pieces": lambda s: [[M.FadeTransformPieces(s.a, s.b)]],
    # .animate
    "animate": lambda s: [[s.a.animate.shift(M.RIGHT).scale(0.5).set_color(M.RED)]],
    "animate_operand": lambda s: [[s.b.animate.next_to(s.a, M.UP)]],
    "animate_there_and_back": lambda s: [[s.a.animate(rate_func=there_and_back).shift(M.RIGHT)]],
    "animate_lagged": lambda s: [[M.VGroup(s.a, s.b).animate(lag_ratio=0.5).shift(M.UP)]],
    # turns
    "rotate": lambda s: [[M.Rotate(s.line, M.PI / 3)]],
    "rotate_reversed": lambda s: [[M.Rotate(s.line, M.PI / 3, reverse_rate_function=True)]],
    "rotate_about_point": lambda s: [[M.Rotate(s.line, M.PI / 2, about_point=M.RIGHT)]],
    "rotating": lambda s: [[M.Rotating(s.line, angle=M.PI / 2, run_time=1)]],
    "rotating_there_and_back": lambda s: [[M.Rotating(s.line, angle=M.PI / 2, run_time=1,
                                                      rate_func=there_and_back)]],
    "rotating_reversed": lambda s: [[M.Rotating(s.line, angle=M.PI / 2, run_time=1, reverse_rate_function=True)]],
    # transforms to a copy edited by the subject's methods
    "fade_to_color": lambda s: [[M.FadeToColor(s.a, M.RED)]],
    "fade_to_color_there_and_back": lambda s: [[M.FadeToColor(s.a, M.RED, rate_func=there_and_back)]],
    "scale_in_place": lambda s: [[M.ScaleInPlace(s.a, 2)]],
    "indicate": lambda s: [[M.Indicate(s.a)]],
    "grow_from_point": lambda s: [[M.GrowFromPoint(s.a, 2 * M.UP)]],
    "grow_from_center": lambda s: [[M.GrowFromCenter(s.a)]],
    "grow_from_edge": lambda s: [[M.GrowFromEdge(s.a, M.DOWN)]],
    "grow_arrow": lambda s: [[M.GrowArrow(s.arr)]],
    "spin_in": lambda s: [[M.SpinInFromNothing(s.a)]],
    # fades
    "fade_in_shift": lambda s: [[M.FadeIn(s.a, shift=M.UP)]],
    "fade_in_there_and_back": lambda s: [[M.FadeIn(s.a, shift=M.UP, rate_func=there_and_back)]],
    "fade_in_reversed": lambda s: [[M.FadeIn(s.a, shift=M.UP, reverse_rate_function=True)]],
    "fade_out_shift": lambda s: [[M.FadeOut(s.a, shift=M.UP)]],
    "fade_out_there_and_back": lambda s: [[M.FadeOut(s.a, shift=M.UP, rate_func=there_and_back)]],
    "fade_out_reversed": lambda s: [[M.FadeOut(s.a, shift=M.UP, reverse_rate_function=True)]],
    # reveals
    "create": lambda s: [[M.Create(s.line)]],
    "write": lambda s: [[M.Write(M.VGroup(s.a, s.b))]],
    "draw_border_then_fill": lambda s: [[M.DrawBorderThenFill(s.f)]],
    "create_reversed": lambda s: [[M.Create(s.line, reverse_rate_function=True)]],
    "create_there_and_back": lambda s: [[M.Create(s.line, rate_func=there_and_back)]],
    "show_increasing_subsets": lambda s: [[M.ShowIncreasingSubsets(M.VGroup(s.a, s.b))]],
    # indications that move and return
    "wiggle": lambda s: [[M.Wiggle(s.a)]],
    "wiggle_there_and_back": lambda s: [[M.Wiggle(s.a, rate_func=there_and_back)]],
    "apply_wave": lambda s: [[M.ApplyWave(s.line)]],
    "apply_wave_there_and_back": lambda s: [[M.ApplyWave(s.line, rate_func=there_and_back)]],
    # morphs
    "transform_from_copy": lambda s: [[M.TransformFromCopy(s.a, s.b)]],
    "transform_from_copy_there_and_back": lambda s: [[M.TransformFromCopy(s.a, s.b, rate_func=there_and_back)]],
    "transform_from_copy_reversed": lambda s: [[M.TransformFromCopy(s.a, s.b, reverse_rate_function=True)]],
    "replacement_transform": lambda s: [[M.ReplacementTransform(s.a, s.c)]],
    "replacement_transform_there_and_back": lambda s: [[M.ReplacementTransform(s.a, s.c, rate_func=there_and_back)]],
    # a move along a path
    "move_along_path": lambda s: [[M.MoveAlongPath(s.dot, s.path)]],
    "move_along_path_reversed": lambda s: [[M.MoveAlongPath(s.dot, s.path, reverse_rate_function=True)]],
    "move_along_path_there_and_back": lambda s: [[M.MoveAlongPath(s.dot, s.path, rate_func=there_and_back)]],
    "move_along_moving_path": lambda s: [[s.path.animate.shift(M.UP), M.MoveAlongPath(s.dot, s.path)]],
    # groups and wrappers
    "group_there_and_back": lambda s: [[M.AnimationGroup(s.a.animate.shift(M.RIGHT), rate_func=there_and_back)]],
    "speed_animate": lambda s: [[M.ChangeSpeed(s.a.animate.shift(M.RIGHT), speedinfo={0.5: 2})]],
    "speed_there_and_back": lambda s: [[M.ChangeSpeed(s.a.animate.shift(M.RIGHT), speedinfo={0.5: 2},
                                                      rate_func=there_and_back)]],
    "speed_group": lambda s: [[M.ChangeSpeed(M.AnimationGroup(s.a.animate.shift(M.RIGHT)), speedinfo={0.5: 2})]],
    "speed_linear": lambda s: [[M.ChangeSpeed(s.a.animate(rate_func=M.linear).shift(M.RIGHT), speedinfo={0.5: 2})]],
    "speed_linear_short": lambda s: [[M.ChangeSpeed(s.a.animate(run_time=0.35, rate_func=M.linear).shift(M.RIGHT),
                                                    speedinfo={0.5: 2})]],
    # what propagates: a replay reading an object whose state is not known; operands read as
    # the play began in either order of a parallel group; two writers of one object
    # each play's animations made at its own line, in script order (a builder made earlier
    # would build its target where the object stood then)
    "stale_operand": lambda s: [lambda: s.play(s.a.animate.shift(M.RIGHT)),
                                lambda: s.play(s.a.animate(rate_func=lambda t: 0.5 * t).shift(M.RIGHT)),
                                lambda: s.play(s.b.animate.move_to(s.a))],
    "parallel_operand": lambda s: [[M.AnimationGroup(s.a.animate.shift(M.RIGHT), s.b.animate.shift(M.UP)),
                                    s.c.animate.move_to(s.a)]],
    "parallel_operand_after": lambda s: [[s.c.animate.move_to(s.a),
                                          M.AnimationGroup(s.a.animate.shift(M.RIGHT), s.b.animate.shift(M.UP))]],
    "two_writers": lambda s: [[s.a.animate.shift(M.RIGHT), s.a.animate.shift(M.UP)]],
    "succession_replacement": lambda s: [[M.Succession(s.c.animate.shift(M.UP), M.ReplacementTransform(s.a, s.c))]],
    # a fade beside an edit of its subject: Manim finishes them in order, the later one's end standing
    "race_fade_then_edit": lambda s: [[M.FadeIn(s.a), s.a.animate.shift(M.RIGHT)]],
    "race_edit_then_fade": lambda s: [[s.a.animate.shift(M.RIGHT), M.FadeIn(s.a)]],
    # two members of one owner, each moved by its own leaf: neither writes the other
    "siblings_in_one_owner": lambda s: [lambda: s.add(M.VGroup(s.a, s.b)),
                                        [s.a.animate.shift(M.UP), s.b.animate.shift(M.DOWN)]],
    "two_writers_last_finishes_first": lambda s: [[s.a.animate(run_time=2).shift(M.RIGHT),
                                                   s.a.animate(run_time=1).shift(M.UP).set_color(M.RED)]],
    "two_paint_writers": lambda s: [[s.a.animate.set_color(M.RED), s.a.animate.set_color(M.BLUE)]],
    "two_paint_writers_keys_differ": lambda s: [[s.f.animate.set_stroke(opacity=0.35),
                                                 s.f.animate.set_fill(opacity=0.35)]],
    "succession_fade_after_move": lambda s: [[M.Succession(M.FadeIn(s.dot), M.MoveAlongPath(s.dot, s.path),
                                                           M.FadeOut(s.dot))]],
    "lagged_group_fade_after_move": lambda s: [[M.AnimationGroup(M.FadeIn(s.dot), M.MoveAlongPath(s.dot, s.path),
                                                                 M.FadeOut(s.dot), lag_ratio=1)]],
    # several animations that stand apart (no shared object, none reading another): each ends as alone
    "apart_moves": lambda s: [[s.a.animate.shift(M.RIGHT).scale(0.5), s.b.animate.shift(M.UP).set_color(M.RED)]],
    "apart_fade_ins": lambda s: [[M.FadeIn(s.a, shift=M.UP), M.FadeIn(s.b, shift=M.DOWN)]],
    "apart_reveals": lambda s: [[M.Create(s.line), M.DrawBorderThenFill(s.f), M.Write(s.c)]],
    "apart_indications": lambda s: [[M.Indicate(s.a), M.Wiggle(s.b), M.ApplyWave(s.line)]],
    "apart_turns_and_paint": lambda s: [[M.Rotate(s.line, M.PI / 3), M.FadeToColor(s.a, M.RED),
                                         M.ScaleInPlace(s.b, 2)]],
    "apart_fade_out_grow": lambda s: [[M.FadeOut(s.a, shift=M.UP), M.GrowFromCenter(s.b), M.SpinInFromNothing(s.c)]],
    "apart_succession": lambda s: [[M.Succession(M.FadeIn(s.a), s.b.animate.shift(M.UP), M.Create(s.line))]],
    "apart_flash_fade_out": lambda s: [[M.ShowPassingFlash(s.line, time_width=0.3), M.FadeOut(s.a),
                                        s.b.animate.shift(M.UP)]],
    # two fades, then an owner made after them moved and scaled (ap chem S12_Payoff's shape)
    "apart_owner_edit_after": lambda s: [[M.FadeIn(s.a), M.FadeIn(s.b)],
                                         lambda: setattr(s, "g", M.VGroup(s.a, s.b)),
                                         lambda: s.play(s.g.animate.scale(0.72).move_to([0, 2.35, 0]))],
    # a point read at the line is a constant, not an operand
    "apart_constant_point": lambda s: [[s.a.animate.move_to(s.c.get_center()), s.b.animate.shift(M.UP)]],
    # a move along a path beside another animation that touches neither the mover nor the path (main's behaviour,
    # C3's class 4); "move_along_moving_path" is the refused twin, its path moved by the other animation
    "apart_move_along_path": lambda s: [[M.MoveAlongPath(s.dot, s.path), M.Create(s.c)]],
    # not apart: a mobject operand, a nested family, a leaf off the list, an end not proved
    "together_operand": lambda s: [[s.a.animate.shift(M.RIGHT), s.b.animate.next_to(s.a, M.UP)]],
    "together_mobject_operand": lambda s: [[s.a.animate.move_to(s.c), s.c.animate.shift(M.UP)]],
    "together_nested": lambda s: [[s.a.animate.shift(M.RIGHT), M.FadeIn(M.VGroup(s.a, s.b), shift=M.UP)]],
    "together_off_list": lambda s: [[s.a.animate.shift(M.RIGHT), M.ReplacementTransform(s.b, s.c)]],
    "together_unknown_end": lambda s: [[M.FadeIn(s.a, shift=M.UP, rate_func=there_and_back), s.b.animate.shift(M.UP)]],
    # a TransformFromCopy beside others where no other one touches its source or target; refused where one does
    "tfc_beside_fade_in": lambda s: [[M.TransformFromCopy(s.a, s.b), M.FadeIn(s.c, shift=M.UP)]],
    "tfc_beside_write": lambda s: [[M.TransformFromCopy(s.a, s.b), M.Write(s.c)]],
    "tfc_source_faded_in": lambda s: [[M.TransformFromCopy(s.a, s.b), M.FadeIn(s.a, shift=M.UP)]],
    "tfc_source_written": lambda s: [[M.TransformFromCopy(s.a, s.b), M.Write(s.a)]],
    # a box read of a TransformFromCopy's target through next_to, on an object off the timeline
    "tfc_then_next_to": lambda s: [[M.TransformFromCopy(s.a, s.b)], lambda: s.arr.next_to(s.b, M.UP)],
}

for name, body in CASES.items():
    run(name, body)
json.dump(out, open(sys.argv[1], "w"), indent=0, sort_keys=True)
