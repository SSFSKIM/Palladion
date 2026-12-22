"""A long hold with reuse: 26 s, most of them one of two still pictures, the first shown again
after the second. A render draws each distinct frame once and every other frame is its file."""

import palladion as P

scene = P.Scene(fps=30)
title = P.Text("Nothing moves for a while", font_size=44, key="title").shift((0, 1.2, 0))
sentence = P.MathTex(r"e^{i\pi} + 1 = 0", font_size=72, key="formula").next_to(title, P.DOWN, buff=0.8)
scene.timeline = P.Sequential(
    P.FadeIn(title, run_time=0.5), P.Wait(10),
    P.FadeIn(sentence, run_time=0.5), P.Wait(8),
    P.FadeOut(sentence, run_time=0.5), P.Wait(6.5),
)

if __name__ == "__main__":
    P.run(scene)
