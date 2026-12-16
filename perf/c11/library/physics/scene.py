"""AP Physics 2, S15: three listeners in one sound field. See source.json."""
from bisect import bisect_right
import math

import palladion
from palladion import (BLACK, DOWN, GREY_D, LEFT, PI, PURPLE_B, RED_C, UP, WHITE, Arc,
                       Circle, Dot, FadeIn, Line, Rectangle, Scene, Sequential, Text,
                       VGroup, Wait)
from palladion import expr as X

FPS, FRAMES = 30, 1110
SOURCE, LISTENER = RED_C, PURPLE_B
SOUND, PERIOD, R_MAX = 0.74, 0.8, 12.0
WALK_SPEED = 0.30
Y = -0.9
# Match the reference's text ink, not Pango's nominal size. At frame 1109
# the 28-point row labels span 53 px vertically, the 30-point rules 56–58.
# The bundled face also sets the rules (including arrows) relatively wide.
INK_SCALE = 1.12
# Beat.cue_time: 19 of 62 words precede "let a listener walk"; segment two
# starts at 19.8. Include the producer's 0.3 s preroll and the two cue offsets.
WALK_IN = 0.3 + 19 / 62 * 18.8 - 0.2
WALK_OUT = 0.3 + 19.8 + 0.3
# Half-open fade spans, as played in the scene movie. Between fades, wait.
FADES = ((0, 30), (76, 100), (422, 443), (549, 570), (600, 618),
         (792, 813), (834, 855), (875, 896))


def motion(walk_speed=WALK_SPEED):
    """Bake the redraws' state, not their paths. Columns: clock, travel, three ring strengths."""
    # The first dt of each play *and wait* is zero in CE. Running straight
    # through those boundaries shifts arrivals by up to 15 frames.
    repeats = [boundary for span in FADES for boundary in span if boundary]
    arrivals = ([], [], [])
    previous = [-1] * 3
    last = [-math.inf] * 3
    samples = []
    for frame in range(FRAMES):
        elapsed = (frame - bisect_right(repeats, frame)) / FPS
        t = 30.0 + elapsed
        walk = walk_speed * (min(max(elapsed, WALK_IN), WALK_OUT) - WALK_IN)
        # The source is fixed: the latest crest to reach a listener was
        # emitted at or before t - distance / speed. Rings join after FadeIn.
        if frame >= FADES[0][1]:
            for i, distance in enumerate((6.4 - walk, 1.95, 1.9 + walk)):
                crest = math.floor((t - distance / SOUND) / PERIOD)
                if crest > previous[i]:
                    last[i] = t
                    if elapsed >= WALK_IN:
                        arrivals[i].append(frame)
                previous[i] = crest
        samples.append((t, walk, *(math.exp(-(t - hit) / 0.25) for hit in last)))
    return samples, arrivals


def build(*, walk_speed=WALK_SPEED):
    scene = Scene(fps=FPS)
    samples, arrivals = motion(walk_speed)
    table = X.SampledTable(0, (FRAMES - 1) / FPS, samples)
    t = X.sampled(table, X.time(), 0)
    walk = X.sampled(table, X.time(), 1)
    # Each emission keeps its own identity, centre and unscaled stroke.
    first = math.ceil((samples[0][0] - R_MAX / SOUND) / PERIOD)
    for k in range(first, math.floor(samples[-1][0] / PERIOD) + 1):
        r = SOUND * (t - k * PERIOD)
        radius = X.minimum(R_MAX, X.maximum(0.03, r))
        wave = Circle(radius=radius, arc_center=(0, Y, 0), color=WHITE, stroke_width=2.5,
                      stroke_opacity=0.9 * (1 - radius / R_MAX)**0.6, key=f"crest{k}")
        wave.visible = X.logical_and(r > 0.03, r < R_MAX)
        scene.add(wave)

    source = Dot((0, Y, 0), radius=0.17, color=SOURCE, key="source")
    icons, names, tags = [], [], []
    rows = (("walking toward", "higher", 3.58, 6.4 - walk, Y),
            ("standing still", "true", 2.95, 0, 1.05),
            ("walking away", "lower", 2.32, -1.9 - walk, Y))
    for i, (label, pitch, row_y, x, y) in enumerate(rows):
        head = Circle(radius=0.32, fill_color=LISTENER, fill_opacity=1, stroke_width=0, key=f"head{i}")
        ear = Arc(radius=0.12, start_angle=PI / 2, angle=PI, color=WHITE, stroke_width=3,
                  key=f"ear{i}").move_to(LEFT * 0.03)
        icons.append(VGroup(head, ear).scale(1.2).shift((x, y, 0)))
        a = X.sampled(table, X.time(), 2 + i)
        ring = Circle(radius=0.5 + 0.25 * (1 - a), arc_center=(x, y, 0), color=LISTENER,
                      stroke_width=5, stroke_opacity=a, key=f"flash{i}").set_z_index(1)
        ring.visible = a > 0.03
        scene.add(ring)

        name = Text(label, font_size=28 * INK_SCALE, key=f"label{i}")
        names.append(name.move_to((-6.55, row_y, 0), aligned_edge=LEFT).set_z_index(2))
        tag = Text(pitch, font_size=28 * INK_SCALE, color=LISTENER, key=f"pitch{i}")
        tags.append(tag.move_to((5.6, row_y, 0)).set_z_index(3))
        for j in range(60):
            tx = -3.3 + 0.14 * j
            tick = Line((tx, row_y - 0.15, 0), (tx, row_y + 0.15, 0), color=LISTENER,
                        stroke_width=4, key=f"tick{i}-{j}").set_z_index(3)
            tick.visible = X.time() >= arrivals[i][j] / FPS if j < len(arrivals[i]) else False
            scene.add(tick)

    def plate(width, height, cy, key):
        return Rectangle(width=width, height=height, fill_color=BLACK, fill_opacity=1,
                         stroke_color=GREY_D, stroke_width=2, key=key).move_to((0, cy, 0)).set_z_index(2)

    tally = plate(13.6, 1.98, 2.95, "tally")
    card = plate(9.4, 1.95, -2.95, "card")
    words = ("distance shrinking  →  higher pitch", "distance growing  →  lower pitch",
             "distance not changing  →  no shift")
    rules = [Text(word, font_size=30 * INK_SCALE, key=f"rule{i}").stretch(0.92, 0).set_z_index(3)
             for i, word in enumerate(words)]
    VGroup(*rules).arrange(DOWN, buff=0.3).move_to(card)

    beats = [(source, *icons), (tally, *names), (tags[0], tags[1]), (tags[2],), (card,),
             *((line,) for line in rules)]
    items = []
    at = 0
    for (start, end), subjects in zip(FADES, beats, strict=True):
        if start > at:
            items.append(Wait((start - at) / FPS))
        shift = UP * 0.1 if subjects[0] in rules else None
        items.append(FadeIn(*subjects, shift=shift, run_time=(end - start) / FPS))
        at = end
    scene.timeline = Sequential(*items, Wait((FRAMES - at) / FPS))
    return scene


if __name__ == "__main__":
    palladion.run(build())
