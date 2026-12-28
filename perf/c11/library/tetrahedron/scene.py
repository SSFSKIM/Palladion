"""S04_Tetrahedron: let four confined electron domains move in three dimensions.

The same 872-frame 1080p30 cut and lobe-colour revision as ../scene.py
(see ../source.json). Charge relaxation and spin are independent: even
after the angle settles the viewer sees the tetrahedron turn into methane.
"""
from fractions import Fraction
from functools import reduce
from itertools import combinations

import numpy as np

import palladion as P
from palladion.expr import SampledTable, sampled, where

FPS = 30
DOMAIN = "#FFD84D"
ANGLE = "#58C4DD"
CENTRE = np.array([-1.3, -.3, 0])
SCALE = 1.55
FREE_TRAVEL = 244 + 10/11  # narration-timed, reaches equilibrium inside frame 587
# Departure and arrival poses. At each cut the movie repeats the last
# orientation for one frame, including during the two long unlabelled turns.
TURNS = ((343, 587), (588, 617), (618, 713), (714, 761),
         (762, 785), (786, 815), (816, 839))


def relax(points, target, tolerance, planar=False):
    """Equal charges on the unit sphere, projected onto the tangent plane each step."""
    p = points / np.linalg.norm(points, axis=1)[:, None]
    path = [p]
    i, j = np.triu_indices(4, 1)
    for _ in range(40000):
        delta = p[:, None] - p[None, :]
        distance = np.linalg.norm(delta, axis=2)
        np.fill_diagonal(distance, 1.)  # no self-force
        force = (delta / distance[:, :, None]**3).sum(axis=1)
        force -= np.sum(force * p, axis=1)[:, None] * p
        if planar:
            force[:, 1] = 0
        p = p + .01 * force
        p /= np.linalg.norm(p, axis=1)[:, None]
        path.append(p)
        closest = np.max(np.sum(p[i] * p[j], axis=1))
        if abs(np.degrees(np.arccos(closest)) - target) < tolerance:
            return np.array(path)
    raise RuntimeError("charge relaxation did not converge")


def trajectories():
    a = np.radians([60, 80, 100, 120])
    flat = relax(np.column_stack((np.cos(a), np.zeros(4), np.sin(a))), 90, .05, planar=True)
    lifted = flat[-1].copy()
    lifted[:, 1] = [.12, -.12, .12, -.12]
    return flat, relax(lifted, 109.47, .01)


def yaw(tick):
    """Integrate the spin rate in active thirtieths, not movie time."""
    up, *coast, stop = [end - start for start, end in TURNS]
    k = np.minimum(tick, up)
    # Linear acceleration: rate at step i is .35 * i / FREE_TRAVEL.
    ramp = k * (k+1) / (2 * FREE_TRAVEL)
    cruise = np.clip(tick - up, 0, sum(coast))
    # The last turn slows smoothly over .8 s. Integrate just this easing
    # curve, holding its endpoints outside the 23 moving steps.
    rates = [1 - P.smooth(i / (stop+1)) for i in range(1, stop+1)]
    brake = SampledTable(0, stop, np.cumsum([0., *rates]), corners=True)
    return .35 / FPS * (ramp + cruise + sampled(brake, tick - up - sum(coast)))


def smallest_angle(directions):
    unit = [np.asarray(P.normalize(d)) for d in directions]
    closest = reduce(np.maximum, (np.dot(a, b) for a, b in combinations(unit, 2)))
    return np.arccos(np.clip(closest, -1., 1.)) * (180 / np.pi)


def camera(directions, spin, pitch):
    """Rotate about the model's vertical axis, then tilt into the camera."""
    c, s = np.cos(spin), np.sin(spin)
    turn = np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])
    c, s = np.cos(pitch), np.sin(pitch)
    tilt = np.array([[1, 0, 0], [0, c, -s], [0, s, c]])
    return directions @ (tilt @ turn).T


def scale(z):
    return SCALE * 14 / (14 - z)


def project(p):
    return CENTRE + np.array([p[0], p[1], 0]) * scale(p[2])


def atom(key, color, position, radius, opacity, depth):
    body = P.Circle(radius=radius, key=key).move_to(position)
    body.set_fill(color, opacity).set_stroke(P.GREY_B, 1.2, opacity=opacity)
    glint = P.Circle(radius=.33 * radius).move_to(position + np.array([-.36, .38, 0]) * radius)
    glint.set_fill(P.WHITE, .3 * opacity).set_stroke(width=0)
    return P.VGroup(body, glint).set_z_index(-10 + depth + .002)


def molecule(directions, hydrogen, opacity):
    # A painter's model: bonds and lobes sort by their midpoints, atoms
    # by centre, with a small bias to paint on top of a coplanar lobe.
    # The whole depth range stays behind the separate blue angle arcs.
    h = opacity * where(hydrogen > .01, hydrogen, 0.)
    x = opacity * where(1 - hydrogen > .01, 1 - hydrogen, 0.)
    alpha = .4 * (1 - hydrogen)
    alpha = opacity * where(alpha > .005, alpha, 0.)
    centre_r = .27 * SCALE
    bonds, lobes = P.VGroup(), P.VGroup()
    atoms = P.VGroup(atom("centre", "#8A8A8A", CENTRE, centre_r, x, 0.),
                     atom("carbon", "#4A4A4A", CENTRE, centre_r, h, 0.))
    for i, d in enumerate(directions):
        tip = 1.1 * d
        pos = project(tip)
        r = .17 * scale(tip[2])
        atoms.add(atom(f"hydrogen-{i}", "#F2F2F2", pos, r, h, tip[2]))
        axis = np.asarray(P.normalize(pos - CENTRE))
        z = tip[2] / 2
        bond = P.Line(CENTRE + axis * (.55 * centre_r), pos - axis * (.55 * r),
                      color="#9A9A9A", stroke_width=7 * scale(z), stroke_opacity=h)
        bonds.add(bond.set_z_index(-10 + z))

        end = np.asarray(P.normalize(d)) * 1.25
        z = end[2] / 2
        delta = project(end) - CENTRE
        width = .28 * scale(z)
        half = np.maximum(np.linalg.norm(delta) / 2, .9 * width)
        theta = np.arctan2(delta[1], delta[0])
        c, s = np.cos(theta), np.sin(theta)
        lobe = P.Ellipse(width=2*half, height=2*width, key=f"lobe-{i}")
        lobe.apply_matrix([[c, -s], [s, c]]).move_to(CENTRE + delta/2)
        lobe.set_fill(DOMAIN, alpha).set_stroke(DOMAIN, .8, opacity=2.2 * alpha)
        lobes.add(lobe.set_z_index(-10 + z))
    return P.VGroup(bonds, lobes, atoms)


def arcs(directions, opacity):
    # In camera space each great circle is spanned by u and the unit
    # tangent toward v. Project its 40 points individually, not as an
    # arc between already projected endpoints.
    group = P.VGroup()
    unit = [np.asarray(P.normalize(d)) for d in directions]
    for u, v in zip(unit, unit[1:] + unit[:1], strict=True):
        cosine = np.clip(np.dot(u, v), -1., 1.)
        tangent = np.asarray(P.normalize(v - u * cosine))
        angle = np.arccos(cosine)
        points = []
        for i in range(40):
            t = angle * (i / 39)
            points.append(project((u * np.cos(t) + tangent * np.sin(t)) * .55))
        line = P.VMobject(expression_points=True, stroke_color=ANGLE, stroke_width=3,
                           stroke_opacity=opacity)
        group.add(line.set_points_smoothly(points))
    return group


def fade(tracker):
    k = tracker.value
    return where(k <= .002, 0., where(k < .998, k, 1.))


def build():
    scene = P.Scene(fps=FPS)
    flat, free = trajectories()
    # The two adjacent rows at the join are distinct poses. Jump from
    # the held square to the lifted seed before starting the free motion.
    path = np.concatenate((flat, free))
    table = SampledTable(0, len(path)-1, path.reshape(len(path), 12), corners=True)  # the movie goes straight from pose to pose
    row, tick = P.ValueTracker(), P.ValueTracker(key="turn")
    pitch, hydrogen = P.ValueTracker(np.pi/2), P.ValueTracker()
    domains, guides, readout = P.ValueTracker(), P.ValueTracker(), P.ValueTracker()
    directions = np.array([sampled(table, row.value, i) for i in range(12)]).reshape(4, 3)
    view = camera(directions, yaw(tick.value), pitch.value)
    model = molecule(view, hydrogen.value, fade(domains))
    angles = arcs(view, fade(guides))

    title = P.Tex("smallest angle", font_size=34, color=P.GREY_B).move_to([4.3, .9, 0])
    held = P.Tex("held flat", font_size=30, color=P.GREY_B).next_to(title, P.UP, buff=.9)
    released = P.Tex("free in 3-D", font_size=30, color=P.GREY_B).move_to(held)
    number = P.DecimalNumber(smallest_angle(directions), num_decimal_places=1, unit=r"^\circ",
                             font_size=64, color=ANGLE, fill_opacity=fade(readout),
                             value_range=(0, 110))
    number.value_tracker.node.key = "angle"
    # Re-centre on the title even as the hundreds digit appears and
    # follow its lower edge through the indication.
    number.next_to(title.live, P.DOWN, buff=.3)
    caption = P.MathTex(r"\mathrm{CH_4}", font_size=48).move_to([CENTRE[0], -3., 0])
    scene.add(model, angles, number)

    score, rotation = P.Sequential(), P.Sequential()
    scene.timeline = P.Parallel(score, rotation)

    def play(start, end, key, *actions):
        clip = P.AnimationGroup(*actions, key=key, run_time=Fraction(end-start, FPS))
        score.add(clip.at(Fraction(start, FPS)))

    play(0, 30, "domains", domains.animate.set_value(1.))
    play(30, 54, "measure", guides.animate.set_value(1.), readout.animate.set_value(1.),
         P.FadeIn(title), P.FadeIn(held))
    play(54, 219, "square", row.animate(rate_func=P.linear).set_value(len(flat)-1))
    play(256, 322, "tilt", pitch.animate.set_value(.32), guides.animate.set_value(0.))
    play(322, 322, "release", row.animate.set_value(len(flat)))
    play(325, 343, "retitle", P.FadeTransform(held, released))
    travel = P.squish_rate_func(P.linear, 0, FREE_TRAVEL / 245)
    play(343, 588, "relax", row.animate(rate_func=travel).set_value(len(path)-1))
    play(588, 618, "indicate", P.Indicate(title, color=ANGLE))
    play(714, 762, "methane", hydrogen.animate.set_value(1.))
    play(762, 786, "formula", P.Write(caption))
    play(840, 861, "clear", domains.animate.set_value(0.), readout.animate.set_value(0.),
         P.FadeOut(caption), P.FadeOut(title), P.FadeOut(released))
    score.add(P.Hold(key="handoff").until(Fraction(872, FPS)))

    for start, end in TURNS:
        turn = tick.animate(run_time=Fraction(end-start, FPS), rate_func=P.linear)
        rotation.add(turn.increment_value(end-start).at(Fraction(start, FPS)))
    return scene


if __name__ == "__main__":
    P.run(build())
