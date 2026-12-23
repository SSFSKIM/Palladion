"""Native cut of S16_Recap, same artwork and release windows as scene.py.

One development timeline, not an extra origin. The starts are measured
movie positions, not waits recomputed from fractional speech estimates.
The frozen first version remains runnable at its original measurement pin.
"""
from fractions import Fraction

import palladion as P

FPS = 30
FRAMES = 1439
X_C, Y_C, CONST_C, SOL_C, DIM_C, INK = "#FFC24B", "#4FC3F7", "#C792EA", "#7BE495", "#8A94A0", "#E8EDF3"
EQ_MD = 38

# (start frame, span in frames) for each row's badge/name, gloss and miniature.
ROWS = (
    ((81, 48), (190, 54), (273, 30)),
    ((341, 48), (419, 54), (479, 30)),
    ((527, 29), (567, 30), (597, 30)),
    ((627, 41), (677, 41), (720, 30)),
    ((756, 48), (856, 54), (932, 30)),
)


def seconds(frames):
    return Fraction(frames, FPS)


def build():
    scene = P.Scene(fps=FPS)
    title = P.Text("separation of variables, in five moves", font_size=34, color=INK, key="title")
    title.move_to([0, 3.25, 0])

    spec = [
        ("separate", "every y with dy, every x with dx",
         P.MathTex("y", r"\,dy", "=", "-x", r"\,dx", font_size=30, key="mini0")),
        ("integrate", "each side in its own variable, one + C",
         P.MathTex(r"\int", "y", r"\,dy", "=", r"\int", "-x", r"\,dx", "+", "C", font_size=30, key="mini1")),
        ("pin C down", "with the initial condition",
         P.MathTex("y(0)=2", r"\;\Rightarrow\;", "C=4", font_size=30, key="mini2")),
        ("solve for y", "taking the branch through that point",
         P.MathTex("y", "=", r"+\sqrt{4-x^2}", font_size=30, key="mini3")),
        ("state the domain", "the largest open interval that works",
         P.MathTex(r"(-2,\;2)", font_size=30, key="mini4")),
    ]
    rows = P.VGroup()
    for i, (name, blurb, mini) in enumerate(spec):
        badge = P.MathTex(str(i + 1), font_size=30, color=INK, key=f"badge{i}")
        ring = P.Circle(radius=0.26, color=DIM_C, stroke_width=2, key=f"ring{i}").move_to(badge)
        head = P.Text(name, font_size=26, color=INK, key=f"name{i}")
        sub = P.Text(blurb, font_size=20, color=DIM_C, key=f"gloss{i}")
        words = P.VGroup(head, sub).arrange(P.DOWN, buff=0.1, aligned_edge=P.LEFT)
        rows.add(P.VGroup(P.VGroup(ring, badge), words, mini))
    for row in rows:
        row[1].next_to(row[0], P.RIGHT, buff=0.45, aligned_edge=P.UP)
    rows.arrange(P.DOWN, buff=0.28, aligned_edge=P.LEFT)
    rows.move_to([-1.2, 0.3, 0])
    for row in rows:
        row[2].move_to([4.35, row[1].get_center()[1], 0])

    # role colours on the miniatures
    spec[0][2][0].set_color(Y_C)
    spec[0][2][1].set_color(Y_C)
    spec[0][2][3].set_color(X_C)
    spec[0][2][4].set_color(X_C)
    spec[1][2][1].set_color(Y_C)
    spec[1][2][2].set_color(Y_C)
    spec[1][2][5].set_color(X_C)
    spec[1][2][6].set_color(X_C)
    spec[1][2][8].set_color(CONST_C)
    spec[2][2][0].set_color(SOL_C)
    spec[2][2][2].set_color(CONST_C)
    spec[3][2].set_color(SOL_C)
    spec[4][2].set_color(SOL_C)

    ahead = P.VGroup(
        P.Text("next: the equation nature keeps writing", font_size=26, color=DIM_C, key="next"),
        P.MathTex(r"\frac{dy}{dt} = k\,y", font_size=EQ_MD, key="growth"),
    ).arrange(P.DOWN, buff=0.22).move_to([0, -3.06, 0])
    # paint_dydx(ahead[1][0], num=Y_C, den=INK): the glyphs d y | bar | d t
    ahead[1][0][0:2].set_color(Y_C)
    ahead[1][0][3:5].set_color(INK)

    events = [P.Wait(seconds(FRAMES)), P.Write(title, run_time=seconds(48)).at(seconds(9))]
    for row, ((start, intro), (gloss, writing), (mini, rise)) in zip(rows, ROWS, strict=True):
        events.extend([
            P.FadeIn(row[0], scale=.6, run_time=seconds(intro)).at(seconds(start)),
            P.Write(row[1][0], run_time=seconds(intro)).at(seconds(start)),
            P.Write(row[1][1], run_time=seconds(writing)).at(seconds(gloss)),
            P.FadeIn(row[2], shift=P.LEFT*.3, run_time=seconds(rise)).at(seconds(mini)),
        ])
    events.extend([
        P.Indicate(rows, color=INK, scale_factor=1.03, run_time=seconds(42)).at(seconds(994)),
        P.Parallel(rows.animate(run_time=seconds(78)).set_opacity(.45),
                   P.VGroup(*(row[0][0] for row in rows)).animate(run_time=seconds(78)).set_fill(opacity=.45),
                   P.Write(ahead, run_time=seconds(78))).at(seconds(1036)),
    ])
    scene.timeline = P.Parallel(*events)
    return scene


if __name__ == "__main__":
    P.run(build())
