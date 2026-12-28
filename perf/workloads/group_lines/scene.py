"""A group of COUNT things moved by its own box at three lines after plays, and then following a value: what the SDK takes to
write it, in time and in the package.

    tools/env python3 perf/workloads/group_lines/scene.py --at 1.5          a picture; COUNT=1000 for more things

Each thing's step reads the box of them all, so a package that wrote that box once for each thing grew with the square of them:
51 MB and 84 s for 300 things and the three lines, where the box written once for each line takes 0.8 MB and about a second.
`python/palladion/timeline/tests/test_lines.py` holds the film to its size and time."""

import os

import palladion as P


def scene(count: int = 300, followed: bool = True) -> P.Scene:
    shot, value, post = P.Scene(fps=30), P.ValueTracker(0.), P.Square(.5, color="#f2a65a", fill_opacity=1).move_to((-4, -2, 0))
    wide = round((count * 2) ** .5)
    tiles = P.VGroup(*(P.Square(.12, color=("#58c4dd", "#83c167", "#e56b6f")[(k % wide + k // wide) % 3], fill_opacity=.9)
                       .shift((k % wide * .16, k // wide * .16, 0)) for k in range(count)))
    shot.add(value, post, tiles)
    for way, to in ((P.UP, (-2, -1.5, 0)), (P.RIGHT, (0, 1.5, 0)), (P.DOWN, (1, 0, 0))):
        shot.play(post.animate.move_to(to), run_time=.3)
        tiles.next_to(post, way)
    if followed:
        shot.wait(.2)
        tiles.always.set_x(value.get_value())
        shot.play(value.animate.set_value(-3), run_time=.5)
    shot.wait(.2)
    return shot


if __name__ == "__main__":
    P.run(scene(int(os.getenv("COUNT", 300))))
