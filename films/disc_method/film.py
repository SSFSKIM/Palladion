"""What a Curve Can Hold: volumes of revolution by discs.

One pot goes through the film. Its inside is r = f(x), x the height over the floor in cm (`look.square`), and all numbers that are
shown are worked out from it here.
"""
from look import *

BLUE, ROSE = "#6fc3ff", "#ffa9bb"                     # the plates' colours, as writing
NEAR = dict(look_at=(6.6, 0, 5.4), distance=64, azimuth=-90*D, elevation=20*D, fov=17*D)
DARK, DRY = .16, .3                                    # of the room's light, and of the clay's wetness, once the mathematics begins
DUSK = .1                                              # of the room's light behind the bench
PLATES = (12, 24, 48, 96, 192)
VOLUME = 320*math.pi

def tex(*parts, size=44, **colors):
    """An equation whose parts named in `colors` by number, c2=GOLD, have that colour."""
    m = P.MathTex(*parts, font_size=size, color=CREAM)
    for name, color in colors.items():
        m[int(name[1:])].set_color(color)
    return m

def in_band(m, line, eq=None, x=0., lines=LINES):
    """The writing m on one of the band's lines, in the middle, or with its part `eq` standing at x."""
    m.move_to((0, lines[line], 0))
    if eq is not None:
        m.shift((x - m[eq].get_center()[0])*P.RIGHT)
    return m

RAISE = (0, LINES[0] - LINES[1], 0)                    # from the lower line to the upper

def column(area, *rows, gap=.4, align=P.LEFT):
    """The rows one under the other in the area, each as large as it was made."""
    y = area.y1
    for row in rows:
        row.move_to(((area.x0 + row.width/2) if align is P.LEFT else (area.x0 + area.x1)/2, y - row.height/2, 0))
        y -= row.height + gap
    return rows

def outer(z):
    """The wall's outside."""
    k = (fn(min(z + .01, 12)) - fn(max(z - .01, 0)))/(min(z + .01, 12) - max(z - .01, 0))
    return fn(z) + THICK*math.hypot(1, k)

def pot_curve(radius=f, thickness=.08, out=0., **kw):
    """`out`: how far on the cut face it lies, where a body that fills the pot would hide it."""
    return P.Curve3D(lambda t: (-radius(t) - out, -.05 - out/2, t), t_range=(0, 12), color=GOLD, thickness=thickness, casts_shadows=False, **kw)

# the clips' first and last pictures: the potter's hands on the drawn pot, and the film's own frames beside them
HANDS = "sha256:a5b6f5f89df298891efe4905322f8cadfaf6db2c934b10f61268c07db44d152a"
AFTER = "sha256:2538e8c89ff311862e93c93827e223ae547315609ebb7049d7444242d5e97dfe"
BEFORE = "sha256:1fc0b782a048a10e31cb4514988fc6786c0f9de9ddec838b38214dacc3606e9c"
CLIP = dict(aspect=[16, 9], resolution="1080p", tier="final", attempt_cap={"draft": 4, "final": 2})
HANDS_LEAVE = (
    "A locked-off medium close-up in a dim pottery workshop, natural window light from the left. In the middle a wet, reddish-brown clay pot "
    "with a round belly, a slightly narrower neck and a plain thin rim turns steadily on a potter's wheel, anticlockwise seen from above. Two "
    "bare hands of one adult potter, wet with thin clay, sleeves rolled above the wrist, come in from the left and right edges of the frame, and "
    "the pads of their fingers rest lightly on the two sides of the belly. For the first five seconds the hands stay completely still while the "
    "clay slides round under the fingertips. Then both hands together open and draw slowly outward, level, and leave the frame at the left and at "
    "the right. The pot is untouched: its shape, size and place do not change at all, it goes on turning at the same speed. Soft wet highlights "
    "stay where they are while the surface moves through them. One continuous shot. The camera does not move. No face, no tools, no text.")
HANDS_RETURN = (
    "A locked-off medium close-up in a dim pottery workshop, natural window light from the left. A wet, reddish-brown clay pot turns alone and "
    "steadily on a potter's wheel for two seconds. Then two bare hands of one adult potter, wet with thin clay, sleeves rolled above the wrist, "
    "come in slowly and level from the left and right edges of the frame and lay the pads of their fingers on the two sides of the pot's belly. "
    "From then on they are completely still, and the clay slides round under them. The pot's shape, size and place do not change. One continuous "
    "shot. The camera does not move. No face, no tools, no text.")
# The wheel, in radians and seconds. The bought clip leaves it at the angle JOIN (its last picture was made there: never change it), going at
# LEAVES (measured, tests/spin.py); then the foot is off the pedal, and it runs down in DOWN seconds. The second clip
# begins with the wheel at rest, at the angle 0, and starts it: so before it the foot comes off once more, STOPS seconds earlier.
JOIN, LEAVES, DOWN, STOPS = -216*D, 110*D, 8., 3.6
RESTS = JOIN + LEAVES*DOWN/2                           # where it comes to rest
def run_down(t):
    """The wheel's angle t seconds after the first clip."""
    t = X.clip(t, 0, DOWN)
    return JOIN + LEAVES*(t - t*t/(2*DOWN))

def run_out(t):
    """Its angle t seconds after the second clip's start, t below 0: at rest there, at the angle 0."""
    t = X.minimum(t, 0)
    return X.where(t < -STOPS, LEAVES*(t + STOPS/2), -LEAVES*t*t/(2*STOPS))

def noise(s, name, at=0):
    s.add_sound(f"sounds/fx/{name}.wav", at=at)               # recordings, cut and set in level by tools/sound.py

# ---------------------------------------------------------------- 1: a pot is one curve, turned
def hands():
    s = P.Scene(fps=60, background=GROUND, look="vivid")
    view = s.camera
    view.set(bloom=.6, **SHOT)
    more, open_, day, wet, stands = P.ValueTracker(0), P.ValueTracker(P.TAU), P.ValueTracker(1), P.ValueTracker(1), P.ValueTracker(1)
    clip = s.video("wheel/hands-leave", HANDS_LEAVE, duration_s=8,
                   first=HANDS, last=AFTER, **CLIP)
    way = run_down(X.time(since=clip) - 8) + more.value
    s.add(shell(open_.value, way, wet=wet.value), wheel(way, light=.25 + .7*day.value, stands=stands.value),
          table(day.value), room(day.value), *daylight())
    title = P.Text("What a Curve Can Hold", font_size=60, color=CREAM, shadow=P.Shadow(color="#000000", opacity=.8, blur=.25, offset=(0, -.04)))
    title.move_to((-6.5 + title.width/2, -3.2, 0))
    v = s.narrate("hands", "Look at the hands. They hardly move. It is the clay that moves: every turn of the wheel brings the whole wall past them.", **VOICE)
    s.play(clip, v.at(clip.start + 2.2), P.Succession(P.Wait(.6), P.FadeIn(title, run_time=.8), P.Wait(3.4), P.FadeOut(title, run_time=.8)))
    s.wait(1.1)

    # a point on the lip: there one looks into the pot, and sees the distance to the axis
    R, z0 = 4.2, TOP + .02
    turned = lambda a, r=R, up=0.: (r*X.cos(a), r*X.sin(a), z0 + up)
    on = way - RESTS - 20*D                                # it comes to rest in front, on the right
    dot = P.Sphere(radius=.32, color=GOLD, glow=P.Glow(white=.5, size=.6, strength=.7), casts_shadows=False).move_to(turned(on))
    round_ = P.Curve3D(lambda t: turned(t), t_range=(-150*D, 210*D), color=GOLD, thickness=.055, casts_shadows=False)
    axis = rod((0, 0, -FLOOR), (0, 0, 15.4), CREAM, .05)
    arm = P.Line3D((0, 0, z0), turned(on), thickness=.08, color=GOLD, casts_shadows=False)
    w = s.narrate("curve", "A point on that wall keeps its height, and it keeps its distance from the middle line, the axis. So take the whole pot away, "
                  "but for one curve.", **VOICE)
    s.play(w, day.animate(run_time=3).set_value(DARK).at(w.cue("a point")), wet.animate(run_time=4).set_value(DRY).at(w.cue("a point")),
           P.FadeIn(dot, run_time=.4).at(w.cue("a point")), P.Create(round_, run_time=1.8).at(w.cue("keeps its height")),
           P.FadeIn(axis, arm, run_time=.6).at(w.cue("distance")),
           P.FadeOut(dot, round_, arm, run_time=.5).at(w.cue("take") - .2),
           stands.animate(run_time=2.4).set_value(0).at(w.cue("take") + .2),
           open_.animate(run_time=2.6).set_value(0).at(w.cue("take") + .2))
    first = pot_curve()
    lead = pot_curve().rotate(-open_.value, about_point=P.ORIGIN)
    s.play(P.FadeIn(first, run_time=.8))
    s.add(lead)
    s.wait(.6)
    u = s.narrate("back", "Turn that curve once about the axis, and the pot is back.", **VOICE)
    s.play(u, open_.animate(run_time=3.2).set_value(P.TAU).at(u.cue("turn") + .3), stands.animate(run_time=2.4).set_value(1).at(u.cue("turn") + .8))
    s.play(P.FadeOut(first, lead, axis, run_time=.4))
    s.wait(.3)
    q = s.narrate("ask", "And now a plain question. How much does it hold?", **VOICE)
    e = s.narrate("width", "A box would be easy: multiply. But which width should we take here? This pot has another one at every height.", **VOICE)
    b_ = [(x, y, z) for z in (-FLOOR + .05, 12.1) for x, y in ((-6.9, -6.9), (6.9, -6.9), (6.9, 6.9), (-6.9, 6.9))]
    box = [rod(b_[i], b_[j], CREAM, .05) for i, j in [(k, (k + 1) % 4) for k in range(4)] + [(4 + k, 4 + (k + 1) % 4) for k in range(4)] + [(k, k + 4) for k in range(4)]]
    # the pot opens, and one line as wide as its inside goes up and down in it, with its number
    high, lit = P.ValueTracker(1.2), P.ValueTracker(0)
    r = f(high.value)
    width = P.Line3D((-r*lit.value - .001, -.06, high.value), (r*lit.value + .001, -.06, high.value), thickness=.13*lit.value + 1e-4, color=GOLD, casts_shadows=False)
    number = P.Readout(P.DecimalNumber(2*r, num_decimal_places=1, value_range=(7, 13), font_size=76, color=GOLD), P.MathTex(r"\text{ cm}", font_size=66, color=GOLD))
    number.move_to((4.9, view.project((0, 0, high.value))[1], 0))
    which = e.cue("but which")
    s.play(q, e.at(q.end + 1.1), more.animate(run_time=(3, 40), rate_func=P.smooth).set_value(STILL + P.TAU - RESTS).until(which),
           P.FadeIn(*box, run_time=.6).at(e.cue("a box")), P.FadeOut(*box, run_time=.4).at(which - .3),
           open_.animate(run_time=1.6).set_value(P.PI).at(which),
           P.Add(width).at(which + 1.2), lit.animate(run_time=.6).set_value(1).at(which + 1.2), P.FadeIn(number, run_time=.4).at(which + 1.5),
           high.animate(run_time=(2.5, 9), rate_func=P.smooth).set_value(11.).at(which + 1.9).until(e.end + .9),
           lit.animate(run_time=.4).set_value(0).at(e.end + 1.2), P.FadeOut(number, run_time=.4).at(e.end + 1.2))
    s.remove(width)
    return s

# ---------------------------------------------------------------- 2: a slice is a disc
def slice_():
    s = P.Scene(fps=60, background=GROUND, look="vivid")
    view = s.camera
    view.set(bloom=.6, **SHOT)
    day = P.ValueTracker(DARK)
    gone_ = P.ValueTracker(0)                              # 0 on the wheel, 1 on the bench beside it, where the pot lies on its side
    lay = P.ValueTracker(0)
    lie = lambda thing: laid(thing, lay.value, 3*X.sin(P.PI*lay.value))
    far = -72*gone_.value                                  # the pot stays before the camera, and the workshop passes
    s.add(lie(shell(P.PI, wet=DRY, lay=lay.value, dusk=gone_.value)),
          P.Group(wheel(STILL, light=.36*(1 - gone_.value)), table(day.value*(1 - gone_.value))).shift((far, 0, 0)), room(day.value, ceiling=gone_.value).shift((far/3, 0, 0)),
          bench(light=gone_.value, along=72 + far), *daylight(on=1 - gone_.value, low=0), *evening(on=gone_.value, low=0), fill(.36, "#ffe4cc"))
    Z, r6, r7 = 6., fn(6), fn(7)
    h, gone, swept, small = P.ValueTracker(.05), P.ValueTracker(0), P.ValueTracker(0), P.ValueTracker(0)

    # two level cuts come together until they are one
    apart = P.ValueTracker(2.6)
    cuts_ = []
    for k in (-1, 1):
        z = Z + .03 + k*apart.value
        cuts_ += [P.Curve3D(lambda t, z=z: ((f(z) - .05)*X.cos(t), (f(z) - .05)*X.sin(t), z), t_range=(0, P.PI), color=CREAM, thickness=.05, casts_shadows=False),
                  P.Line3D((-f(z), -.05, z), (f(z), -.05, z), thickness=.05, color=CREAM, casts_shadows=False)]
    a = s.narrate("thin-slice", "So don't measure the pot. Measure a slice of it, so thin that the width hardly has time to change.", **VOICE)
    s.play(a, view.animate(run_time=(3, 7)).set(**NEAR).at(a.start + .2).until(a.cue("so thin") + .4), P.FadeIn(*cuts_, run_time=.5).at(a.cue("measure a slice")),
           apart.animate(run_time=(1, 5)).set_value(.03).at(a.cue("measure a slice") + .7).until(a.end))
    s.wait(.3)

    spot = lambda r, w, z=Z: (r*X.cos(P.PI + w), r*X.sin(P.PI + w), z)
    dot = P.Sphere(radius=.22, color=GOLD, glow=P.Glow(white=.5, size=.5, strength=.6), casts_shadows=False).move_to(spot(r6, gone.value*P.TAU))
    trail = P.Curve3D(lambda t: spot(r6, t*gone.value*P.TAU), t_range=(0, 1), color=GOLD, thickness=.06, casts_shadows=False, samples=96)
    arm = P.Line3D((0, 0, Z + h.value + .06), spot(r6, swept.value*P.TAU, Z + h.value + .06), thickness=.09, color=GOLD, casts_shadows=False)
    axis = rod((0, 0, -.8), (0, 0, 15), CREAM, .035)
    there = P.ValueTracker(1)                              # the plate is out of the picture while its rim is shown in another colour
    # later its front half is swept away like the pot's: then one sees its lower edge, where the radius of 5.66 is
    cut = P.ValueTracker(0)
    plate = lie(ring(0, r6*there.value, Z, Z + h.value, tone="blue", stripe=0., start=P.PI*(1 + cut.value), turn=X.maximum(swept.value, 1e-4)*(1 - .5*cut.value), sides=720, lean=lay.value*P.PI/2))
    def front(radius, w):
        """The cut face of a plate from its axis outward at the angle w, from the lower edge up."""
        return lie(P.ParametricSurface(lambda u, v: (radius*u*X.cos(w), radius*u*X.sin(w) - .02, Z + h.value*v), u_range=(0, 1), v_range=(0, 1), resolution=(2, 2), color="#1f74c4", roughness=.45, lines=False,
                                       casts_shadows=False))
    face = P.Group(*(front(r6*there.value*X.where(cut.value > .002, 1., 0.) + 1e-4, w) for w in (P.PI*1., P.PI*(1 + cut.value))))
    b = s.narrate("disc", "What shape is it? One point of the wall, going round, stays at one distance from the axis. That draws a circle. And all that lies "
                  "between that point and the axis goes round with it, and fills the circle in. The slice is a disc.", **VOICE)
    s.add(trail)
    s.play(b, P.FadeIn(dot, run_time=.4).at(b.cue("one point")), P.FadeOut(*cuts_, run_time=.8).at(b.cue("one point") + .5), P.FadeIn(axis, run_time=.5).at(b.cue("the axis", 1)),
           gone.animate(run_time=(2, 9), rate_func=P.smooth).set_value(1).at(b.cue("going round")).until(b.cue("circle", 1)),
           P.Add(arm, plate).at(b.cue("all that lies")),
           swept.animate(run_time=(2, 9), rate_func=P.smooth).set_value(1).at(b.cue("all that lies") + .3).until(b.cue("fills") + .8),
           P.FadeOut(dot, run_time=.4).at(b.cue("the slice is")))
    room_ = P.Area(.8, -3.2, 6.5, 3.1)
    area = tex(r"\text{area}", "=", r"\pi", "r^2", size=51, c3=GOLD)
    vol = tex(r"\text{volume}", "=", r"\pi", "r^2", r"\cdot", r"\text{thickness}", size=51, c3=GOLD, c5=MINT)
    num = tex("=", r"\pi", r"\cdot 32", r"\cdot 1", size=51, c2=GOLD, c3=MINT)
    res = tex(r"\approx", rf"{32*math.pi:.1f}", r"\text{ cm}^3", size=51)
    column(room_, area, vol, num, res, gap=.5)
    for m in (num, res):
        m.shift((vol[1].get_center()[0] - m[0].get_center()[0])*P.RIGHT)
    r_ = view.label(P.MathTex("r", font_size=68, color=GOLD), at=(-r6/2, 0, Z + 1.1), side=P.UP)
    r_is = view.label(P.MathTex("5.66", font_size=60, color=GOLD), at=(-r6/2 + .3, 0, Z - .25), side=P.DOWN)
    low_arm = P.Line3D((0, -.1, Z + .02), (-r6, -.1, Z + .02), thickness=.1, color=GOLD, casts_shadows=False)
    thick = bracket((r6 + 1.4, -.1, Z), (r6 + 1.4, -.1, Z + 1), ends=.3)
    one = view.label(P.MathTex(r"1\text{ cm}", font_size=56, color=MINT), at=(r6 + 1.8, 0, Z + .5), side=P.RIGHT)
    tall = bracket((-4.7, -.1, 0), (-4.7, -.1, Z - .05), CREAM, ends=.4)
    six = view.label(P.MathTex(r"6\text{ cm}", font_size=60, color=CREAM), at=(-4.4, 0, 2.6), side=P.RIGHT)
    c = s.narrate("area", "Its area is pi r squared. Give it a thickness, and you have a volume: pi r squared, times the thickness. Six centimetres up, this pot's "
                  "radius is five point six six. Squared, that is thirty-two. One centimetre thick, that slice is about a hundred cubic centimetres.", **VOICE)
    s.wait(.5)
    s.add(face)
    s.play(c, cut.animate(run_time=1.3).set_value(1).at(c.cue("six centimetres") - .5), P.FadeOut(arm, r_, trail, run_time=.4).at(c.cue("six centimetres") - .6),
           P.FadeIn(low_arm, run_time=.4).at(c.cue("this pot's")), P.FadeIn(r_, run_time=.5).at(c.cue("area")), P.FadeIn(area, run_time=.6).at(c.cue("pi r squared", 1)),
           h.animate(run_time=1.6).set_value(1).at(c.cue("give it")), P.FadeIn(*thick, one, run_time=.5).at(c.cue("give it") + 1.),
           P.FadeIn(vol, run_time=.6).at(c.cue("pi r squared", 2)), P.FadeIn(*tall, six, run_time=.5).at(c.cue("six centimetres")),
           P.FadeIn(r_is, run_time=.4).at(c.cue("five point")),
           P.FadeIn(num[:3], run_time=.5).at(c.cue("thirty-two")),
           P.FadeIn(num[3], run_time=.5).at(c.cue("one centimetre thick")), P.FadeIn(res, run_time=.5).at(c.cue("about a hundred")))
    s.wait(.5)
    s.play(P.FadeOut(area, vol, num, res, r_is, low_arm, *thick, one, axis, *tall, six), run_time=.5)

    # the wall leans, the plate's edge doesn't: close up
    a7 = lay.value*P.PI/2
    inner = P.Group(lie(ring(0, r7, Z, Z + 1, tone="blue", stripe=0., sides=960, lean=a7, turn=.5)), front(r7, P.PI*1.), front(r7, 0.))
    # what is too much, cut by the same plane as the wall, so that one sees it on the cut
    over = [lie(ring(r7, r6, Z, Z + 1, tone="rose", stripe=0., sides=960, lean=a7, turn=.5)),
            lie(P.ParametricSurface(lambda u, v: (-r7 - (r6 - r7)*u, -.03, Z + v), u_range=(0, 1), v_range=(0, 1), resolution=(2, 2), color="#f0849c", roughness=.5, lines=False,
                                    casts_shadows=False))]
    curve = lie(pot_curve())
    s.add(curve)
    CLOSE = dict(look_at=(-4.1, 0, 6.5), distance=64, azimuth=-90*D, elevation=5*D, fov=3.6*D)
    spots = {z: P.Sphere(radius=.07, color=c, glow=P.Glow(white=.4, size=.5, strength=.5), casts_shadows=False).move_to((-fn(z), -.2, z)) for z, c in ((Z, ROSE), (Z + 1, BLUE))}
    def made(which, r, color):
        return P.VGroup(tex(rf"\text{{disc with the radius from {which}:}}", size=49, c0=color), tex(rf"{math.pi*r*r:.1f}\text{{ cm}}^3", size=62, c0=color)).arrange(P.DOWN, buff=.22, aligned_edge=P.LEFT)
    big, little = made("below", r6, ROSE), made("above", r7, BLUE)
    big.move_to((-1.7, seen(CLOSE, (-fn(Z), 0, Z))[1] - 2.0, 0), aligned_edge=P.LEFT)
    little.move_to((-1., seen(CLOSE, (-r7, 0, Z + 1))[1] + 1.5, 0), aligned_edge=P.LEFT)
    d = s.narrate("lean", "About: the wall leans, and the edge of a disc is straight. Take the radius from below, and the disc is a little too large. From above, "
                  "a little too small. We owe something here.", **VOICE)
    s.play(d, view.animate(run_time=2.2).set(**CLOSE).at(d.cue("about")),
           P.FadeIn(spots[Z], big, run_time=.5).at(d.cue("from below")),
           P.Add(inner, *over).at(d.cue("from above")), there.animate(run_time=0).set_value(0).at(d.cue("from above")),
           P.FadeIn(spots[Z + 1], little, run_time=.5).at(d.cue("from above") + .2))
    s.wait(1)
    s.play(P.FadeOut(big, little, *spots.values()), run_time=.4)
    s.remove(inner, *over)
    there.set_value(1)

    # the pot goes over to the bench and lies down: its wall is a graph
    e = s.narrate("lay", "Now lay the pot down on its side.", **VOICE)
    down = lay.animate(run_time=2.8).set_value(1).at(e.cue("now") + 1.1)
    noise(s, "slice_lay", down.end - .35)
    s.play(e, view.animate(run_time=3.6).set(**SQUARE).at(e.cue("now")),
           gone_.animate(run_time=3.4).set_value(1).at(e.cue("now") + .5), day.animate(run_time=3).set_value(DUSK).at(e.cue("now") + .5),
           down)
    at = lambda x, r: seen(SQUARE, on_bench(x, r))
    x_axis = P.Arrow(at(-1.4, 0), at(15.4, 0), buff=0, color=CREAM, stroke_width=5, max_tip_length_to_length_ratio=.035)
    ticks = [P.VGroup(P.Line(at(x, .2), at(x, -.2), color=CREAM, stroke_width=5),
                      *([P.MathTex(str(x), font_size=44, color=CREAM).move_to(at(x, -.95))] if x != 6 else [])) for x in (0, 3, 6, 9, 12)]
    six_, any_ = (P.MathTex(t, font_size=n, color=CREAM).move_to(at(6, y)) for t, n, y in (("6", 44, -.95), ("x", 54, -1.)))
    x_name = P.MathTex(r"x\text{ (cm)}", font_size=48, color=CREAM).move_to(at(16.2, -1.1))
    f_name = P.MathTex("y=f(x)", font_size=60, color=GOLD).move_to(at(14.6, 6.3))
    up = P.Line(at(6, 0), at(6, r6), color=GOLD, stroke_width=9)
    up_name = P.MathTex("f(x)", font_size=54, color=GOLD).next_to(up, P.LEFT, buff=.14)
    step = P.VGroup(P.Line(at(6, 7.), at(7, 7.), color=MINT, stroke_width=8),
                    *(P.Line(at(x, 6.7), at(x, 7.3), color=MINT, stroke_width=6) for x in (6, 7)))
    step_name = P.MathTex("dx", font_size=54, color=MINT).next_to(step, P.RIGHT, buff=.16)
    form = in_band(tex(r"\text{one slice}", "=", r"\pi\,", "f(x)^2", r"\,dx", size=76, c3=GOLD, c4=MINT), 0)
    g = s.narrate("graph", "Its axis is an x-axis now. The wall is a graph, and its height over the axis is the radius. A slice at x has the volume "
                  "pi, times f of x, squared, times d x: a small step along the axis.", **VOICE)
    s.wait(.6)
    s.play(g, P.GrowArrow(x_axis, run_time=1).at(g.cue("axis", 1)), P.FadeIn(*ticks, six_, x_name, run_time=.6).at(g.cue("x-axis")),
           P.FadeOut(six_, run_time=.3).at(g.cue("a slice at") - .1), P.FadeIn(any_, run_time=.4).at(g.cue("a slice at") + .2),
           P.FadeIn(f_name, run_time=.6).at(g.cue("graph")), P.FadeIn(up, up_name, run_time=.6).at(g.cue("height")),
           P.FadeIn(form[:2], run_time=.5).at(g.cue("a slice at")), P.FadeIn(form[2], run_time=.4).at(g.cue("pi")),
           P.FadeIn(form[3], run_time=.4).at(g.cue("f of x")), P.FadeIn(form[4], step, step_name, run_time=.5).at(g.cue("times d x")))
    s.wait(1.4)
    s.play(P.FadeOut(x_axis, *ticks, any_, x_name, f_name, up, up_name, step, step_name, form), run_time=.6)
    s.play(view.animate(run_time=1.6).set(**BAND), there.animate(run_time=1).set_value(0))
    return s

# ---------------------------------------------------------------- 3: caught between two stacks
def radii(n):
    """In each of n slices the smallest and the largest radius of the pot."""
    d = TOP/n
    return [least(k*d, (k + 1)*d) for k in range(n)], [most(k*d, (k + 1)*d) for k in range(n)]

def volume(rs, d):
    return math.pi*d*sum(r*r for r in rs)

def morphing(before, now, d, m):
    """The volume of plates whose radii go from `before` to `now`, at m."""
    a, b, c = (math.pi*d*sum(q) for q in zip(*((p*p, 2*p*(r - p), (r - p)**2) for p, r in zip(before, now))))
    return a + b*m + c*m*m

def stacks():
    s = P.Scene(fps=60, background=GROUND, look="vivid")
    view = s.camera
    view.set(bloom=.6, **BAND)
    aside = P.ValueTracker(0)                              # the photographed wall goes with the camera when that walks round, or one would see its end
    s.add(bench(left=-90), room(DUSK, ceiling=1.).shift((-20 - 24*aside.value, 0, 0)), *evening())
    small, large = {}, {}
    for n in PLATES:
        small[n], large[n] = radii(n)

    under = P.ValueTracker(0)                              # 1: the discs that cover the wall cover its curve as well
    back = P.ValueTracker(0)                               # 1: the pot has stepped back from what it held, to 0 again
    behind = lambda thing: laid(thing).shift((-5*back.value, 12.5*back.value, 0))
    s.add(behind(shell(P.PI, wet=DRY, lay=1., dusk=1.)), behind(pot_curve(out=.2, thickness=.11*(1 - under.value) + 1e-4)))

    came, cover, thin = P.ValueTracker(0), P.ValueTracker(0), {n: P.ValueTracker(0) for n in PLATES[1:]}
    on = {n: P.ValueTracker(0) for n in PLATES}
    blue = {12: laid(stack(small[12], 0, 12, fill=came.value*on[12].value, lamp=SUN, lean=P.PI/2))}
    for a, n in zip(PLATES, PLATES[1:]):
        blue[n] = laid(stack(small[n], 0, 12, before=np.repeat(small[a], 2), mix=thin[n].value, fill=n*on[n].value, lamp=SUN, lean=P.PI/2))
    rose = laid(stack(large[12], .0, 12, tone="rose", fill=cover.value, gap=.03, lamp=SUN, lean=P.PI/2))
    s.add(*blue.values(), rose)
    on[12].set_value(1)

    # the rings: from floor to belly to the left, from belly to neck to the right, the lip's own at the end; each group on its own words,
    # one ring after the other. `home`: they go back where they come from, and get narrower until they are nothing
    go, home, h = [P.ValueTracker(0) for _ in range(3)], P.ValueTracker(0), P.ValueTracker(1)
    GROUPS = [(range(4), -6.6), (range(10, 3, -1), 16.4), ([11], 21.)]
    rings, seams, marked = [], [], P.ValueTracker(0)       # seams: a light line on both edges of each ring; where two rings meet, two lines are one
    for g, (ks, place) in zip(go, GROUPS):
        for i, k in enumerate(ks):
            p = X.clip(g.value*(1 + .45*(len(ks) - 1)) - .45*i, 0, 1)
            p = p*p*(3 - 2*p)*(1 - home.value)
            z = k + (place - k)*p
            here = X.where(home.value > .985, .01, 1.)             # at the end nothing is left of them
            rings.append(laid(ring(small[12][k]*here, (small[12][k] + (large[12][k] - small[12][k])*(1 - home.value))*here, z, z + h.value*.98, k, lamp=SUN, lean=P.PI/2)))
            if place != 21.:
                seams += [laid(P.Curve3D(lambda t, q=q, z=z: (q*X.cos(t), q*X.sin(t), z + 1.), t_range=(0, P.TAU), color="#ffffff", thickness=.065*marked.value + 1e-4, casts_shadows=False))
                          for q in (small[12][k] + .02, large[12][k] - .02)]

    # the numbers, on a line from 900 to 1100 cm3, in the band over the pot
    line = P.NumberLine((900, 1100, 50), length=11.6, color=CREAM, stroke_width=4).move_to((0, 2.62, 0))
    scale = P.VGroup(*(P.MathTex(f"{v:,}".replace(",", "{,}"), font_size=48, color=CREAM).move_to(line.n2p(v) + np.array((0, -.48, 0))) for v in range(900, 1101, 50)))
    steps = list(zip(PLATES, PLATES[1:]))
    def total(which):
        v = volume(which[12], 1)
        for a, n in steps:
            p = np.repeat(which[a], 2)
            v = v + morphing(p, which[n], 12/n, thin[n].value) - volume(which[a], 12/a)
        return v
    in_, out_ = total(small), total(large)
    def mark(v, color, side):
        at = line.n2p(v)
        dot = P.Dot(at, radius=.13, color=color)
        stem = P.Line(at, (at[0], at[1] + .4, 0), color=color, stroke_width=7)
        num = P.DecimalNumber(v, num_decimal_places=0, value_range=(900, 1100), font_size=62, color=color)
        num.move_to((at[0] + side*.95, at[1] + .72, 0))
        return P.VGroup(stem, dot), num
    met = P.ValueTracker(0)                    # 1 when the two have met at the volume
    near = lambda v: v + (VOLUME - v)*met.value
    (lo, lo_n), (hi, hi_n) = mark(near(in_), BLUE, -1), mark(near(out_), ROSE, 1)
    between = P.Line(line.n2p(near(in_)), line.n2p(near(out_)), color=ROSE, stroke_width=16, stroke_opacity=.6)
    run = P.DecimalNumber(X.sampled(tabled(np.cumsum([0, *(math.pi*r*r for r in small[12])])), came.value), num_decimal_places=0,
                          value_range=(0, 1000), font_size=92, color=BLUE)
    count = P.Readout(run, P.MathTex(r"\text{ cm}^3", font_size=66, color=BLUE)).move_to((4.75, .3, 0))
    slices = P.MathTex(r"12\text{ discs}", font_size=66, color=CREAM).move_to((-4.6, .75, 0))
    each = P.MathTex(r"1\text{ cm each}", font_size=66, color=MINT).move_to((-4.6, -.15, 0))

    a = s.narrate("fit", "Now fill the pot. First only with discs that fit: twelve of them, one centimetre each. Together, nine hundred and "
                  "thirty-two cubic centimetres. So it holds more than that.", **VOICE)
    fills = came.animate(run_time=3.6, rate_func=P.linear).set_value(12).at(a.cue("twelve"))
    s.play(a, fills, P.FadeIn(slices, count, run_time=.5).at(a.cue("twelve")), P.FadeIn(each, run_time=.5).at(a.cue("one centimetre")),
           view.animate(run_time=(4, 16)).set(azimuth=-62*D).until(a.end))
    s.play(P.FadeOut(count, slices, each), P.FadeIn(line, scale, lo, lo_n), run_time=.8)
    b = s.narrate("cover", "Then with the smallest discs that cover the wall. One thousand and seventy-four. It holds less than that. The answer "
                  "lies between the two, somewhere in this gap.", **VOICE)
    s.play(b, under.animate(run_time=.6).set_value(1).at(b.cue("discs that cover")), cover.animate(run_time=(1.2, 5), rate_func=P.linear).set_value(12).at(b.cue("discs that cover")).until(b.cue("one thousand")),
           P.FadeIn(hi, hi_n, run_time=.5).at(b.cue("one thousand")), P.FadeIn(between, run_time=.6).at(b.cue("answer")),
           view.animate(run_time=(4, 16)).set(azimuth=-68*D).until(b.end))
    s.wait(.5)
    cover.set_value(0)
    s.add(*rings, *seams)
    lip_on = P.ValueTracker(0)
    s.add(behind(P.Curve3D(lambda t: (-f(t) - .2, -.2, t), t_range=(10.7, 12), color="#ffd98a", thickness=.34*lip_on.value + 1e-4, casts_shadows=False)))
    c = s.narrate("rings", "And what is the gap? Rings, one round each disc. Slide them along the axis. From the floor to the belly, each begins "
                  "where the last one ended: together they fill one flat ring. From the belly to the neck, the same, and that makes another. And a thin one at the lip. "
                  "Three rings, each one slice thick. That's all the gap there is.", **VOICE)
    first = go[0].animate(run_time=(2, 7), rate_func=P.linear).set_value(1).at(c.cue("slide them") + .3).until(c.cue("together") - .45)
    second = go[1].animate(run_time=(2, 7), rate_func=P.linear).set_value(1).at(c.cue("from the belly")).until(c.cue("another") + .45)
    third = go[2].animate(run_time=1.2).set_value(1).at(c.cue("a thin one"))
    s.play(c, back.animate(run_time=1.8).set_value(1).at(c.cue("rings", 1)), under.animate(run_time=.6).set_value(0).at(c.cue("rings", 1) + .8), first, second, third,
           marked.animate(run_time=.5).set_value(1).at(c.cue("each begins") - .2), marked.animate(run_time=.6).set_value(0).at(c.cue("three rings")),
           view.animate(run_time=3).set(azimuth=-58*D).at(c.cue("rings", 1)), aside.animate(run_time=3).set_value(1).at(c.cue("rings", 1)))
    s.wait(.4)
    w = s.narrate("lip", "Why a third? At the lip, the pot widens once more.", **VOICE)
    s.play(w, lip_on.animate(run_time=.6).set_value(1).at(w.cue("at the lip")), lip_on.animate(run_time=.6).set_value(0).at(w.end + .9), view.animate(run_time=(3, 9)).set(azimuth=-64*D).until(w.end + 1.2), aside.animate(run_time=(3, 9)).set_value(0).until(w.end + 1.2))
    s.remove(*seams)
    s.wait(.5)
    d = s.narrate("thin", "Now cut thinner. Twenty-four slices. The rings are half as thick, and the gap is half as wide. Forty-eight. Half again. "
                  "Ninety-six. And so on, as long as you like. It always comes out as three rings, one slice thick.", **VOICE)
    plays, was = [], 12
    many = P.VGroup(*(P.MathTex(rf"{n}\text{{ discs}}", font_size=66, color=CREAM).move_to((-6.4, -3.2, 0), aligned_edge=P.LEFT) for n in PLATES[1:]))
    words = ("twenty-four", "forty-eight", "ninety-six", "and so on")
    for k, (n, word) in enumerate(zip(PLATES[1:], words)):
        at = d.cue(word)
        plays += [on[was].animate(run_time=0).set_value(0).at(at), on[n].animate(run_time=0).set_value(1).at(at),
                  thin[n].animate(run_time=.9).set_value(1).at(at), h.animate(run_time=.9).set_value(12/n).at(at), P.FadeIn(many[k], run_time=.3).at(at + .1)]
        if k:
            plays.append(P.FadeOut(many[k - 1], run_time=.2).at(at - .1))
        was = n
    s.play(d, *plays, view.animate(run_time=(8, 40), rate_func=P.linear).set(azimuth=-71*D).until(d.end + .6))
    body_on = P.ValueTracker(0)
    s.add(laid(whole(f, 0, 12, on=body_on.value, lamp=SUN, lean=P.PI/2)))
    V = P.MathTex("V", font_size=76, color=CREAM).move_to(line.n2p(VOLUME) + np.array((0, .78, 0)))
    integral = in_band(tex("V", "=", r"\int_0^{12}", r"\pi\,", "f(x)^2", r"\,dx", size=78, c4=GOLD, c5=MINT), 0).shift((0, -.42, 0))
    e = s.narrate("integral", "So the gap closes, and what we owed is paid: one number is left between the two. That number is the volume. It has a sign you know: "
                  "the integral, from zero to twelve, of pi, times f of x, squared, d x.", **VOICE)
    s.play(e, view.animate(run_time=(8, 40)).set(azimuth=-68*D).until(e.end), home.animate(run_time=2.4).set_value(1).at(e.cue("closes") - .2), met.animate(run_time=2).set_value(1).at(e.cue("closes")),
           P.FadeOut(lo_n, hi_n, between, many[-1], run_time=.8).at(e.cue("closes")),
           on[PLATES[-1]].animate(run_time=0).set_value(0).at(e.cue("one number")), body_on.animate(run_time=0).set_value(1).at(e.cue("one number")),
           P.FadeIn(V, run_time=.5).at(e.cue("the volume")),
           back.animate(run_time=2).set_value(0).at(e.cue("that number") - .4),
           P.FadeOut(line, scale, lo, hi, V, run_time=.6).at(e.cue("it has a sign") - .3),
           P.FadeIn(integral[:2], run_time=.5).at(e.cue("sign")), P.FadeIn(integral[2], run_time=.5).at(e.cue("integral")),
           P.FadeIn(integral[3:5], run_time=.5).at(e.cue("pi")), P.FadeIn(integral[5], run_time=.5).at(e.cue("d x")))
    s.wait(1.4)
    s.play(P.FadeOut(integral), run_time=.5)
    return s

# ---------------------------------------------------------------- 4: the cone, and the pot's number
def cone():
    s = P.Scene(fps=60, background=GROUND, look="vivid")
    view = s.camera
    view.set(bloom=.6, **BAND)
    bend = P.ValueTracker(0)                               # 0: the pot's wall, 1: the straight line y = x/2
    r = lambda t: f(t)*(1 - bend.value) + t/2*bend.value
    lay, full = P.ValueTracker(1), P.ValueTracker(12)
    lie = lambda thing: laid(thing, lay.value, 3*X.sin(P.PI*lay.value))
    s.add(bench(), room(DUSK, ceiling=1.).shift((-20, 0, 0)), *evening(), lie(vessel(r, skin(wet=DRY, lay=lay.value, dusk=1.), angle=P.PI)),
          lie(whole(r, 0, full.value, on=X.minimum(1, full.value), lamp=SUN, lean=lay.value*P.PI/2)), lie(pot_curve(r, out=.2, thickness=.11)))
    line_name = view.label(P.MathTex(r"y=\tfrac{x}{2}", font_size=78, color=GOLD), at=on_bench(3., 1.9), side=P.UL)
    a = s.narrate("straight", "Can we trust it? Try it on something whose volume you know. Let the wall go straight. That is a cone: at each x the radius is x "
                  "over two.", **VOICE)
    s.play(a, view.animate(run_time=(4, 12)).set(azimuth=-76*D).until(a.end), bend.animate(run_time=2.4).set_value(1).at(a.cue("let the wall")),
           P.FadeIn(line_name, run_time=.5).at(a.cue("x over")))
    s.wait(.5)
    E = -5.1                                               # where the signs of equality stand
    one = in_band(tex("V", "=", r"\textstyle\int_0^{12}\pi", r"(\tfrac{x}{2})^{2}", r"\,dx", size=72, c3=GOLD, c4=MINT), 0, 1, E)
    two = in_band(tex("=", r"\tfrac{\pi}{4}", r"\big[", r"\tfrac{1}{3}", "x^3", r"\big]_0^{12}", "=", r"\tfrac{\pi}{4}\cdot 576", "=", r"144\,\pi", size=72), 1, 0, E)
    third = in_band(tex(r"\tfrac{1}{3}", r"\cdot\ \pi\,", "6^2", r"\cdot\ 12", "=", r"144\,\pi", size=72, c2=GOLD), 1)
    third.shift((two[8].get_center()[0] - third[4].get_center()[0])*P.RIGHT)
    # the base is as wide as the curve is high at x = 12
    wide = lie(rod((0, 0, 12.06), (-6, 0, 12.06), GOLD, .11))
    wide_name = view.label(P.MathTex("6", font_size=66, color=GOLD), at=on_bench(15.2, 3.2), side=P.ORIGIN)
    b = s.narrate("third", "Pi, times x over two, squared, d x. Now integrate: x squared becomes a third of x cubed. Up to twelve, that is five hundred and seventy-six. "
                  "A quarter of it, times pi: a hundred and forty-four pi.", **VOICE)
    old = s.narrate("old-rule", "And what is one third of base times height?", **VOICE)
    same = s.narrate("same", "The same. So that is where the third in the cone comes from: you integrated x squared.", **VOICE)
    # base times height: the cylinder of which the cone is a third
    drum = [lie(P.Curve3D(lambda t, z=z: (6*X.cos(t), 6*X.sin(t), z), t_range=(0, P.TAU), color=CREAM, thickness=.05, casts_shadows=False)) for z in (0., 12.)]
    drum += [lie(rod((6*math.cos(q), 6*math.sin(q), 0), (6*math.cos(q), 6*math.sin(q), 12), CREAM, .05)) for q in (0, P.PI/2, P.PI, 3*P.PI/2)]
    s.play(b, view.animate(run_time=(8, 40), rate_func=P.smooth).set(azimuth=-72*D).until(b.end),
           full.animate(run_time=1.6).set_value(0).at(b.cue("becomes")), full.animate(run_time=(1, 4)).set_value(12).at(b.cue("up to twelve")).until(b.cue("seventy-six") + .4),
           P.FadeIn(one, run_time=.7).at(b.cue("pi", 1)), P.FadeIn(two[:6], run_time=.6).at(b.cue("becomes")),
           P.FadeIn(two[6], two[7], run_time=.5).at(b.cue("five hundred")), P.FadeIn(two[8:], run_time=.5).at(b.cue("a hundred")))
    s.wait(.7)
    s.play(old, P.FadeOut(line_name, run_time=.4).at(old.start), P.FadeOut(one[1:], run_time=.4).at(old.start), two.animate(run_time=.6).shift(RAISE).at(old.start + .3),
           P.FadeIn(third[0], run_time=.4).at(old.cue("one third") + .3), P.FadeIn(*drum[:2], run_time=.6).at(old.cue("base")), P.FadeIn(*drum[2:], run_time=.6).at(old.cue("height")),
           P.FadeIn(third[1:3], wide, wide_name, run_time=.4).at(old.cue("base")), P.FadeIn(third[3], run_time=.4).at(old.cue("height")))
    s.wait(1.1)                                            # a beat to answer it in
    s.play(same, P.FadeIn(third[4:], run_time=.5).at(same.cue("the same")), view.animate(run_time=(3, 12), rate_func=P.smooth).set(azimuth=-70*D).until(same.end),
           P.Indicate(two[3], color="#ffffff", scale_factor=1.2, run_time=1.3).at(same.cue("that is where")), P.Indicate(third[0], color="#ffffff", scale_factor=1.2, run_time=1.3).at(same.cue("that is where") + .5))
    s.wait(1)
    s.play(P.FadeOut(one[0], two, third, wide, wide_name, *drum), run_time=.5)

    # the pot's own: the picture gets smaller, so that three lines have room and each stands until the next has been read
    WORK, ROWS, E = BAND | dict(look_at=(0, 0, 11.3), fov=22*D), (3.15, 2.1, 1.05), -4.6
    law = in_band(tex("f(x)", "=", r"\tfrac{1}{3}", r"\sqrt{x^3-22x^2+120x+144}", size=68, c0=GOLD, c2=GOLD, c3=GOLD), 0, 1, E, ROWS)
    v1 = in_band(tex("V", "=", r"\textstyle\int_0^{12}", r"\pi\,", "f(x)^2", r"\,dx", size=68, c4=GOLD, c5=MINT), 1, 1, E, ROWS)
    v2 = in_band(tex("V", "=", r"\textstyle\int_0^{12}\pi\,", r"\tfrac{1}{9}", r"(x^3-22x^2+120x+144)", r"\,dx", size=66, c3=GOLD, c4=GOLD, c5=MINT), 2, 1, E, ROWS)
    v3 = in_band(tex("=", r"\tfrac{\pi}{9}", r"\big[\tfrac{1}{4}x^4-\tfrac{22}{3}x^3+60x^2+144x\,\big]_0^{12}", size=68), 1, 0, E, ROWS)
    # the four terms, for as much of the pot as is filled
    x_ = full.value
    count = lambda v, top: P.DecimalNumber(v, num_decimal_places=0, value_range=(0, top), group_with_commas=False, font_size=65, color=CREAM)
    # each term has its place, where it ends up; the signs between them don't move
    ends_ = tex("=", r"\tfrac{\pi}{9}\big(", "5184", "-", "12672", "+", "8640", "+", "1728", r"\big)", size=65)
    in_band(ends_, 1, 0, E, ROWS)
    v4 = [*(ends_[k] for k in (0, 1, 3, 5, 7, 9)),
          *(count(v, top).move_to(ends_[k].get_right(), aligned_edge=P.RIGHT) for k, v, top in ((2, x_**4/4, 5184), (4, 22*x_**3/3, 12672), (6, 60*x_**2, 8640), (8, 144*x_, 1728)))]
    v5 = in_band(tex("=", r"\tfrac{\pi}{9}\cdot 2880", "=", r"320\,\pi", size=70), 2, 0, E, ROWS)
    # the radius runs along the pot, makes one disc, and at last fills the pot from the floor to the brim, as x goes from 0 to 12
    run, tall, disc_ = P.ValueTracker(0), P.ValueTracker(0), P.ValueTracker(0)
    stick = lie(P.Line3D((0, -.1, run.value), (-(f(run.value) + .01)*tall.value - 1e-3, -.1, run.value), thickness=.12*tall.value + 1e-4, color=GOLD, casts_shadows=False))
    slab = lie(ring(0, f(run.value)*disc_.value, run.value, run.value + .3, tone="blue", stripe=0., lamp=SUN, lean=P.PI/2))
    s.add(stick, slab)
    x_name = P.Readout(P.MathTex(r"x=\,", font_size=84, color=CREAM), P.DecimalNumber(run.value, num_decimal_places=0, value_range=(0, 12), font_size=84, color=CREAM)).move_to((4.6, -1.1, 0))
    c = s.narrate("chosen", "Now bend it back. This is the curve our pot was drawn with. It wasn't measured, it was chosen, so that its square is friendly.", **VOICE)
    s.play(c, view.animate(run_time=2.6).set(**WORK | dict(azimuth=-69*D)).at(c.start), bend.animate(run_time=2).set_value(0).at(c.cue("bend it")), full.animate(run_time=1.9).set_value(0).at(c.cue("bend it") + .3),
           P.FadeIn(law, run_time=.6).at(c.cue("the curve")), tall.animate(run_time=.4).set_value(1).at(c.cue("the curve") - .2),
           run.animate(run_time=(1.5, 6)).set_value(12).at(c.cue("the curve") + .2).until(c.cue("it was chosen")))
    s.wait(.7)
    q_ = s.narrate("ninth", "The volume asks for the radius squared. The root is gone, and the third, squared, is a ninth. What stays is powers of x: integrate them one by one.", **VOICE)
    s.play(q_, P.Sequential(run.animate(run_time=(.8, 3)).set_value(3.6).at(q_.start + .1).until(q_.cue("squared", 1))), disc_.animate(run_time=.9).set_value(1).at(q_.cue("squared", 1) - .1),
           P.FadeIn(v1, run_time=.6).at(q_.cue("the volume")), P.FadeIn(v2, run_time=.6).at(q_.cue("the root")),
           P.Indicate(law[2], color="#ffffff", scale_factor=1.2, run_time=1.2).at(q_.cue("the third")), P.Indicate(v2[3], color="#ffffff", scale_factor=1.2, run_time=1.2).at(q_.cue("a ninth") - .1),
           P.FadeOut(law, v1, run_time=.4).at(q_.cue("integrate") - .5), v2.animate(run_time=.7).shift((0, ROWS[0] - ROWS[2], 0)).at(q_.cue("integrate") - .2),
           P.FadeIn(v3, run_time=.6).at(q_.cue("integrate") + .5),
           run.animate(run_time=1.6).set_value(0).at(q_.cue("integrate")), disc_.animate(run_time=.3).set_value(0).at(q_.cue("integrate") + 1.6), view.animate(run_time=(4, 24)).set(azimuth=-67*D).until(q_.end))
    s.wait(1.9)
    t_ = s.narrate("twelve", "Put in twelve. The four terms make two thousand eight hundred and eighty. A ninth of that, times pi: three hundred and twenty pi.", **VOICE)
    s.play(t_, P.FadeOut(v2[1:], run_time=.4).at(t_.start), v3.animate(run_time=.6).shift((0, ROWS[0] - ROWS[1], 0)).at(t_.start + .1), P.FadeIn(x_name, run_time=.4).at(t_.start),
           P.FadeIn(*v4, run_time=.4).at(t_.cue("twelve") - .1),
           *(q.animate(run_time=(2, 6), rate_func=P.smooth).set_value(12).at(t_.cue("twelve") + .2).until(t_.cue("eighty")) for q in (run, full)),
           P.FadeIn(v5[:2], run_time=.5).at(t_.cue("eighty") + .2), P.FadeIn(v5[2:], run_time=.5).at(t_.cue("three hundred")),
           P.FadeOut(x_name, run_time=.4).at(t_.cue("times pi")), tall.animate(run_time=.4).set_value(0).at(t_.cue("times pi")), view.animate(run_time=(4, 24)).set(azimuth=-70*D).until(t_.end))
    s.wait(.8)
    big = in_band(tex(r"320\,\pi\text{ cm}^3", r"\ \approx\ ", rf"{VOLUME:.1f}\text{{ cm}}^3", size=80), 0)
    lit = in_band(tex(r"\text{1 litre }", r"\text{and a teaspoon (5 ml)}", size=76, c0=BLUE, c1=BLUE), 1)
    # a litre reaches to 11.894 cm; the last millimetre is the spoon's
    LITRE, spoonful, out = 11.894, P.ValueTracker(0), P.ValueTracker(0)
    s.add(lie(ring(0, f(12.)*spoonful.value, LITRE + out.value, 12 + out.value, tone="blue", stripe=0., lamp=SUN, lean=lay.value*P.PI/2)))
    d = s.narrate("litre", "That is a thousand and five cubic centimetres. A cubic centimetre is a millilitre: so one litre, and one teaspoon.", **VOICE)
    s.play(d, view.animate(run_time=2.4).set(**BAND | dict(azimuth=-70*D)), P.FadeOut(v2[0], v3, *v4, v5, run_time=.4), P.FadeIn(big[0], run_time=.5).at(d.start + .4),
           P.FadeIn(big[1:], run_time=.5).at(d.cue("a thousand")), P.FadeIn(lit[0], run_time=.5).at(d.cue("one litre")), P.FadeIn(lit[1], run_time=.5).at(d.cue("one teaspoon")),
           spoonful.animate(run_time=0).set_value(1).at(d.cue("so one")), full.animate(run_time=0).set_value(LITRE).at(d.cue("so one")),
           out.animate(run_time=.9).set_value(1.7).at(d.cue("one teaspoon") - .1))
    s.wait(.8)

    # the pot has to stand
    n = 24
    fillup = P.ValueTracker(0)
    s.add(stack([fn((k + .5)*12/n) for k in range(n)], 0, 12, fill=fillup.value, gap=.05, stripe=.12, lamp=SUN))
    arm = P.Line3D((0, 0, 12.06), (-4, 0, 12.06), thickness=.1, color=GOLD, casts_shadows=False)
    arm_name = view.label(P.MathTex("r", font_size=76, color=GOLD), at=(-2, 0, 12.6), side=P.UP)
    step = bracket((4.8, 0, 11.5), (4.8, 0, 12), ends=.35)
    step_name = view.label(P.MathTex("dy", font_size=70, color=MINT), at=(5.3, 0, 11.75), side=P.RIGHT)
    y_axis = P.Arrow3D((0, 0, 12.1), (0, 0, 15.8), thickness=.07, height=.7, base_radius=.24, color=CREAM, casts_shadows=False)
    y_name = view.label(P.MathTex(r"y\text{ (cm)}", font_size=60, color=CREAM), at=(.5, 0, 15.3), side=P.RIGHT)
    marks = [rod((-7.3, 0, z), (-6.7, 0, z), CREAM, .06) for z in (0, 12)] + [rod((-7, 0, 0), (-7, 0, 12), CREAM, .04)]
    ends = [view.label(P.MathTex(t, font_size=60, color=CREAM), at=(-7.6, 0, z), side=P.LEFT) for t, z in (("0", 0), ("12", 12))]
    e = s.narrate("stand", "That can be checked. But to be filled, the pot has to stand. On the page the axis is now the y-axis. So the slices are stacked upward, and "
                  "their thickness is d y. The radius lies sideways. The discs don't know which way you hold them.", **VOICE)
    form = tex("V", "=", r"\int_0^{12}", r"\pi\,", "r^2", r"\,dy", size=80, c4=GOLD, c5=MINT).move_to((3.75, -.2, 0))
    up_ = lay.animate(run_time=2.15).set_value(0).at(e.cue("but to be") + .1)
    s.play(e, P.FadeOut(big, lit, run_time=.5).at(e.cue("but to be")), view.animate(run_time=3).set(**UPRIGHT).at(e.cue("but to be")),
           up_, out.animate(run_time=.7).set_value(0).at(e.start + .1), spoonful.animate(run_time=0).set_value(0).at(e.cue("but to be")),
           full.animate(run_time=2.).set_value(0).at(e.cue("but to be") + 1.2),
           P.FadeIn(y_axis, y_name, *marks, *ends, run_time=.6).at(e.cue("the axis is")), P.FadeIn(form, run_time=.6).at(e.cue("d y")),
           fillup.animate(run_time=2.6, rate_func=P.linear).set_value(n).at(e.cue("the slices")),
           P.FadeIn(*step, step_name, run_time=.5).at(e.cue("d y")), P.Add(arm).at(e.cue("the radius")), P.FadeIn(arm_name, run_time=.5).at(e.cue("the radius")),
           view.animate(run_time=(2, 8), rate_func=P.smooth).set(azimuth=-84*D).at(e.cue("the radius")).until(e.end + 1))
    s.play(P.FadeOut(form, step_name, arm, arm_name, *step, y_axis, y_name, *marks, *ends), view.animate.set(azimuth=-90*D), run_time=.8)
    return s

# ---------------------------------------------------------------- 5: one curve, four lines
W, H, K = 4, 2, 3                # the box; y = sqrt(x) goes from corner to corner; one of its units is three centimetres of the bench
ON, HIGH = -.6, 5.4              # the height of the box's lower side: on the bench, or so that a body of radius 2 lies on it
SIDE = BAND | dict(azimuth=-90*D, elevation=2*D, fov=13.5*D)              # square on and near, while the curve is flat
# Where the radius is shown (`mark`, in x or y), its name, and what lies on the other side of the curve; the words that bring each thing.
SIDES = dict(
    bottom=dict(line=(r"\text{the }x\text{-axis}",), along="x", start=P.PI, at=(0, 0), low=HIGH, r=lambda x: X.sqrt(x), look=0, lean=(-63, 12), high=9.9, fov=22.5, time=2.,
                radius=r"\sqrt{x}", rest=None, head=r"\int_0^4\pi\,", square=r"(\sqrt{x})^2", expand=r"\pi\int_0^4 x", value=r"8\,\pi", mark=2.6, name=(10., 7.2), long=(3.4, 2.4),
                says="About the x-axis. The radius goes from the line up to the curve. That is y, and y is root x. The slices are stacked along the line, so "
                     "along x. Root x squared is x, and the sum is eight pi.",
                cues=dict(region="the radius", rod="from the line", named="is root x", stacked="stacked", integral="so along", expand="squared is", value="eight pi")),
    top=dict(line=("y=2",), along="x", start=0., at=(0, 2), low=ON, r=lambda x: 2 - X.sqrt(x), look=0, lean=(-63, 12), time=1.5,
             radius=r"2-\sqrt{x}", rest=r"\sqrt{x}", head=r"\int_0^4\pi\,", square=r"(2-\sqrt{x})^2", expand=r"\pi\int_0^4(4-4x^{1/2}+x)", value=r"\tfrac{8}{3}\,\pi", sums=r"\pi\,\big[\,4x-\tfrac{8}{3}x^{3/2}+\tfrac{1}{2}x^2\,\big]_0^4", mark=.45, name=(2., 1.75), long=(-2.4, 5.), other=(-3.6, .95),
             says="About the line y equals two. Now the radius hangs from that line down to the curve. The whole height is two. Up to the curve it is root x. "
                  "What remains is the radius: two, minus root x. Stacked along x, as before. Multiply the square out. Root x is x to the one half, so it is powers of x again. "
                  "The sum is eight thirds of pi.",
             cues=dict(region="now the radius", rod="hangs", rest="it is root x", named="two, minus", stacked="stacked", integral="as before", expand="root x is x", value="eight thirds")),
    left=dict(line=(r"\text{the }y\text{-axis}",), along="y", start=0., at=(0, 0), low=ON, r=lambda y: y*y, look=-4, lean=(-82, 5), time=1.3,
              radius="y^2", rest=None, head=r"\int_0^2\pi\,", square="(y^2)^2", expand=r"\pi\int_0^2 y^4", value=r"\tfrac{32}{5}\,\pi", mark=1.5, name=(2., 1.75), long=(-3.6, 3.4),
              says="About the y-axis. Now the radius goes sideways, from the line to the curve. That is x. And if y is root x, then x is y squared. Stacked along the "
                   "line: so up, along y. The sum is thirty-two fifths of pi.",
              cues=dict(region="now the radius", rod="from the line", other="then x", named="y squared", stacked="stacked", integral="so up", expand="the sum", value="thirty-two")),
    right=dict(line=("x=4",), along="y", start=P.PI, at=(4, 0), low=ON, r=lambda y: 4 - y*y, look=4, lean=(-98, 9), high=8.8, fov=22, time=1.2,
               radius="4-y^2", rest="y^2", head=r"\int_0^2\pi\,", square="(4-y^2)^2", expand=r"\pi\int_0^2(16-8y^2+y^4)", value=r"\tfrac{256}{15}\,\pi", sums=r"\pi\,\big[\,16y-\tfrac{8}{3}y^3+\tfrac{1}{5}y^5\,\big]_0^2", mark=1.4, name=(9.8, 7.), long=(3., 3.1), other=(-4.7, 3.1),
               says="The whole width is four. Up to the curve it is y squared. What remains is the radius: four, minus y squared. Stacked along y, from zero to two. Multiply out, "
                    "add up: two hundred and fifty-six fifteenths of pi.",
               cues=dict(region=None, rod="what remains", rest="it is y squared", named="four, minus", stacked="stacked", integral="from zero", expand="multiply out", value="two hundred")))

def placed(thing, case, x=0.):
    """What stands about the z-axis put on the case's line, the box's middle at x."""
    if case["along"] == "x":
        thing.rotate(P.PI/2, axis=P.UP, about_point=P.ORIGIN)
    return thing.shift((case["at"][0]*K - 6 + x, 0, case["at"][1]*K + case["low"]))

def body(case, turn):
    """The plates of one side's body, stacked along its line; `turn` is how far round they have gone."""
    x_way = case["along"] == "x"
    n, reach = (48, W) if x_way else (40, H)
    return stack([K*float(case["r"]((k + .5)*reach/n)) for k in range(n)], 0, reach*K, start=case["start"], turn=turn, fill=n*X.where(turn > .002, 1., 0.), gap=.06, stripe=.3, lamp=SUN,
                 lean=P.PI/2 if x_way else 0.)

def sheet(case, angle, grown, turn):
    """The flat region between the curve and the line, turned by an angle about it, until the body is whole."""
    reach = W if case["along"] == "x" else H
    w = case["start"] + angle
    def at(u, v):
        q = X.maximum(u*grown, 1e-6)
        r = K*case["r"](q)*v*X.where(turn > .998, 0., 1.)*X.where(grown > .004, 1., 0.)
        return r*X.cos(w), r*X.sin(w), K*q
    return P.ParametricSurface(at, u_range=(0, reach), v_range=(0, 1), color="#2377c0", roughness=.4, resolution=(48, 1), casts_shadows=False, lines=False)  # lint: ok GOES_THROUGH[*] the region sweeps out the body and is its cut face: it lies in it

def sides():
    s = P.Scene(fps=60, background=GROUND, look="vivid")
    view = s.camera
    view.set(bloom=.6, **UPRIGHT)
    FIRST = SIDE | dict(look_at=(0, 0, 8.2))
    reach, gone = P.ValueTracker(26), P.ValueTracker(0)
    s.add(bench(left=-90, reach=reach.value), room(DUSK, ceiling=1.).shift((-20, 0, 0)), *evening())
    # the standing pot goes, and its curve stays and becomes another
    s.add(P.Group(shell(P.PI, wet=DRY, dusk=1.), stack([fn((k + .5)/2) for k in range(24)], 0, 12, gap=.05, stripe=.12, lamp=SUN)).shift((-90*gone.value, 0, 0)))
    low, m = P.ValueTracker(HIGH), P.ValueTracker(0)
    lift = P.ValueTracker(0)                               # off the body's steps, to one side of the curve or the other
    def both(t):
        old, new = (-f(12*t), -.05, 12*t), (-6 + K*4*t*t - lift.value/X.sqrt(1 + 16*t*t), -.12, low.value + K*2*t + lift.value*4*t/X.sqrt(1 + 16*t*t))
        return tuple(P.interpolate(a, b, m.value) for a, b in zip(old, new))
    curve = P.Curve3D(both, t_range=(0, 1), color=GOLD, thickness=.12, casts_shadows=False)
    s.add(curve)
    # the box: two of its sides are the axes
    line = dict(casts_shadows=False)
    place = lambda x, z: (x, 0, low.value + z)
    axes = [P.Arrow3D(a, b, thickness=.06, height=.7, base_radius=.24, color=CREAM, casts_shadows=False).shift((0, 0, low.value)) for a, b in (((-7, 0, 0), (9.4, 0, 0)), ((-6, 0, -.2), (-6, 0, 7.4)))]
    lids = [rod(a, b, CREAM, .035).shift((0, 0, low.value)) for a, b in (((6, 0, 0), (6, 0, 6)), ((-6, 0, 6), (6, 0, 6)))]
    small = lambda t, x, z: view.label(P.MathTex(t, font_size=58, color=CREAM), at=place(x, z), side=P.ORIGIN)
    ax_names, four, two = [small("x", 10.2, 0), small("y", -5.3, 7.5)], small("4", 6, -1.1), small("2", -7.1, 6)
    # 0 while a name would stand on the body
    here = {q: P.ValueTracker(1) for q in ("x", "y", "4", "2")}
    for name, q in zip(here, (*ax_names, four, two)):
        q.set_opacity(here[name].value)
    ON_BODY = dict(bottom=("y",), top=("y", "2"), left=(), right=("x", "4"))
    law = in_band(P.MathTex(r"y=\sqrt{x}", font_size=84, color=GOLD), 0).shift((0, -.3, 0))
    a = s.narrate("box", "Then why not any other line? Take one curve, the square root of x, in a box four wide and two high. The box has four sides. Turn it about "
                  "each of them: always what lies between the curve and that line.", **VOICE)
    rims = [axes[0], lids[1], axes[1], lids[0]]
    glows = []
    for k, (p_, q_) in enumerate((((-6, 0), (6, 0)), ((-6, 6), (6, 6)), ((-6, 0), (-6, 6)), ((6, 0), (6, 6)))):
        there = P.ValueTracker(0)
        glows.append(there)
        s.add(P.Line3D((p_[0], -.1, HIGH + p_[1]), (p_[0] + (q_[0] - p_[0])*there.value + .001, -.1, HIGH + p_[1] + (q_[1] - p_[1])*there.value), thickness=.13*X.minimum(1, 20*there.value) + 1e-4,
                       color=CREAM, glow=P.Glow(size=.5, strength=.4), casts_shadows=False))
    s.play(a, gone.animate(run_time=1.8, rate_func=P.rate_functions.ease_in_cubic).set_value(1).at(a.start + .3),
           view.animate(run_time=2.6).set(**FIRST).at(a.start + .8), m.animate(run_time=1.8).set_value(1).at(a.cue("take one") - .4),
           P.FadeIn(law, run_time=.5).at(a.cue("the square root")), P.FadeIn(*axes, *ax_names, run_time=.6).at(a.cue("the square root") + .6),
           P.FadeIn(*lids, run_time=.5).at(a.cue("in a box")), P.FadeIn(four, run_time=.4).at(a.cue("four wide")), P.FadeIn(two, run_time=.4).at(a.cue("two high")),
           *(g.animate(run_time=.5).set_value(1).at(a.cue("four sides") + .55*k) for k, g in enumerate(glows)),
           *(g.animate(run_time=.5).set_value(0).at(a.cue("each of them") + .8) for g in glows))
    name_at = {k: P.MathTex("x=y^2" if k == "right" else r"y=\sqrt{x}", font_size=66, color=GOLD) for k in SIDES}
    names = {k: view.label(m_, at=place(*SIDES[k]["name"]), side=P.ORIGIN) for k, m_ in name_at.items()}
    turned_name = view.label(P.MathTex("x=y^2", font_size=66, color=GOLD), at=place(*SIDES["left"]["name"]), side=P.ORIGIN)
    s.play(P.FadeOut(law), P.FadeIn(names["bottom"]), run_time=.5)
    shown = names["bottom"]
    for name, c in SIDES.items():
        turn, grown, cue = P.ValueTracker(0), P.ValueTracker(0), c["cues"]
        x_way = c["along"] == "x"
        flat = SIDE | dict(look_at=(0, 0, 8.2 if name == "bottom" else 4.9))
        round_ = BAND | dict(look_at=(c["look"], 0, c.get("high", 8.7)), fov=c.get("fov", 20)*D, azimuth=c["lean"][0]*D, elevation=c["lean"][1]*D)
        parts = [placed(body(c, turn.value), c), placed(sheet(c, 0., grown.value, turn.value), c), placed(sheet(c, turn.value*P.TAU, grown.value, turn.value), c)]
        x0, z0 = c["at"][0]*K - 6, c["at"][1]*K + c["low"]
        axis = rod((-9.5 if name == "bottom" else -6.4, 0, z0), (8.6 if name == "bottom" else 9.5, 0, z0), CREAM, .13) if x_way else rod((x0, 0, -.8), (x0, 0, 6.1 if name == "left" else 8.4), CREAM, .13)
        up = np.array({"bottom": (0, 0, 1), "top": (0, 0, -1), "left": (1, 0, 0), "right": (-1, 0, 0)}[name], float)
        way = np.array((1., 0, 0) if x_way else (0, 0, 1.))
        foot = np.array((x0, -.2, z0)) + K*c["mark"]*way
        tip = foot + K*float(c["r"](c["mark"]))*up
        radius = rod(tuple(foot), tuple(tip), GOLD, .12)
        long = view.label(P.MathTex(c["radius"], font_size=58, color=GOLD), at=place(*c["long"]), side=P.ORIGIN)
        rest = []
        if c["rest"]:
            far = tip + K*float((H if x_way else W) - c["r"](c["mark"]))*up
            rest = [rod(tuple(tip), tuple(far), CREAM, .07), view.label(P.MathTex(c["rest"], font_size=58, color=CREAM), at=place(*c["other"]), side=P.ORIGIN)]
        # which way the slices are stacked: an arrow beside the body, parallel to its line
        a0 = np.array((-3.7, -5.5, -.55) if x_way else (x0 + (-13.4 if name == "left" else 13.4), 0, 0.))
        step = P.Arrow3D(tuple(a0), tuple(a0 + 4.6*way), thickness=.12, height=.8, base_radius=.32, color=MINT, casts_shadows=False)
        step.rod.set_glow(SHINE)
        step_name = view.label(P.MathTex(r"\text{along }" + c["along"], font_size=62, color=MINT), at=tuple(a0 + (7.9 if x_way else 5.8)*way + np.array((dict(left=-2.7, right=1.).get(name, 0.), 0, 0))), side=P.ORIGIN)       # dx itself is a slice's thickness
        inside = [here[q] for q in ON_BODY[name]]
        about = tex(r"\text{about }", *c["line"], size=66)
        rad = tex("r", "=", c["radius"], size=66, c0=GOLD, c2=GOLD)
        along = tex(r"\text{along }", c["along"], r":\ ", "d" + c["along"], size=66, c1=MINT, c3=MINT)
        P.VGroup(about, rad, along).arrange(P.RIGHT, buff=.9).move_to((0, LINES[0], 0))
        one = in_band(tex("V", "=", r"\textstyle" + c["head"], c["square"], r"\,d" + c["along"], size=76, c3=GOLD, c4=MINT), 1)
        two_ = in_band(tex("V", "=", r"\textstyle" + c["expand"], r"\,d" + c["along"], "=", c["value"], size=74, c3=MINT), 1)
        s.play(view.animate.set(**flat), low.animate.set_value(c["low"]), *([P.FadeOut(shown), P.FadeIn(names[name])] if shown is not names[name] and name != "left" else []), run_time=.8 if name == "top" else .5)
        shown = names[name] if name != "left" else shown
        s.add(*parts)
        asks = []
        if name == "right":
            asks = [tex("r", "=", r"\,?", size=66, c0=GOLD, c2=GOLD).move_to(rad, aligned_edge=P.LEFT), tex(r"\text{along }", "?", size=66, c1=MINT).move_to(along, aligned_edge=P.LEFT)]
            y = s.narrate("ask-you", "The last one is yours: about the line x equals four. What is the radius, and which way do you stack? Stop the film here, if you like.", **VOICE)
            s.play(y, P.FadeIn(axis, about, run_time=.5).at(y.cue("about the line")), P.FadeIn(asks[0], run_time=.4).at(y.cue("the radius")),
                   grown.animate(run_time=1.1).set_value(1).at(y.cue("about the line") + .7),
                   P.FadeIn(asks[1], run_time=.4).at(y.cue("which way")))
            s.play(view.animate(run_time=4, rate_func=P.linear).set(azimuth=-93*D))
        v = s.narrate(name, c["says"], **VOICE)
        swing = turn.animate(run_time=c["time"]).set_value(1).at(v.cue(cue["stacked"]) + .7)
        s.play(v, *([P.FadeOut(asks[0], run_time=.3).at(v.cue(cue["rod"]) - .3), P.FadeOut(asks[1], run_time=.3).at(v.cue(cue["stacked"]) - .3)] if asks else [P.FadeIn(axis, about, run_time=.5).at(v.cue("about"))]),
               *([grown.animate(run_time=1.1).set_value(1).at(v.cue(cue["region"]))] if cue["region"] else []),
               P.FadeIn(radius, rad[:2], run_time=.5).at(v.cue(cue["rod"])), P.FadeIn(rad[2], long, run_time=.4).at(v.cue(cue["named"])),
               *([P.FadeIn(*rest, run_time=.4).at(v.cue(cue["rest"]))] if rest else []),
               *([P.FadeOut(shown, run_time=.3).at(v.cue(cue["other"]) - .3), P.FadeIn(turned_name, run_time=.4).at(v.cue(cue["other"]))] if name == "left" else []),
               P.FadeIn(along, run_time=.5).at(v.cue(cue["stacked"])), P.FadeIn(step, step_name, run_time=.5).at(swing.end - .4),
               lift.animate(run_time=.5).set_value(.14 if name in ("bottom", "right") else -.14).at(swing.start - .3), P.FadeOut(long, radius, *rest, run_time=.3).at(swing.start - .1), *(q.animate(run_time=.4).set_value(0).at(swing.start) for q in inside),
               view.animate(run_time=c["time"]).set(**round_).at(swing.start), swing,
               P.FadeIn(one, run_time=.5).at(v.cue(cue["integral"])),
               P.FadeOut(one, run_time=.3).at(v.cue(cue["expand"]) - .1), P.FadeIn(two_[:4], run_time=.5).at(v.cue(cue["expand"]) + .15), P.FadeIn(two_[4:], run_time=.5).at(v.cue(cue["value"])))
        if name == "left":
            shown = turned_name
        s.wait(1)
        if "sums" in c:                                    # for whoever did it on paper: the step between
            sums = in_band(tex("V", "=", r"\textstyle" + c["sums"], "=", c["value"], size=74), 1)
            s.play(P.FadeOut(two_, run_time=.3), P.Succession(P.Wait(.25), P.FadeIn(sums, run_time=.4)))
            s.wait(2.6)
            two_ = sums
        back = turn.animate(run_time=.8).set_value(0)
        s.play(P.FadeOut(about, rad, along, two_, step, step_name, axis, run_time=.4), back, lift.animate(run_time=.5).set_value(0).at(back.end), view.animate(run_time=.9).set(**flat), *(q.animate(run_time=.4).set_value(1).at(back.end - .2) for q in inside),
               grown.animate(run_time=.5).set_value(0).at(back.start + .7))
        s.remove(*parts)
    # all four beside each other on the bench
    ROW = dict(look_at=(0, 0, 13.4), distance=165, azimuth=-90*D, elevation=9*D, fov=18.5*D)
    turn, grown = P.ValueTracker(0), P.ValueTracker(0)
    tags = []
    for c, x in zip(SIDES.values(), (-35.3, -19., 1.8, 28.7)):
        x_way = c["along"] == "x"
        put = x if x_way else x + 6 - c["at"][0]*K
        z0 = c["at"][1]*K + c["low"]
        s.add(placed(body(c, turn.value), c, put), placed(sheet(c, 0., grown.value, turn.value), c, put), placed(sheet(c, turn.value*P.TAU, grown.value, turn.value), c, put),
              rod((x - 7.2, 0, z0), (x + 7.2, 0, z0), CREAM, .14*X.clip(2*grown.value - 1, 0, 1) + 1e-4) if x_way else rod((x, 0, -.8), (x, 0, 8.4), CREAM, .14*X.clip(2*grown.value - 1, 0, 1) + 1e-4))
        tags.append([P.MathTex(t, font_size=62, color=color).move_to((seen(ROW, (x, 0, 0))[0], y, 0)) for t, color, y in ((c["radius"], GOLD, 1.35), ("d" + c["along"], MINT, .6))])
    said = [tex(r"\text{The }", r"\text{radius}", r"\text{ is measured from the line you turn about,}", size=54, c1=GOLD).move_to((0, 3.2, 0)),
            tex(r"\text{and the slices are }", r"\text{stacked along}", r"\text{ it.}", size=54, c1=MINT).move_to((0, 2.5, 0))]
    t = s.narrate("sentence", "Four lines, four bodies, and one sentence. The radius is measured from the line you turn about, and the slices are stacked along it.", **VOICE)
    s.play(t, view.animate(run_time=1.8).set(**ROW).at(t.start), reach.animate(run_time=1.8).set_value(75), P.FadeOut(*axes, *lids, *ax_names, four, two, shown, curve, run_time=.5).at(t.start),
           grown.animate(run_time=1.1).set_value(1).at(t.start + .2), turn.animate(run_time=2.2).set_value(1).at(t.cue("four bodies")),
           P.FadeIn(said[0], *(n[0] for n in tags), run_time=.5).at(t.cue("the radius")), P.FadeIn(said[1], *(n[1] for n in tags), run_time=.5).at(t.cue("the slices")))
    s.play(view.animate(run_time=3, rate_func=P.linear).set(distance=161))
    return s

# ---------------------------------------------------------------- 6: one litre and a spoon
GLASS = 7.                                                # the litre's own radius: it stands 1000/(49 pi) = 6.5 cm high
def level_table():
    """The height of the water for each amount poured, in ml."""
    z = np.linspace(0, 12, 4801)
    v = math.pi/9*(z**4/4 - 22*z**3/3 + 60*z**2 + 144*z)
    q = np.linspace(0, v[-1], 4001)
    return X.SampledTable(0, v[-1], [float(a) for a in np.interp(q, v, z)])

def pour():
    s = P.Scene(fps=60, background=GROUND, look="vivid")
    view = s.camera
    WIDE = dict(look_at=(10.2, 0, 11.1), distance=64, azimuth=-90*D, elevation=11*D, fov=26*D)
    view.set(bloom=.6, **WIDE)
    open_, poured, brought, tip = P.ValueTracker(P.TAU), P.ValueTracker(0), P.ValueTracker(0), P.ValueTracker(0)
    lit, heat, glazed = P.ValueTracker(1), P.ValueTracker(0), P.ValueTracker(0)
    level = X.sampled(level_table(), poured.value)
    left = X.maximum(1000 - poured.value, 0)/(math.pi*GLASS**2)
    BASE = 15.6
    s.add(shell(open_.value, wet=.3*(1 - glazed.value), glazed=glazed.value, heat=heat.value), bench(light=.15 + .85*lit.value),
          room(.2*lit.value, ceiling=1.).shift((-20, 0, 0)), *evening(on=.05 + .95*lit.value, low=0), fill(.34, "#ffe4cc"))
    stir = P.ValueTracker(0)
    hit = P.ValueTracker(0)                                # where it falls: the jet's place, later the spoon's
    s.add(pool(level, open_.value, stir.value, hit=(0., .55 + .2*hit.value)))
    metal = dict(material=steel(1.1), color="#8f8b86")
    away = P.ValueTracker(1)
    litre = ring(0, GLASS, BASE - .2, BASE + left - X.where(left > .004, 0, .15), tone="blue", stripe=0., lamp=SUN)
    glass = P.Cylinder(GLASS + .15, 7.6, color="#dff1ff", opacity=.13, roughness=.05, casts_shadows=False).shift((0, 0, BASE + 3.8))
    lip = P.Torus(GLASS + .1, .13, color="#e9f6ff", roughness=.1, casts_shadows=False).shift((0, 0, BASE + 7.6))
    floor_ = P.Cylinder(GLASS + .25, .3, **metal).shift((0, 0, BASE - .16))
    tap = P.Cylinder(.55, 1.2, **metal).shift((0, .55, BASE - .9))
    post = P.Cylinder(.32, 27, **metal).shift((-GLASS - 2.6, 3.5, 11.5))         # on the left, where it comes from: on the right it would go through the pot
    arm = P.Line3D((.5 - GLASS, 0, BASE - .3), (-GLASS - 2.6, 3.5, BASE - .3), thickness=.25, **metal)
    stand = P.Group(litre, glass, lip, floor_, tap, post, arm).shift((-34*away.value, 0, 0))
    s.add(stand)
    runs = P.ValueTracker(0)
    low = P.interpolate(BASE - 1.5, level, X.minimum(runs.value, 1))
    high = P.interpolate(BASE - 1.5, level + .02, X.maximum(runs.value - 1, 0))
    stream = jet(high, low - .001)

    say = P.MathTex(r"1\text{ litre}", font_size=76, color=CREAM).move_to(seen(WIDE, (0, -GLASS, BASE + 3.4)))
    amount = P.DecimalNumber(10*X.floor(poured.value/10 + 1e-6), num_decimal_places=0, value_range=(0, 1000), font_size=104, color=BLUE)
    ml = P.Readout(amount, P.MathTex(r"\text{ ml}", font_size=76, color=BLUE)).move_to((1.95, .25, 0), aligned_edge=P.LEFT)
    depth = P.Readout(P.DecimalNumber(level, num_decimal_places=1, value_range=(0, 12), font_size=70, color=CREAM),
                      P.MathTex(r"\text{ cm high}", font_size=62, color=CREAM)).move_to((1.95, -1.15, 0), aligned_edge=P.LEFT)
    should = tex(r"V\approx", rf"{VOLUME:.1f}\text{{ cm}}^3", size=62).move_to((1.95, 1.75, 0), aligned_edge=P.LEFT)
    s.wait(.4)
    # the kiln: the light goes, the clay glows, and it comes out glazed
    s.play(lit.animate(run_time=1.4).set_value(0), heat.animate(run_time=1.8).set_value(1), run_time=2)
    a = s.narrate("glazed", "Back to the pot: fired, glazed, and open to our eyes. It should hold a thousand and five.", **VOICE)
    s.play(a, glazed.animate(run_time=.8).set_value(1).at(a.start), heat.animate(run_time=1.5).set_value(0).at(a.cue("fired")),
           lit.animate(run_time=1.8).set_value(1).at(a.cue("glazed") - .2), open_.animate(run_time=2).set_value(P.PI).at(a.cue("open")),
           P.FadeIn(should, run_time=.6).at(a.cue("it should hold")))
    s.wait(.4)
    b = s.narrate("pouring", "Here is one litre. See how it climbs: slowly through the belly, where a slice is wide. Each new film of water is one of our discs.", **VOICE)
    neck = s.narrate("neck", "And now, in the neck, it goes faster.", **VOICE)
    s.add(stream)
    flow = poured.animate(run_time=15, rate_func=P.linear).set_value(1000).at(b.cue("see how") + .6)
    noise(s, "pour_pour", flow.start)
    s.play(b, neck.at(flow.start + 11.6), away.animate(run_time=1.6, rate_func=P.rate_functions.ease_out_cubic).set_value(0).at(b.start), P.FadeIn(say, run_time=.5).at(b.start + 1.5),
           P.FadeIn(ml, depth, run_time=.5).at(b.cue("see how")),
           runs.animate(run_time=.35, rate_func=P.linear).set_value(1).at(flow.start - .3), flow, stir.animate(run_time=.4).set_value(1).at(flow.start),
           runs.animate(run_time=.4, rate_func=P.linear).set_value(2).at(flow.end), stir.animate(run_time=2.5).set_value(0).at(flow.end + .2),
           P.FadeOut(say, run_time=.6).at(flow.start + 3))

    # the empty vessel leaves, the pot closes, and one looks at its rim
    RIM = dict(look_at=(0, 3.4, 12.5), distance=64, elevation=20*D, fov=4.8*D)
    c = s.narrate("short", "And there the litre ends. The water stands one millimetre below the rim.", **VOICE)
    going = away.animate(run_time=1.5, rate_func=P.rate_functions.ease_in_cubic).set_value(1).at(c.cue("the water") - .7)
    dry = P.VGroup(*(P.Line(view.project((x0, 3.98, z)), view.project((x1, 3.98, z)), color=CREAM, stroke_width=5) for z in (11.894, 12.0) for x0, x1 in ((-.32, .32),)),
                   P.Line(view.project((0, 3.98, 12.0)), view.project((0, 3.98, 12.75)), color=CREAM, stroke_width=4))
    mm = view.label(P.MathTex(r"1\text{ mm}", font_size=66, color=CREAM), at=(0, 3.98, 12.78), side=P.UP)
    s.remove(stream)
    s.play(c, going, P.FadeOut(should, ml, depth, run_time=.5).at(going.start), open_.animate(run_time=1.8).set_value(P.TAU).at(going.start + .2),
           view.animate(run_time=2.6).set(**RIM).at(going.start + .4), P.FadeIn(dry, mm, run_time=.5).at(c.cue("one millimetre") + .4))
    s.remove(stand)
    s.wait(1.4)
    # the spoon comes from the right, and turns about its handle until it is empty
    SY, SZ = 2.6, 13.5
    tool = spoon(1 - tip.value).rotate(74*D*tip.value, axis=P.RIGHT, about_point=(0, -BROAD, 0)).shift((13*(1 - brought.value), SY, SZ))
    s.add(tool)
    d = s.narrate("spoon", "One teaspoon.", **VOICE)
    s.add_sound("sounds/spoon_tail.wav", at=d.start)       # the take ends in a cut-off breath; this is that breath turned over (tools/tail.py)
    s.play(d, P.FadeOut(dry, mm, run_time=.4), brought.animate(run_time=1.6).set_value(1))
    # the water gathers at the lip, goes over it, falls, and its last piece falls after it
    head, tail = P.ValueTracker(0), P.ValueTracker(0)
    s.add(spill(SY - BROAD, SZ, SZ - 11.9, head.value, tail.value))
    pouring = tip.animate(run_time=1.8).set_value(1)
    s.play(pouring, hit.animate(run_time=0).set_value(1), head.animate(run_time=.3, rate_func=P.rate_functions.ease_in_quad).set_value(1).at(pouring.start + .65),
           tail.animate(run_time=.35, rate_func=P.rate_functions.ease_in_quad).set_value(1).at(pouring.start + 1.9),
           stir.animate(run_time=.3).set_value(.5).at(pouring.start + .9), poured.animate(run_time=1.3).set_value(1005).at(pouring.start + .9))
    s.play(stir.animate(run_time=2.5).set_value(0), brought.animate(run_time=1.2, rate_func=P.rate_functions.ease_in_sine).set_value(0), view.animate(run_time=3).set(look_at=(0, 1.2, 12.1), fov=6*D, elevation=17*D))
    e = s.narrate("brim", "Full to the brim.", **VOICE)
    s.play(e)
    s.wait(1.6)
    return s

# ---------------------------------------------------------------- 7: the next curve
def another():
    s = P.Scene(fps=60, background=GROUND, look="vivid")
    view = s.camera
    view.set(bloom=.6, **SHOT)
    shapes = [f, lambda z: 2.4 + 4.6*X.sqrt((z + .02)/12), lambda z: 1.7 + 3.9/(1 + X.exp((z - 6.4)/.75)), lambda z: 4.1 + .7*X.sin(z*math.pi/12)]
    share = [P.ValueTracker(1), *(P.ValueTracker(0) for _ in shapes[1:])]
    r = lambda z: sum(w.value*q(z) for w, q in zip(share, shapes))
    day, wet = P.ValueTracker(.3), P.ValueTracker(.8)
    clip = s.video("wheel/hands-return", HANDS_RETURN, duration_s=8, first=BEFORE, last=HANDS, **CLIP)
    way = run_out(X.time(since=clip))                      # 0 where the clip begins, however long the words before it take: its first picture is this one
    s.add(vessel(r, skin(wet=wet.value, turned=-way/P.TAU)), wheel(way, light=.25 + .7*day.value), table(day.value), room(day.value), *daylight())
    rim = lambda v: outside(r, v)
    edge = P.Curve3D(lambda v: (-rim(v)[0] - .08, 0, rim(v)[1]), t_range=(1.2, 3.5), color=GOLD, thickness=.13, casts_shadows=False)
    s.add(edge)
    form = tex("V", "=", r"\int_a^b", r"\pi\,", "r^2", r"\,dy", size=76, c4=GOLD, c5=MINT).move_to((3.95, 1.1, 0))
    def to(k):
        return [w.animate(run_time=1.5).set_value(1. if i == k else 0.) for i, w in enumerate(share)]
    a = s.narrate("another", "Another curve would be another pot. You'd know what to do: find the line it turns about, measure the radius from there, and add up the slices "
                  "along it.", **VOICE)
    s.wait(.6)
    s.play(a, view.animate(run_time=3).set(look_at=(5.6, 0, 5.2)).at(a.start), *(q.at(a.cue("another curve")) for q in to(1)), *(q.at(a.cue("you'd know")) for q in to(2)), *(q.at(a.cue("measure")) for q in to(3)),
           P.FadeIn(form, run_time=.6).at(a.cue("find the line")),
           P.Indicate(form[4], color=GOLD, run_time=1).at(a.cue("radius")), P.Indicate(form[5], color=MINT, run_time=1).at(a.cue("add up") + .4))
    s.wait(.2)
    s.play(*to(0), view.animate(run_time=1.6).set(look_at=SHOT["look_at"]), P.FadeOut(form, edge, run_time=.8), day.animate(run_time=1.6).set_value(1), wet.animate(run_time=1.6).set_value(1))
    s.wait(.1)
    b = s.narrate("last", "The hands hold still. The clay goes round. And one curve says how much there is room for.", **VOICE)
    # The words begin when the hands rest, and need longer than the clip has: what is seen from its start on is made of it and of the
    # opening's clip, which begins with this one's last picture (tools/come.py).
    come = P.VideoMobject("plates/hands_come.mov", width=128/9, sound=False)
    s.play(clip, P.FadeIn(come, run_time=1/60).at(clip.start), b.at(clip.start + 4.9))
    s.wait(.8)
    return s

def dark():                                                 # the last chord rings out
    s = P.Scene(fps=60, background="#000")
    s.wait(4)
    return s

film = P.Film(P.FadeThrough("#000", 1.), hands, P.Shot(slice_, name="slice"), stacks, cone, sides, P.Dissolve(.8), pour, P.Dissolve(.8), another, P.FadeThrough("#000", 2.4), dark,
              music="sounds/fx/bed.wav")                        # the room and the piano, for the whole film (tools/sound.py)
if __name__ == "__main__":
    P.run(film)
