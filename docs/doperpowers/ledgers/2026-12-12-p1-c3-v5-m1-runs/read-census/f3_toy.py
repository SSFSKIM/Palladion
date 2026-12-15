"""F3's narrowing (C3, 2026-12-13): an independent scene writer overwrites the animated property under `.animate`, on
every frame (F3Every) and on alternate frames (F3Alt). Per frame: the frame, whether the writer wrote, the square's
drawn x, and the captured starting and target copies' x and point hashes, so the run shows whether the copies change.
    <0.20.1 venv>/bin/python -I f3_toy.py OUT.jsonl"""
import hashlib, json, sys
from manim import *

OUT = open(sys.argv[1], "w")


def h(m):
    return hashlib.blake2b(m.points.tobytes(), digest_size=8).hexdigest()


class Base(Scene):
    EVERY = 1

    def construct(self):
        sq = Square()
        self.add(sq)
        st = {"n": 0}

        def writer(dt):  # a scene updater, last in each frame's update
            st["n"] += 1
            if st["n"] % self.EVERY == 0:
                sq.set_x(-2.0)
                st["wrote"] = True
            else:
                st["wrote"] = False
        self.add_updater(writer)
        anim = sq.animate.shift(RIGHT * 3)
        self._anim, self._sq, self._st = anim, sq, st
        self.play(anim, run_time=1)
        self.wait(0.2)


def make(cls_name, every):
    class C_(Base):
        EVERY = every

        def construct(self):
            orig = self.renderer.render

            def rec(scene, t, moving):
                a = self.animations[0] if getattr(self, "animations", None) else None
                row = {"scene": cls_name, "frame": int(round(self.renderer.time * 10)), "wrote": self._st.get("wrote"),
                       "x": round(float(self._sq.get_x()), 6)}
                for nm in ("starting_mobject", "target_copy"):
                    cp = getattr(a, nm, None) if a is not None else None
                    if cp is not None and len(cp.points):  # a Wait's copy has no points
                        row[nm] = [round(float(cp.get_x()), 6), h(cp)]
                OUT.write(json.dumps(row) + "\n")
                return orig(scene, t, moving)
            self.renderer.render = rec
            super().construct()
    C_.__name__ = cls_name
    return C_


F3Every = make("F3Every", 1)
F3Alt = make("F3Alt", 2)

if __name__ == "__main__":
    config.dry_run = True
    config.disable_caching = True
    config.verbosity = "ERROR"
    config.progress_bar = "none"
    config.frame_rate = 10
    for c in (F3Every, F3Alt):
        c().render()
    OUT.close()
