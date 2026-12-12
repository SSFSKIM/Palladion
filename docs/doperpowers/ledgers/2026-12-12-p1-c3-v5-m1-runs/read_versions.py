"""What an updater READS of an animated object at each kind of call, in the pinned Manim CE 0.20.1: the pins for V5's
closed table of read versions (rows 1, 2, 5, 5b, 7, 7b, 8, and rules 2 and 4 of section 3), V10 for C3, 2026-12-12.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I -B read_versions.py

The harness is the updater-calls golden's (tests/parity/generators/updater_calls.py at 378004ede), restated here so the
file runs alone: a real Scene through the release's full loop at 30 fps with the raster stubbed (frames are counted and
the watched objects read at every frame the renderer writes, never drawn). Each reader is an updater whose call records
what it reads of watched objects (x, y or fill opacity, through the getters `get_x`, `get_y`, `get_fill_opacity`) and
writes nothing (a scene's reader sits on a dot of its own; a copy's reader is attached to the animated object, so the
release calls it on the play's copies). A call is recorded with the golden's fields: `frame` (the frames written before
it; a call in a frame's update falls before frame `frame` is written), `item` (i during the i-th play or wait, i - 0.5 in
the body before it), `place` (the innermost release function leading to it: update_to_time, begin,
compile_animation_data, finish, clean_up_from_scene, play_internal; in the body add_updater or resume_updating) and
`role` (original, or the animation copy it is on).

Beside each read value the output prints the watched object's value in the candidate states the stage holds:
  shown(k)   the row the renderer wrote for frame `frame` (what frame k shows; absent if no frame k follows),
  shown(k-1) the row for frame `frame` - 1 (absent at frame 0),
  end(prev)  the `after` row of the item before (its state once it returned: finish, clean-up and after-loop update done),
and marks which of them the read equals (exactly, as float64)."""
from __future__ import annotations

import os
import sys
import tempfile

import manim
from manim import (DOWN, LEFT, RIGHT, UP, Dot, FadeIn, LaggedStart, Scene, Square, tempconfig)
from manim.animation.animation import Animation
from manim.renderer.cairo_renderer import CairoRenderer

FPS = 30
PLACES = ("update_to_time", "begin", "compile_animation_data", "finish", "clean_up_from_scene", "play_internal")
BODY_PLACES = ("resume_updating", "add_updater")
MANIM = os.path.dirname(manim.__file__)
GET = {"x": lambda m: float(m.get_x()), "y": lambda m: float(m.get_y()), "opacity": lambda m: float(m.get_fill_opacity())}
R: dict = {}


def reset():
    R.clear()
    R.update(frames=0, item=-0.5, next_item=0, reads=[], phase=[], row_frame=[], row_item=[], watch={}, rows={},
             originals={}, scene=None, items=[])


def original(name, m):
    R["originals"][id(m)] = (name, m)
    return m


def watch(objects):
    R["watch"] = objects
    R["rows"] = {n: [] for n in objects}


def where(m):
    place = body = None
    role = "original" if id(m) in R["originals"] else None
    f = sys._getframe(3)
    while f is not None:
        if f.f_code.co_filename.startswith(MANIM):
            name = f.f_code.co_name
            if role is None and name == "update_mobjects" and isinstance(f.f_locals.get("self"), Animation) \
                    and "mob" in f.f_locals:
                anim, mob = f.f_locals["self"], f.f_locals["mob"]
                attr = next((a for a in ("starting_mobject", "target_mobject", "target_copy", "ending_mobject",
                                         "mobject") if getattr(anim, a, None) is mob), "?")
                role = f"{type(anim).__name__}.{attr}" + ("" if mob is m else " member")
            if place is None and name in PLACES:
                place = name
            if body is None and name in BODY_PLACES:
                body = name
        f = f.f_back
    return place or body or "other", role or "other"


def reader(handle, reads, takes_dt=True):
    """An updater that records what it reads: `reads` is [(watched name, property)]; it writes nothing."""
    def call(m, dt):
        place, role = where(m)
        objs = R["watch"]
        R["reads"].append([R["frames"], R["item"], place, handle, role, dt,
                           [(n, p, GET[p](objs[n])) for n, p in reads]])
    if takes_dt:
        def updater(m, dt):
            call(m, float(dt))
    else:
        def updater(m):
            call(m, None)
    updater.__name__ = handle
    return updater


def snap():
    return {n: {p: g(m) for p, g in GET.items()} for n, m in R["watch"].items()}


def add_frame(self, frame, num_frames=1):
    if self.skip_animations:
        return
    s = snap()
    for i in range(num_frames):
        R["phase"].append("frame"); R["row_frame"].append(R["frames"] + i); R["row_item"].append(R["item"])
        for n in R["watch"]:
            R["rows"][n].append(s[n])
    R["frames"] += num_frames
    self.time += num_frames / self.camera.frame_rate


CairoRenderer.add_frame = add_frame
CairoRenderer.update_frame = lambda self, *a, **k: None
CairoRenderer.get_frame = lambda self: None
CairoRenderer.save_static_frame_data = lambda self, scene, static_mobjects: setattr(self, "static_image", None)
Scene.add_sound = lambda self, *a, **k: None
_play = Scene.play


def play(self, *a, **k):
    i = R["next_item"]
    R["item"] = float(i)
    _play(self, *a, **k)
    s = snap()
    R["phase"].append("after"); R["row_frame"].append(R["frames"]); R["row_item"].append(R["item"])
    for n in R["watch"]:
        R["rows"][n].append(s[n])
    R["item"] = i + 0.5
    R["next_item"] = i + 1


Scene.play = play


def item(sc, kind, run_time, *anims, **kw):
    R["items"].append([kind, run_time])
    if kind == "wait":
        sc.wait(run_time, **kw)
    else:
        sc.play(*anims, run_time=run_time, **kw)


# ---- the scenes
def v10_1(sc):
    """Row 1: (a) a scene updater on dot o reads s.x on every frame of play(s.animate.shift(RIGHT)) (O); (b) in
    play(A.animate.shift(RIGHT), B.animate.shift(UP)) an updater on B, so called on B's copies, reads A.x (C, A
    the earlier item); (c) a lagged group, LaggedStart(A.animate.shift(LEFT), B.animate.shift(DOWN), lag_ratio=0.5),
    read by o's scene updater (O; the group's clamped call on the frame a member leaves)."""
    s, o = original("s", Square()), original("o", Dot(3 * DOWN))
    A, B = original("A", Dot(2 * LEFT)), original("B", Dot(2 * RIGHT))
    sc.add(s, o, A, B)
    watch({"s": s, "A": A, "B": B})
    o.add_updater(reader("o reads s.x, A.x", [("s", "x"), ("A", "x")]))
    item(sc, "play", 0.2, s.animate.shift(RIGHT))
    B.add_updater(reader("B's copies read A.x", [("A", "x")]))
    item(sc, "play", 0.2, A.animate.shift(RIGHT), B.animate.shift(UP))
    B.clear_updaters()
    item(sc, "play", 0.3, LaggedStart(A.animate.shift(LEFT), B.animate.shift(DOWN), lag_ratio=0.5))


def v10_2(sc):
    """Row 2 for copies: in play(A.animate.shift(RIGHT), B.animate.shift(UP)) an updater on A, called on A's copies
    before A's interpolate, reads A.x (C own) and B.y (C later; B moves in y)."""
    A, B = original("A", Dot(2 * LEFT)), original("B", Dot(2 * RIGHT))
    sc.add(A, B)
    watch({"A": A, "B": B})
    A.add_updater(reader("A's copies read A.x, B.y", [("A", "x"), ("B", "y")]))
    item(sc, "play", 0.2, A.animate.shift(RIGHT), B.animate.shift(UP))


def v10_3(sc):
    """Row 2 at a finish: play(A.animate.shift(RIGHT), B.animate.shift(UP), run_time=0.25), 0.25 s not whole frames
    (frames at t = 0 .. 7/30), an updater on A reading B.y at A's finish resume (F, B the later item, not yet
    finished), and at the after-loop call."""
    A, B = original("A", Dot(2 * LEFT)), original("B", Dot(2 * RIGHT))
    sc.add(A, B)
    watch({"A": A, "B": B})
    A.add_updater(reader("A reads B.y", [("B", "y")]))
    item(sc, "play", 0.25, A.animate.shift(RIGHT), B.animate.shift(UP))


def v10_4(sc):
    """Rows 5, 5b, 8 (filled squares, so fill opacity is what FadeIn moves): FadeIn(sq) first in the scene, read at frame 0 (Z) and on its frames by a scene updater on o;
    the same updater at the after-loop call (A); a body call_updater (B) by a second reader; a wait's entry (E);
    and FadeIn(sq2), with sq2 already on the scene, read before its begin (A, B, E: row 5b) and at its first frame (N)."""
    sq, sq2, o, o2 = (original("sq", Square(fill_opacity=1)), original("sq2", Square(fill_opacity=1).shift(3 * RIGHT)),
                      original("o", Dot(3 * DOWN)),
                      original("o2", Dot(3 * UP)))
    sc.add(o, sq2)
    watch({"sq": sq, "sq2": sq2})
    o.add_updater(reader("o reads sq, sq2 opacity", [("sq", "opacity"), ("sq2", "opacity")]))
    item(sc, "play", 0.1, FadeIn(sq))
    sc.add(o2)
    o2.add_updater(reader("o2 (call_updater) reads sq, sq2 opacity", [("sq", "opacity"), ("sq2", "opacity")]),
                   call_updater=True)
    item(sc, "wait", 0.1)
    item(sc, "play", 0.1, FadeIn(sq2))


def v10_5(sc):
    """Rows 7, 7b: a body sq.move_to(2 RIGHT) between two plays, read by a call_updater before it and one after it
    (B), by a wait's entry (E) and by the first frame of a following play (N)."""
    sq, o, b1, b2 = (original("sq", Square()), original("o", Dot(3 * DOWN)), original("b1", Dot(3 * UP)),
                     original("b2", Dot(3 * UP + RIGHT)))
    sc.add(sq, o)
    watch({"sq": sq})
    o.add_updater(reader("o reads sq.x", [("sq", "x")]))
    item(sc, "play", 0.1, sq.animate.shift(UP))
    sc.add(b1)
    b1.add_updater(reader("b1 (call_updater, before the set) reads sq.x", [("sq", "x")]), call_updater=True)
    sq.move_to(2 * RIGHT)
    sc.add(b2)
    b2.add_updater(reader("b2 (call_updater, after the set) reads sq.x", [("sq", "x")]), call_updater=True)
    item(sc, "wait", 0.1)
    item(sc, "play", 0.1, sq.animate.shift(DOWN))


def v10_6(sc):
    """Rule 2 and rule 4: (a) during play(A.animate.shift(RIGHT)) a scene reader on r, listed before an outright
    writer on w that sets A.x, reads A.x between the animation's write and the writer's; (b) the golden's case-40 shape,
    P (parent of C) each with a dt updater under P.animate(suspend_mobject_updating=False).shift(RIGHT), read by a
    reader on another dot o."""
    A, r, w = original("A", Dot(2 * LEFT)), original("r", Dot(3 * DOWN)), original("w", Dot(3 * DOWN + RIGHT))
    P, C, o = original("P", Square(2.0)), original("C", Square(1.0)), original("o", Dot(3 * UP))
    P.add(C)
    sc.add(A, r, w)
    watch({"A": A, "P": P, "C": C})
    r.add_updater(reader("r reads A.x (before the writer)", [("A", "x")]))
    w.add_updater(lambda m: A.set_x(A.get_x() + 0.5))
    item(sc, "play", 0.1, A.animate.shift(RIGHT))
    w.clear_updaters(); r.clear_updaters()
    for m in (P, C):
        m.add_updater(lambda m, dt: m.shift(RIGHT * (1 / 64 + dt)))
    sc.add(P, o)
    o.add_updater(reader("o reads P.x, C.x", [("P", "x"), ("C", "x")]))
    item(sc, "play", 0.1, P.animate(suspend_mobject_updating=False).shift(RIGHT))


SCENES = [("V10-1", "row 1", v10_1), ("V10-2", "row 2 (copies)", v10_2), ("V10-3", "row 2 (finish)", v10_3),
          ("V10-4", "rows 5, 5b, 8", v10_4), ("V10-5", "rows 7, 7b", v10_5), ("V10-6", "rules 2 and 4", v10_6)]


def run(build):
    reset()

    class Case(Scene):
        def construct(self):
            R["scene"] = self
            build(self)
    with tempfile.TemporaryDirectory() as media, tempconfig({
            "frame_rate": FPS, "pixel_width": 160, "pixel_height": 90, "dry_run": True, "disable_caching": True,
            "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
        Case().render()


def fmt(v):
    return "-" if v is None else f"{v:.9g}"


def main():
    only = sys.argv[1:]
    print(f"# manim {manim.__version__}, {FPS} fps; read_versions.py (V10 for C3, the pins for V5's table)")
    for name, pins, build in SCENES:
        if only and name not in only:
            continue
        run(build)
        print(f"\n## {name} ({pins}): {build.__doc__.split(chr(10))[0]}")
        print("#   " + " ".join(build.__doc__.split()))
        frame_row = {(n, R["row_frame"][j]): R["rows"][n][j] for n in R["watch"] for j in range(len(R["phase"]))
                     if R["phase"][j] == "frame"}
        after = {}
        for j in range(len(R["phase"])):
            if R["phase"][j] == "after":
                for n in R["watch"]:
                    after[(n, R["row_item"][j])] = R["rows"][n][j]
        print(f"#   items {R['items']}; frames {R['frames']}")
        for fr, it, place, handle, role, dt, reads in R["reads"]:
            for n, p, v in reads:
                sk = frame_row.get((n, fr), {}).get(p)
                sb = frame_row.get((n, fr - 1), {}).get(p)
                prev = after.get((n, float(int(it + 0.5) - 1)) if it != int(it) else (n, it - 1), {}).get(p)
                eq = [lab for lab, c in (("shown(k)", sk), ("shown(k-1)", sb), ("end(prev)", prev)) if c is not None and c == v]
                print(f"frame {fr:3d} item {it:4} {place:23} {role:42} {handle:40} {n}.{p} = {fmt(v):>12}   "
                      f"shown(k) {fmt(sk):>12}  shown(k-1) {fmt(sb):>12}  end(prev) {fmt(prev):>12}   = {', '.join(eq) or 'none'}")


if __name__ == "__main__":
    main()
