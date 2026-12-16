"""Four release-side toys for C3's per-class narrowing of BAKE_ANIMATION_INPUT (V10 for V5 and C3, 2026-12-15),
under the pinned Manim CE 0.20.1. Each toy runs a scene updater that writes an object the play reads, and records
per frame what the animation holds and what is drawn. The writes vary with the writer's call number n, so a captured
copy names the write it holds.

  T1_Succession   Succession(A, sq.animate.shift(RIGHT*3)); the writer sets sq's x to -2 - 0.01n every frame.
                  When the second member begins (its begin is wrapped), and its starting and target copies per frame.
  T2_Transform    Transform(a, b); the writer sets b's x to 2 + 0.01n every frame. target_copy and live b per frame,
  T2_Replacement  and the same with ReplacementTransform; after the play (writer removed) the scene's mobjects.
  T3_WiggleGroup  Wiggle(VGroup(s1, s2)); the writer shifts s1 up 0.05n at its n-th call. Each member's centre and
  T3_WiggleGroupS2  points hash per frame, and every scale or rotate about-point Wiggle computes, with the submobject
  T3_WiggleOne    it is for and both members' centres at that moment. T3_WiggleGroupS2: the same, the writer on s2.
                  T3_WiggleOne: Wiggle(s) with the writer shifting s.
  T4_AnimateZ     sq.animate.set_z_index(2).shift(RIGHT*3); the writer sets z_index 5 every frame.
  T4_AnimateAttr  sq.animate.set_tag("M").shift(RIGHT*3), set_tag a method that sets a plain attribute; the writer
                  sets sq.tag = "W<n>" every frame. For both: z_index, tag and x per frame, inside finish (before the
                  replay, and at interpolate(1), after it) and after the play.

Rows: {"scene", "ev", "frame", ...}. ev is "frame" (made from a renderer.render hook: frame k = renders so far, so a
row shows the state that frame draws), "write" (the writer's call: n and the frame being made), "begin", "about",
"finish", "post". Drawing is off (dry run); one JSON row per line.
    <0.20.1 venv>/bin/python -I toys4.py OUT.jsonl"""
import hashlib
import json
import sys

from manim import (DOWN, LEFT, RIGHT, UP, Circle, ReplacementTransform, Scene, Square, Succession, Transform,
                   Triangle, VGroup, Wiggle, config)

OUT = open(sys.argv[1], "w")


def h(m):
    return hashlib.blake2b(m.points.tobytes(), digest_size=8).hexdigest() if len(m.points) else None


def xy(m):
    c = m.get_center()
    return [round(float(c[0]), 6), round(float(c[1]), 6)]


def cp(m):
    return None if m is None or not len(m.points) else [round(float(m.get_x()), 6), h(m)]


class Toy(Scene):
    def emit(self, ev, **kw):
        OUT.write(json.dumps({"scene": type(self).__name__, "ev": ev, "frame": self.k, **kw}) + "\n")

    def frame_row(self):  # what this frame draws; overridden per toy
        return {}

    def construct(self):
        self.k = 0
        orig = self.renderer.render

        def rec(scene, t, moving):
            self.emit("frame", t=round(float(self.last_t), 6), **self.frame_row())
            r = orig(scene, t, moving)
            self.k += 1
            return r
        self.renderer.render = rec
        self.body()

    def writer_of(self, act):
        st = {"n": 0}

        def writer(dt):  # a scene updater: Manim calls these last in each frame's update
            st["n"] += 1
            v = act(st["n"])
            self.emit("write", n=st["n"], v=v)
        return writer


class T1_Succession(Toy):
    def body(self):
        sq, other = Square(), Circle().shift(UP * 2)
        self.add(sq, other)
        b = sq.animate.shift(RIGHT * 3).build()
        self.second = b
        ob = b.begin

        def begin():
            self.emit("begin", sq_x=round(float(sq.get_x()), 6), sq_hash=h(sq))
            ob()
            self.emit("begun", starting=cp(b.starting_mobject), target_copy=cp(b.target_copy))
        b.begin = begin
        self.sq = sq
        self.add_updater(self.writer_of(lambda n: round(float(sq.set_x(-2 - 0.01 * n).get_x()), 6)))
        self.play(Succession(other.animate.shift(LEFT), b))

    def frame_row(self):
        b = self.second
        return {"x": round(float(self.sq.get_x()), 6), "starting": cp(getattr(b, "starting_mobject", None)),
                "target_copy": cp(getattr(b, "target_copy", None))}


class T2_Transform(Toy):
    CLS = Transform

    def body(self):
        a, b = Square().shift(LEFT * 2), Circle().shift(RIGHT * 2)
        self.a, self.b = a, b
        self.add(a)
        w = self.writer_of(lambda n: round(float(b.set_x(2 + 0.01 * n).get_x()), 6))
        self.add_updater(w)
        self.anim = self.CLS(a, b)
        self.play(self.anim)
        self.remove_updater(w)
        self.emit("post", target_copy=cp(self.anim.target_copy),
                  mobjects=[["a" if m is a else "b" if m is b else type(m).__name__, cp(m)] for m in self.mobjects])

    def frame_row(self):
        an = getattr(self, "anim", None)
        return {"a": cp(self.a), "b": cp(self.b), "target_copy": cp(getattr(an, "target_copy", None)),
                "starting": cp(getattr(an, "starting_mobject", None))}


class T2_Replacement(T2_Transform):
    CLS = ReplacementTransform


class T3_WiggleGroup(Toy):
    GROUP = True
    WRITE = "s1"

    def body(self):
        s1 = Square(side_length=1).shift(LEFT * 1.5)
        s2 = Triangle().shift(RIGHT * 1.5)
        self.s1, self.s2 = s1, s2
        mob = VGroup(s1, s2) if self.GROUP else s1
        self.add(mob)
        tgt = s1 if self.WRITE == "s1" else s2
        self.add_updater(self.writer_of(lambda n: xy(tgt.shift(UP * 0.05 * n))))
        an = Wiggle(mob)
        cur = {"sub": None}
        oi = an.interpolate_submobject

        def isub(sub, start, alpha):
            cur["sub"] = "s1" if sub is s1 else "s2" if sub is s2 else type(sub).__name__
            return oi(sub, start, alpha)
        an.interpolate_submobject = isub
        for kind in ("scale", "rotate"):
            og = getattr(an, f"get_{kind}_about_point")

            def g(og=og, kind=kind):
                p = og()
                self.emit("about", kind=kind, sub=cur["sub"], point=[round(float(p[0]), 6), round(float(p[1]), 6)],
                          s1=xy(s1), s2=xy(s2) if self.GROUP else None)
                return p
            setattr(an, f"get_{kind}_about_point", g)
        self.anim = an
        self.play(an)

    def frame_row(self):
        r = {"s1": xy(self.s1), "s1_hash": h(self.s1)}
        if self.GROUP:
            r.update(s2=xy(self.s2), s2_hash=h(self.s2))
        return r


class T3_WiggleGroupS2(T3_WiggleGroup):
    WRITE = "s2"


class T3_WiggleOne(T3_WiggleGroup):
    GROUP = False


class Tagged(Square):
    tag = None

    def set_tag(self, v):
        self.tag = v
        return self


class T4_AnimateZ(Toy):
    ATTR = False

    def state(self):
        return {"z": self.sq.z_index, "tag": self.sq.tag, "x": round(float(self.sq.get_x()), 6), "hash": h(self.sq)}

    def body(self):
        sq = Tagged()
        self.sq = sq
        self.add(sq)
        if self.ATTR:
            an = sq.animate.set_tag("M").shift(RIGHT * 3).build()
            act = lambda n: setattr(sq, "tag", f"W{n}") or sq.tag
        else:
            an = sq.animate.set_z_index(2).shift(RIGHT * 3).build()
            act = lambda n: sq.set_z_index(5).z_index
        w = self.writer_of(act)
        self.add_updater(w)
        fl = {"in": False}
        of, oi = an.finish, an.interpolate

        def finish():
            self.emit("finish", at="before replay", **self.state())
            fl["in"] = True
            of()
            fl["in"] = False
            self.emit("finish", at="after", **self.state())

        def interp(alpha):
            if fl["in"]:
                self.emit("finish", at=f"interpolate({alpha}) call, after replay", **self.state())
            return oi(alpha)
        an.finish, an.interpolate = finish, interp
        self.play(an)
        self.remove_updater(w)
        self.emit("post", **self.state())

    def frame_row(self):
        return self.state()


class T4_AnimateAttr(T4_AnimateZ):
    ATTR = True


TOYS = (T1_Succession, T2_Transform, T2_Replacement, T3_WiggleGroup, T3_WiggleGroupS2, T3_WiggleOne, T4_AnimateZ, T4_AnimateAttr)

if __name__ == "__main__":
    import manim
    assert manim.__version__ == "0.20.1", manim.__version__
    config.dry_run = True
    config.disable_caching = True
    config.verbosity = "ERROR"
    config.progress_bar = "none"
    config.frame_rate = 10
    for c in TOYS:
        c().render()
    OUT.close()
