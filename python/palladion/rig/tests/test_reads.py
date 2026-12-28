"""What a line of the script finds on the stage."""
import palladion as P
from palladion.rig.reads import on_stage


def test_what_is_on_the_stage_at_a_line_of_the_script():
    s, ball, box, pair = P.Scene(), P.Sphere(), P.Box(1, 1, 1), P.Group(P.Sphere(), P.Sphere())
    s.add(ball, box, pair)
    there = lambda: {type(h).__name__ if h.node is not pair.node else "pair" for h in on_stage(ball.node)}  # noqa: E731
    assert there() == {"Sphere", "Box", "pair"}  # and not the pair's members by themselves
    assert len(on_stage(ball.node)) == 3
    s.play(box.animate.shift((1, 0, 0)))
    s.remove(box)
    assert there() == {"Sphere", "pair"}
    s.add(P.Torus())
    s.wait(.1)
    assert there() == {"Sphere", "pair", "Torus"}
