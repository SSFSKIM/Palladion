"""Release reads of a plain group after a replacement edits its list.

Use the pinned Manim environment: python -I owner_views.py OUT.jsonl
Each second play is constructed after the replacement returns, not before.
"""

import json
import sys
import tempfile
from pathlib import Path

import manim as M

CASES = ("fade", "indicate", "write", "placement", "morph", "live")


def sample(member):
    points = member.points.reshape(-1, 3)
    if len(points) == 0:
        return None
    return {"bounds": [*points.min(axis=0)[:2], *points.max(axis=0)[:2]],
            "style": [*member.fill_rgbas[0], *member.stroke_rgbas[0], float(member.stroke_width)]}


def record(name, out):
    class Example(M.Scene):
        def construct(self):
            p = M.Square().shift(2 * M.LEFT)
            r = M.Circle().shift(3 * M.RIGHT)
            target = M.Triangle().shift(M.LEFT + 2 * M.UP)
            owner = M.VGroup(p, r)
            dot = M.Dot(2 * M.DOWN)
            self.add(owner, dot)
            if name == "live":
                dot.add_updater(lambda d: d.next_to(owner, M.UP))
            real = self.renderer.render
            frame = 0

            def render(scene, time, moving):
                nonlocal frame
                if frame >= 10 or name == "live":
                    members = [dot] if name in ("placement", "live") else owner.family_members_with_points()
                    data = {"case": name, "frame": frame, "members": [sample(m) for m in members]}
                    print(json.dumps(data, allow_nan=False), file=out)
                frame += 1
                real(scene, time, moving)

            self.renderer.render = render
            self.play(M.ReplacementTransform(p, target))
            assert owner[0] is target and owner[1] is r
            action = {
                "fade": lambda: M.FadeOut(owner),
                "indicate": lambda: M.Indicate(owner),
                "write": lambda: M.Write(owner),
                "placement": lambda: dot.animate.next_to(owner, M.UP),
                "morph": lambda: M.ReplacementTransform(owner, M.VGroup(M.Square(), M.Triangle())),
                "live": lambda: target.animate.shift(M.UP),
            }[name]()
            self.play(action)
            self.renderer.render = real
            assert frame == 20, (name, frame)

    Example().render()


if __name__ == "__main__":
    assert M.__version__ == "0.20.1"
    with Path(sys.argv[1]).open("w") as out, tempfile.TemporaryDirectory() as media, M.tempconfig({
            "frame_rate": 10, "pixel_width": 160, "pixel_height": 90, "dry_run": True,
            "disable_caching": True, "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
        for name in CASES:
            record(name, out)
        print(json.dumps({"manim": M.__version__, "fps": 10, "cases": CASES}), file=out)
