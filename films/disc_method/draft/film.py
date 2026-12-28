"""What a Curve Can Hold: volumes of revolution by discs.

One pot goes through the film. Its inside is r = f(x), x the height over the floor in cm (`look.square`), and all numbers that are
shown are worked out from it here.
"""
from look import *

BLUE, ROSE = "#6fc3ff", "#ffa9bb"                     # the plates' colours, as writing
LYING = dict(distance=110, azimuth=-90*D, elevation=20*D, fov=9.6*D, roll=-90*D)
START = (-.4, 0, 11.4)                                 # where the lying pot is looked at: it stands left, writing has the right
ASIDE = (-.4, 0, 13.3)                                 # the same, with more room for writing
S = 8/(2*110*math.tan(4.8*D))                          # of that camera: what a centimetre is in the frame, looking square at the axis
NEAR = dict(look_at=(6.6, 0, 5.4), distance=64, azimuth=-90*D, elevation=20*D, fov=17*D)
DARK, DRY = .16, .3                                    # of the room's light, and of the clay's wetness, once the mathematics begins
PLATES = (12, 24, 48, 96)
VOLUME = 320*math.pi

def square_on(z, r, look=START):
    """Where the lying pot's height z and radius r are in the frame, seen square on."""
    return np.array(((z - look[2])*S, (r + look[0])*S, 0))

def tex(*parts, size=44, **colors):
    """An equation whose parts named in `colors` by number, c2=GOLD, have that colour."""
    m = P.MathTex(*parts, font_size=size, color=CREAM)
    for name, color in colors.items():
        m[int(name[1:])].set_color(color)
    return m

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

def pot_curve(**kw):
    return P.Curve3D(lambda t: (-f(t), -.05, t), t_range=(0, 12), color=GOLD, thickness=.08, casts_shadows=False, **kw)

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
SPIN = .65                                             # radians a second, as the filmed wheel goes at its end

# ---------------------------------------------------------------- 1: a pot is one curve, turned
def hands():
    s = P.Scene(fps=60, background=GROUND, look="vivid")
    view = s.camera
    view.set(bloom=.6, **SHOT)
    way, open_, day, wet, stands = P.ValueTracker(-SPIN*9), P.ValueTracker(P.TAU), P.ValueTracker(1), P.ValueTracker(1), P.ValueTracker(1)
    clay_ = skin(wet=wet.value)
    s.add(shell(open_.value, clay_).rotate(way.value, about_point=P.ORIGIN), wheel(way.value, light=.25 + .7*day.value, stands=stands.value),
          table(day.value), room(day.value), *daylight())
    clip = s.video("wheel/hands-leave", HANDS_LEAVE, duration_s=8,
                   first="sha256:75954a4cf9ef3962bfa872c8ad4ecf5979b666c360fa245aed3594710e76c354", last=True)
    s.add_sound("sounds/wheel.wav", at=0, gain=-26)
    title = P.Text("What a Curve Can Hold", font_size=60, color=CREAM, shadow=P.Shadow(color="#000000", opacity=.8, blur=.25, offset=(0, -.04)))
    title.move_to((-6.5 + title.width/2, -3.2, 0))
    v = s.narrate("hands", "Look at the hands. They hardly move. It is the clay that moves: every turn of the wheel brings the whole wall past them.", **VOICE)
    s.play(clip, v.at(clip.start + 2.2), P.Succession(P.Wait(.6), P.FadeIn(title, run_time=.8), P.Wait(3.4), P.FadeOut(title, run_time=.8)),
           way.animate(run_time=4, rate_func=P.linear).set_value(-SPIN*5).at(clip.end))

    z0 = 7.
    R = outer(z0) + .06
    turned = lambda a: (R*X.cos(a), R*X.sin(a), z0)
    on = -110*D + way.value
    dot = P.Sphere(radius=.24, color=GOLD, glow=P.Glow(white=.5, size=.6, strength=.7), casts_shadows=False).move_to(turned(on))
    round_ = P.Curve3D(lambda t: (R*X.cos(t), R*X.sin(t), z0), t_range=(-110*D - SPIN*5, 250*D - SPIN*5), color=GOLD, thickness=.05, casts_shadows=False)
    top, low = (0, 0, 15.2), (0, 0, -1)
    axis = P.DashedVMobject(P.Line(view.project(low), view.project(top), color=CREAM, stroke_width=4), num_dashes=26)
    arm = P.Line(view.project((0, 0, z0)), view.project(turned(on)), color=GOLD, stroke_width=7)
    w = s.narrate("curve", "A point on that wall keeps its height, and it keeps its distance from the middle line, the axis. So take the whole pot away, "
                  "but for one curve.", **VOICE)
    s.play(w, day.animate(run_time=3).set_value(DARK).at(w.cue("a point")), wet.animate(run_time=4).set_value(DRY).at(w.cue("a point")),
           way.animate(run_time=(3, 14), rate_func=P.rate_functions.ease_out_sine).set_value(0).at(w.cue("a point")).until(w.cue("take")),
           P.FadeIn(dot, run_time=.4).at(w.cue("a point")), P.Create(round_, run_time=1.8).at(w.cue("keeps its height")),
           P.FadeIn(axis, arm, run_time=.6).at(w.cue("distance")),
           P.FadeOut(dot, round_, arm, run_time=.5).at(w.cue("take") - .2),
           stands.animate(run_time=2.4).set_value(0).at(w.cue("take") + .2),
           open_.animate(run_time=2.6).set_value(0).at(w.cue("take") + .2))
    first = pot_curve()
    lead = pot_curve().rotate(-open_.value, about_point=P.ORIGIN)
    s.play(P.FadeIn(first, run_time=.8))
    s.add(lead)
    s.wait(.8)
    u = s.narrate("back", "Turn that curve once about the axis, and the pot is back.", **VOICE)
    s.play(u, open_.animate(run_time=3.2).set_value(P.TAU).at(u.cue("turn") + .3), stands.animate(run_time=2.4).set_value(1).at(u.cue("turn") + .8))
    s.play(P.FadeOut(first, lead, axis, run_time=.4))
    s.wait(.3)
    q = s.narrate("ask", "And now a plain question. How much does it hold?", **VOICE)
    s.play(q)
    s.wait(1.2)
    widths = []
    for z in (11., 3.6, 1.):
        r = fn(z)
        a, b = view.project((-r, 0, z)), view.project((r, 0, z))
        bar = P.VGroup(P.Line(a, b, color=GOLD, stroke_width=7),
                       *(P.Line((e[0], e[1] - .13, 0), (e[0], e[1] + .13, 0), color=GOLD, stroke_width=6) for e in (a, b)))
        number = P.MathTex(rf"{2*r:.1f}\text{{ cm}}", font_size=44, color=GOLD).next_to(bar, P.RIGHT, buff=.45)
        widths.append((bar, number))
    e = s.narrate("width", "A box would be easy: multiply. But which width should we take here? This pot has another one at every height.", **VOICE)
    s.play(e, *(P.FadeIn(*pair, run_time=.5).at(e.cue(word)) for pair, word in zip(widths, ("which width", "another", "height"))))
    s.wait(.8)
    s.play(P.FadeOut(*(m for pair in widths for m in pair)), run_time=.5)
    return s

# ---------------------------------------------------------------- 2: a slice is a disc
def slice_():
    s = P.Scene(fps=60, background=GROUND, look="vivid")
    view = s.camera
    view.set(bloom=.6, **SHOT)
    open_, day, light, drop = P.ValueTracker(P.TAU), P.ValueTracker(DARK), P.ValueTracker(.25 + .7*DARK), P.ValueTracker(0)
    base = P.Group(wheel(0., light=light.value), table(day.value)).shift((0, 0, -drop.value))
    s.add(shell(open_.value, skin(wet=DRY)), base, room(day.value), *daylight())
    Z, r6, r7 = 6., fn(6), fn(7)
    h, gone, swept, small = P.ValueTracker(.05), P.ValueTracker(0), P.ValueTracker(0), P.ValueTracker(0)

    a = s.narrate("thin-slice", "So don't measure the pot. Measure a slice of it, so thin that the width hardly has time to change.", **VOICE)
    s.play(a, open_.animate(run_time=2.4).set_value(P.PI).at(a.cue("measure a slice") - .6), view.animate(run_time=2.6).set(**NEAR).at(a.cue("measure a slice") - .6))
    s.wait(.4)

    spot = lambda r, w, z=Z: (r*X.cos(P.PI + w), r*X.sin(P.PI + w), z)
    dot = P.Sphere(radius=.22, color=GOLD, glow=P.Glow(white=.5, size=.5, strength=.6), casts_shadows=False).move_to(spot(r6, gone.value*P.TAU))
    trail = P.Curve3D(lambda t: spot(r6, t*gone.value*P.TAU), t_range=(0, 1), color=GOLD, thickness=.06, casts_shadows=False, samples=96)
    arm = P.Line3D((0, 0, Z + h.value + .06), spot(r6, swept.value*P.TAU, Z + h.value + .06), thickness=.09, color=GOLD, casts_shadows=False)
    axis = rod((0, 0, -.8), (0, 0, 15), CREAM, .035)
    plate = ring(0, r6, Z, Z + h.value, tone="blue", stripe=0., start=P.PI, turn=X.maximum(swept.value, 1e-4))
    b = s.narrate("disc", "What shape is it? One point of the wall, going round, stays at one distance from the axis. That draws a circle. And all that lies "
                  "between that point and the axis goes round with it, and fills the circle in. The slice is a disc.", **VOICE)
    s.add(trail)
    s.play(b, P.FadeIn(dot, run_time=.4).at(b.cue("one point")), P.FadeIn(axis, run_time=.5).at(b.cue("the axis")),
           gone.animate(run_time=(2, 9), rate_func=P.smooth).set_value(1).at(b.cue("going round")).until(b.cue("circle")),
           P.Add(arm, plate).at(b.cue("all that lies")),
           swept.animate(run_time=(2, 9), rate_func=P.smooth).set_value(1).at(b.cue("all that lies") + .3).until(b.cue("fills") + .8),
           P.FadeOut(dot, run_time=.4).at(b.cue("the slice is")))
    room_ = P.Area(.9, -3.2, 6.5, 3.0)
    area = tex(r"\text{area}", "=", r"\pi", "r^2", size=50, c3=GOLD)
    vol = tex(r"\text{volume}", "=", r"\pi", "r^2", r"\cdot", r"\text{thickness}", size=50, c3=GOLD, c5=MINT)
    num = tex("=", r"\pi", r"\cdot 32", r"\cdot 1", size=50, c2=GOLD, c3=MINT)
    res = tex(r"\approx", rf"{32*math.pi:.1f}", r"\text{ cm}^3", size=50)
    column(room_, area, vol, num, res, gap=.5)
    for m in (num, res):
        m.shift((vol[1].get_center()[0] - m[0].get_center()[0])*P.RIGHT)
    r_ = view.label(P.MathTex("r", font_size=60, color=GOLD), at=(-r6/2, 0, Z + 1.1), side=P.UP)
    thick = bracket((r6 + .5, -.1, Z), (r6 + .5, -.1, Z + 1), ends=.3)
    one = view.label(P.MathTex(r"1\text{ cm}", font_size=44, color=MINT), at=(r6 + .9, 0, Z + .5), side=P.RIGHT)
    c = s.narrate("area", "Its area is pi r squared. Give it a thickness, and you have a volume: pi r squared, times the thickness. Six centimetres up, r "
                  "squared is thirty-two. One centimetre thick, that slice is about a hundred cubic centimetres.", **VOICE)
    s.play(c, P.FadeIn(r_, run_time=.5).at(c.cue("area")), P.FadeIn(area, run_time=.6).at(c.cue("pi r squared", 1)),
           h.animate(run_time=1.6).set_value(1).at(c.cue("give it")), P.FadeIn(*thick, one, run_time=.5).at(c.cue("give it") + 1.),
           P.FadeIn(vol, run_time=.6).at(c.cue("pi r squared", 2)), P.FadeIn(num[:3], run_time=.5).at(c.cue("thirty-two")),
           P.FadeIn(num[3], run_time=.5).at(c.cue("one centimetre thick")), P.FadeIn(res, run_time=.5).at(c.cue("about a hundred")))
    s.wait(.5)
    s.play(P.FadeOut(area, vol, num, res, r_, *thick, one, axis), run_time=.5)

    # the wall leans, the plate's edge doesn't: close up
    inner = ring(0, r7, Z, Z + 1, tone="blue", stripe=0.)
    over = ring(r7, r6, Z, Z + 1, tone="rose", stripe=0.)
    curve = pot_curve()
    s.add(curve)
    s.remove(arm, trail)
    big = tex(rf"\text{{radius from below: }}{32*math.pi:.1f}\text{{ cm}}^3", size=50, c0=ROSE).move_to((2.6, 3.0, 0))
    little = tex(rf"\text{{radius from above: }}{math.pi*r7*r7:.1f}\text{{ cm}}^3", size=50, c0=BLUE).move_to((2.6, -3.1, 0))
    d = s.narrate("lean", "About: the wall leans, and a disc's edge is straight. Take the radius from below, and the disc is a little too large. From above, "
                  "a little too small. We owe something here.", **VOICE)
    s.play(d, view.animate(run_time=2.2).set(look_at=(-4.4, 0, 6.5), distance=64, elevation=5*D, fov=3.4*D).at(d.cue("about")),
           P.FadeIn(big, run_time=.5).at(d.cue("from below")),
           P.Add(inner, over).at(d.cue("from above")), plate.animate(run_time=0).shift((0, 0, -60)).at(d.cue("from above")),
           P.FadeIn(little, run_time=.5).at(d.cue("from above") + .2))
    s.wait(1)
    s.play(P.FadeOut(big, little), run_time=.4)

    # tip your head: the axis lies down and the wall is a graph
    e = s.narrate("tip", "Now tip your head to the side.", **VOICE)
    s.play(e, view.animate(run_time=3.4).set(look_at=START, **(LYING | dict(elevation=0*D))).at(e.cue("now") + .3),
           drop.animate(run_time=2.6).set_value(45).at(e.cue("now") + .5), day.animate(run_time=2).set_value(0).at(e.cue("now") + .5),
           light.animate(run_time=2.).set_value(0).at(e.cue("now") + .5))
    s.remove(over)
    x_axis = P.Arrow(square_on(-1.4, 0), square_on(14.6, 0), buff=0, color=CREAM, stroke_width=4, max_tip_length_to_length_ratio=.03)
    ticks = [P.VGroup(P.Line(square_on(z, .18), square_on(z, -.18), color=CREAM, stroke_width=4),
                      P.MathTex(str(z), font_size=36, color=CREAM).move_to(square_on(z, -.62))) for z in (0, 3, 6, 9, 12)]
    x_name = P.MathTex(r"x\text{ (cm)}", font_size=42, color=CREAM).move_to(square_on(14.9, -.8))
    f_name = P.MathTex("y=f(x)", font_size=48, color=GOLD).move_to(square_on(10.8, 6.3))
    up = P.Line(square_on(6, 0), square_on(6, r6), color=GOLD, stroke_width=8)
    up_name = P.MathTex("f(x)", font_size=44, color=GOLD).next_to(up, P.LEFT, buff=.16)
    way = P.VGroup(P.Line(square_on(6, 6.75), square_on(7, 6.75), color=MINT, stroke_width=7),
                   *(P.Line(square_on(z, 6.5), square_on(z, 7.), color=MINT, stroke_width=5) for z in (6, 7)))
    way_name = P.MathTex("dx", font_size=44, color=MINT).next_to(way, P.UP, buff=.12)
    form = tex(r"\pi", "f(x)^2", r"\,dx", size=66, c1=GOLD, c2=MINT)
    said = tex(r"\text{one slice} =", size=46)
    P.Group(said, form).arrange(P.DOWN, buff=.3, aligned_edge=P.LEFT).move_to((4.4, 2.1, 0))
    g = s.narrate("graph", "The axis is an x-axis. The wall is the graph of a function, and its height over the axis is the radius. A slice at x has the volume "
                  "pi, times f of x squared, times dx: a small step along the axis.", **VOICE)
    s.play(g, P.GrowArrow(x_axis, run_time=1).at(g.cue("axis", 1)), P.FadeIn(*ticks, x_name, run_time=.6).at(g.cue("x-axis")),
           P.FadeIn(f_name, run_time=.6).at(g.cue("graph")), P.FadeIn(up, up_name, run_time=.6).at(g.cue("height")),
           P.FadeIn(said, run_time=.5).at(g.cue("a slice at")), P.FadeIn(form[0], run_time=.4).at(g.cue("pi")),
           P.FadeIn(form[1], run_time=.4).at(g.cue("f of x")), P.FadeIn(form[2], way, way_name, run_time=.5).at(g.cue("times dx")))
    s.wait(1.4)
    s.play(P.FadeOut(x_axis, *ticks, x_name, f_name, up, up_name, way, way_name, said, form), run_time=.6)
    s.play(view.animate(run_time=1.2).set(elevation=20*D), inner.animate(run_time=1).scale(.001, about_point=(0, 0, 6.5)))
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
    view.set(look_at=START, bloom=.6, **LYING)
    s.add(*daylight())
    small, large = {}, {}
    for n in PLATES:
        small[n], large[n] = radii(n)

    wall = P.ValueTracker(P.PI)
    curve = pot_curve()
    far = P.ValueTracker(1)
    axis = P.Line3D((0, 0, -3 - 27*far.value), (0, 0, 13.4 + 27*far.value), thickness=.035, color=CREAM, casts_shadows=False)
    wall_ = shell(wall.value, skin(wet=DRY))
    s.add(wall_, curve)
    s.play(P.FadeIn(axis), run_time=.4)

    came, cover, thin = P.ValueTracker(0), P.ValueTracker(0), {n: P.ValueTracker(0) for n in PLATES[1:]}
    on = {n: P.ValueTracker(0) for n in PLATES}
    blue = {12: stack(small[12], 0, 12, fill=came.value*on[12].value)}
    for a, n in zip(PLATES, PLATES[1:]):
        blue[n] = stack(small[n], 0, 12, before=np.repeat(small[a], 2), mix=thin[n].value, fill=n*on[n].value)
    rose = stack(large[12], .0, 12, tone="rose", fill=cover.value, gap=.03)
    s.add(*blue.values(), rose)
    on[12].set_value(1)

    # the rings: from floor to belly to the left, from belly to neck to the right, the lip's own at the end
    slide, off, h = P.ValueTracker(0), P.ValueTracker(0), P.ValueTracker(1)
    HOME = [0]*4 + [10]*7 + [11]
    AWAY = [-4.6]*4 + [6.4]*7 + [10.]*1
    rings = [ring(small[12][k], large[12][k], z, z + h.value*.98, k)
             for k in range(12) for z in [k + (HOME[k] - k)*slide.value + AWAY[k]*off.value]]

    # the numbers, on a line from 900 to 1100 cm3
    line = P.NumberLine((900, 1100, 50), length=11.4, color=DIM, include_numbers=True, font_size=30).move_to((0, -3.1, 0))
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
        dot = P.Dot(at, radius=.1, color=color)
        stem = P.Line(at, (at[0], at[1] + .42, 0), color=color, stroke_width=5)
        num = P.DecimalNumber(v, num_decimal_places=0, value_range=(900, 1100), font_size=40, color=color)
        num.move_to((at[0] + side*.72, at[1] + .5, 0))
        return P.VGroup(stem, dot), num
    met = P.ValueTracker(0)                    # 1 when the two have met at the volume
    near = lambda v: v + (VOLUME - v)*met.value
    (lo, lo_n), (hi, hi_n) = mark(near(in_), BLUE, -1), mark(near(out_), ROSE, 1)
    between = P.Line(line.n2p(near(in_)), line.n2p(near(out_)), color=ROSE, stroke_width=12, stroke_opacity=.55)
    run = P.DecimalNumber(X.sampled(tabled(np.cumsum([0, *(math.pi*r*r for r in small[12])])), came.value), num_decimal_places=0,
                          value_range=(0, 1000), font_size=64, color=BLUE)
    count = P.Readout(run, P.MathTex(r"\text{ cm}^3", font_size=48, color=BLUE)).move_to((4.2, 1.2, 0))
    slices = P.Text("12 slices, 1 cm each", font_size=34, color=DIM).move_to((4.2, 2.2, 0))

    a = s.narrate("fit", "Now fill the pot. First only with discs that fit: twelve of them, one centimetre each. Together, nine hundred and "
                  "thirty-two cubic centimetres. So it holds more than that.", **VOICE)
    fills = came.animate(run_time=3.6, rate_func=P.linear).set_value(12).at(a.cue("twelve"))
    s.play(a, fills,
           P.FadeIn(slices, count, run_time=.5).at(a.cue("twelve")))
    for k in range(12):
        s.add_sound("sounds/tick.wav", at=fills.start + (k + .4)*.3, gain=-22)
    s.play(P.FadeOut(count, slices), P.FadeIn(line, lo, lo_n), view.animate.set(look_at=(1.6, 0, 7.6)), run_time=1)
    b = s.narrate("cover", "Then with the smallest discs that cover the wall. One thousand and seventy-four. It holds less than that. The answer "
                  "lies between the two, somewhere in this gap.", **VOICE)
    s.play(b, wall.animate(run_time=1.6).set_value(0).at(b.cue("smallest")),
           cover.animate(run_time=(1.5, 5), rate_func=P.linear).set_value(12).at(b.cue("cover")).until(b.cue("one thousand")),
           P.FadeIn(hi, hi_n, run_time=.5).at(b.cue("one thousand")), P.FadeIn(between, run_time=.6).at(b.cue("answer")))
    s.wait(.5)
    cover.set_value(0)
    s.add(*rings)
    c = s.narrate("rings", "And what is the gap? Rings, one round each disc. Slide them along the axis. From the floor to the belly, each begins "
                  "where the last one ended: together they fill one flat ring. From the belly to the neck, another. And a thin one at the lip. "
                  "Three rings, each one slice thick. That's all the gap there is.", **VOICE)
    nest = slide.animate(run_time=(2, 5)).set_value(1).at(c.cue("slide")).until(c.cue("each begins"))
    s.add_sound("sounds/clack.wav", at=nest.end - .25, gain=-22)
    s.play(c, nest,
           off.animate(run_time=1.6).set_value(1).at(c.cue("three rings")))
    d = s.narrate("thin", "Now cut thinner. Twenty-four slices. The rings are half as thick, and the gap is half as wide. Forty-eight. Half again. "
                  "Ninety-six. And so on, as long as you like: it always comes out as three rings, one slice thick.", **VOICE)
    plays, was = [], 12
    for n, word in zip(PLATES[1:], ("twenty-four", "forty-eight", "ninety-six")):
        at = d.cue(word)
        plays += [on[was].animate(run_time=0).set_value(0).at(at), on[n].animate(run_time=0).set_value(1).at(at),
                  thin[n].animate(run_time=1.4).set_value(1).at(at), h.animate(run_time=1.4).set_value(12/n).at(at)]
        was = n
    s.play(d, *plays)
    s.wait(.8)
    body_on = P.ValueTracker(0)
    body = whole(f, 0, 12, on=body_on.value)
    s.add(body)
    V = P.MathTex("V", font_size=60, color=CREAM).move_to(line.n2p(VOLUME) + np.array((0, .72, 0)))
    integral = tex("V", "=", r"\int_0^{12}", r"\pi\,", "f(x)^2", r"\,dx", size=66, c4=GOLD, c5=MINT).move_to((3.7, 1.9, 0))
    e = s.narrate("integral", "So the gap closes, and what we owed is paid: one number is left between the two. That number is the volume. It has a sign you know: "
                  "the integral, from zero to twelve, of pi, f of x squared, dx.", **VOICE)
    s.play(e, h.animate(run_time=2).set_value(.004).at(e.cue("closes")), met.animate(run_time=2).set_value(1).at(e.cue("closes")),
           P.FadeOut(lo_n, hi_n, between, run_time=.8).at(e.cue("closes")),
           on[96].animate(run_time=0).set_value(0).at(e.cue("one number")), body_on.animate(run_time=0).set_value(1).at(e.cue("one number")),
           P.FadeIn(V, run_time=.5).at(e.cue("the volume")),
           off.animate(run_time=1.6).set_value(6).at(e.cue("one number")),
           view.animate(run_time=1.8).set(look_at=ASIDE).at(e.cue("it has a sign") - .6),
           far.animate(run_time=1.8).set_value(0).at(e.cue("it has a sign") - .6),
           P.FadeOut(line, lo, hi, V, run_time=.8).at(e.cue("it has a sign") - .3),
           P.FadeIn(integral[:2], run_time=.5).at(e.cue("sign")), P.FadeIn(integral[2], run_time=.5).at(e.cue("integral")),
           P.FadeIn(integral[3:5], run_time=.5).at(e.cue("pi")), P.FadeIn(integral[5], run_time=.5).at(e.cue("dx")),
           wall.animate(run_time=1).set_value(1e-4).at(e.cue("dx")))
    s.wait(1.4)
    s.play(P.FadeOut(integral), run_time=.5)
    return s

# ---------------------------------------------------------------- 4: the cone, and the pot's number
def cone():
    s = P.Scene(fps=60, background=GROUND, look="vivid")
    view = s.camera
    view.set(look_at=ASIDE, bloom=.6, **LYING)
    s.add(*daylight())
    bend = P.ValueTracker(0)                               # 0: the pot's wall, 1: the straight line y = x/2
    r = lambda t: f(t)*(1 - bend.value) + t/2*bend.value
    curve = P.Curve3D(lambda t: (-r(t), -.05, t), t_range=(0, 12), color=GOLD, thickness=.08, casts_shadows=False)
    axis = P.Line3D((0, 0, -3), (0, 0, 13.4), thickness=.035, color=CREAM, casts_shadows=False)
    solid = P.ValueTracker(1)
    s.add(whole(r, 0, 12, on=solid.value), curve, axis)
    work = P.Area(.95, -3.3, 6.5, 3.3)
    at = lambda z, r: view.project((-r, 0, z))
    line_name = view.label(P.MathTex(r"y=\tfrac{x}{2}", font_size=54, color=GOLD), at=(-3.6, 0, 6.2), side=P.UL)
    a = s.narrate("straight", "Can we trust it? Try it on something whose volume you know. Let the wall go straight. That is a cone: at each x the radius is x "
                  "over two.", **VOICE)
    s.play(a, bend.animate(run_time=2.4).set_value(1).at(a.cue("let the wall")), P.FadeIn(line_name, run_time=.5).at(a.cue("x over")))
    one = tex("V", "=", r"\int_0^{12}\pi", r"\left(\tfrac{x}{2}\right)^{2}", r"dx", size=54, c3=GOLD, c4=MINT)
    two = tex("=", r"\frac{\pi}{4}", r"\left[\frac{x^3}{3}\right]_0^{12}", size=54)
    three = tex("=", r"144\,\pi", size=54)
    four = tex(r"\tfrac{1}{3}", r"\cdot\text{base}\cdot\text{height}", size=48)
    five = tex("=", r"\tfrac{1}{3}", r"\cdot\pi\,6^2\cdot 12", r"=144\,\pi", size=48)
    column(work, one, two, three, four, five, gap=.36)
    for m in (two, three):
        m.shift((one[1].get_center()[0] - m[0].get_center()[0])*P.RIGHT)
    b = s.narrate("third", "Pi, times x over two squared, dx. x squared becomes x cubed over three. From zero to twelve, that is a hundred and forty-four pi. And one "
                  "third of base times height? A hundred and forty-four pi. So that is where the third in the cone comes from: you integrated x squared.", **VOICE)
    ring3 = P.SurroundingRectangle(two[2], buff=.1, color=CREAM, corner_radius=.1, stroke_width=4)
    ringed = P.SurroundingRectangle(four[0], buff=.1, color=CREAM, corner_radius=.1, stroke_width=4)
    s.play(b, P.FadeIn(one, run_time=.7).at(b.cue("pi", 1)), P.FadeIn(two, run_time=.6).at(b.cue("becomes")), P.FadeIn(three, run_time=.5).at(b.cue("a hundred", 1)),
           P.FadeIn(four, run_time=.5).at(b.cue("one third")), P.FadeIn(five, run_time=.5).at(b.cue("a hundred", 2)),
           P.Create(ring3, run_time=.7).at(b.cue("that is where")), P.Create(ringed, run_time=.7).at(b.cue("that is where") + .5))
    s.wait(1.2)
    s.play(P.FadeOut(one, two, three, four, five, ring3, ringed, line_name), run_time=.5)

    law = tex("f(x)", "=", r"\tfrac{1}{3}\sqrt{x^3-22x^2+120x+144}", size=44, c0=GOLD, c2=GOLD)
    v1 = tex("V", "=", r"\int_0^{12}", r"\pi\,", "f(x)^2", r"\,dx", size=50, c4=GOLD, c5=MINT)
    v2 = tex("=", r"\tfrac{\pi}{9}\int_0^{12}", r"\left(x^3-22x^2+120x+144\right)", r"\,dx", size=41, c2=GOLD, c3=MINT)
    v3 = tex("=", r"\tfrac{\pi}{9}", r"\left[\tfrac{x^4}{4}-\tfrac{22x^3}{3}+60x^2+144x\right]_0^{12}", size=44)
    v4 = tex("=", r"\tfrac{\pi}{9}\cdot 2880", "=", r"320\,\pi", size=50)
    column(P.Area(-.35, -3.3, 6.5, 3.3), law, v1, v2, v3, v4, gap=.4)
    c = s.narrate("wild", "Now bend it back. The inside of our pot follows this curve, in centimetres. It looks wild. But the volume asks for the radius squared, and "
                  "the root is gone. What stays is powers of x, one by one. Two thousand eight hundred and eighty, over nine. Three hundred and twenty pi.", **VOICE)
    s.play(c, bend.animate(run_time=2).set_value(0).at(c.cue("bend it")),
           view.animate(run_time=2).set(look_at=(-.4, 0, 15.5), distance=130).at(c.cue("bend it")), P.FadeIn(law, run_time=.6).at(c.cue("follows")),
           P.FadeIn(v1, run_time=.6).at(c.cue("the volume")), P.FadeIn(v2, run_time=.6).at(c.cue("the root")), P.FadeIn(v3, run_time=.6).at(c.cue("powers")),
           P.FadeIn(v4[:2], run_time=.5).at(c.cue("two thousand")), P.FadeIn(v4[2:], run_time=.5).at(c.cue("three hundred")))
    s.wait(.8)
    big = tex(r"320\,\pi\text{ cm}^3", size=68)
    dec = tex(r"\approx", rf"{VOLUME:.1f}\text{{ cm}}^3", size=68)
    lit = tex(r"\text{1 litre and a teaspoon}", size=54)
    column(P.Area(.6, -2., 6.5, 1.9), big, dec, lit, gap=.5)
    d = s.narrate("litre", "That is a thousand and five cubic centimetres. A cubic centimetre is a millilitre: so one litre, and one teaspoon.", **VOICE)
    s.play(d, P.FadeOut(law, v1, v2, v3, v4[:3], run_time=.5), P.ReplacementTransform(v4[3], big, run_time=.9),
           P.FadeIn(dec, run_time=.5).at(d.cue("a thousand")), P.FadeIn(lit, run_time=.5).at(d.cue("one litre")))
    s.wait(1)

    # the pot has to stand
    n = 24
    fillup = P.ValueTracker(0)
    plates = stack([fn((k + .5)*12/n) for k in range(n)], 0, 12, fill=fillup.value, gap=.05, stripe=.12)
    s.add(plates)
    arm = P.Line3D((0, 0, 12.06), (-4, 0, 12.06), thickness=.1, color=GOLD, casts_shadows=False)
    arm_name = view.label(P.MathTex("r", font_size=56, color=GOLD), at=(-2, 0, 12.8), side=P.UP)
    step = bracket((4.7, 0, 11.5), (4.7, 0, 12), ends=.35)
    step_name = view.label(P.MathTex("dy", font_size=52, color=MINT), at=(5.2, 0, 11.75), side=P.RIGHT)
    e = s.narrate("stand", "That can be checked. But to be filled, the pot has to stand. On the page the axis is now the y-axis. So the slices are stacked upward, and "
                  "their thickness is dy. The radius lies sideways. The discs don't know which way you hold them.", **VOICE)
    form = tex("V", "=", r"\int_0^{12}", r"\pi\,", "r^2", r"\,dy", size=62, c4=GOLD, c5=MINT).move_to((3.9, 1.6, 0))
    s.play(e, view.animate(run_time=3).set(look_at=(7.4, 0, 6.), roll=0*D, distance=100, elevation=12*D).at(e.cue("the pot")),
           P.FadeOut(big, dec, lit, run_time=.5).at(e.cue("the pot")),
           P.FadeIn(form[:5], run_time=.6).at(e.cue("the axis is")), P.FadeIn(form[5], run_time=.6).at(e.cue("dy")),
           solid.animate(run_time=0).set_value(0).at(e.cue("the slices")),
           fillup.animate(run_time=2.6, rate_func=P.linear).set_value(n).at(e.cue("the slices")),
           P.FadeIn(*step, step_name, run_time=.5).at(e.cue("dy")), P.Add(arm).at(e.cue("the radius")), P.FadeIn(arm_name, run_time=.5).at(e.cue("the radius")))
    s.wait(1.2)
    s.play(P.FadeOut(form, step_name, arm_name, *step), run_time=.5)
    return s

# ---------------------------------------------------------------- one curve, four lines
W, H = 4, 2                      # the box; y = sqrt(x) goes from corner to corner
SIDES = dict(
    bottom=dict(line="y = 0", along="x", start=P.PI, at=(0, 0, 0), r=lambda x: X.sqrt(x), away=(0, 0, -3.5), look=(5.4, 0, .4), lean=(-62, 14),
                radius=r"\sqrt{x}", head=r"\int_0^4\pi", square=r"(\sqrt{x})^2", value=r"8\pi", mark=2.25,
                says="About the bottom: the x-axis. The radius goes from the line up to the curve. That is root x. The slices are stacked along "
                     "the line, so along x. Squared, root x is x, and the sum is eight pi."),
    top=dict(line="y = 2", along="x", start=0., at=(0, 0, 2), r=lambda x: 2 - X.sqrt(x), away=(0, 0, 3.5), look=(5.4, 0, 1.7), lean=(-62, 14),
             radius=r"2-\sqrt{x}", head=r"\int_0^4\pi", square=r"(2-\sqrt{x})^2", value=r"\frac{8}{3}\pi", mark=.6,
             says="About the top: the line y equals two. The radius hangs from the line down to the curve. So it isn't root x. It is two, minus root "
                  "x. The slices are stacked along x, as before. The sum is eight thirds of pi."),
    left=dict(line="x = 0", along="y", start=0., at=(0, 0, 0), r=lambda y: y*y, away=(-5.6, 0, 0), look=(2.9, 0, 1.), lean=(-90, -12),
              radius="y^2", head=r"\int_0^2\pi", square="(y^2)^2", value=r"\frac{32}{5}\pi", mark=1.6,
              says="About the left side: the y-axis. The radius goes sideways, from the line to the curve. At the height y, that is y squared. And the "
                   "slices are stacked along the line again, so up, along y. The sum is thirty-two fifths of pi."),
    right=dict(line="x = 4", along="y", start=P.PI, at=(4, 0, 0), r=lambda y: 4 - y*y, away=(5.6, 0, 0), look=(6.9, 0, 1.), lean=(-90, 18),
               radius="4-y^2", head=r"\int_0^2\pi", square="(4-y^2)^2", value=r"\frac{256}{15}\pi", mark=.75,
               says=None))

def body(case, turn, count=24):
    """The plates of one side's body, stacked along its line, and the flat region that turns."""
    reach = W if case["along"] == "x" else H
    d = reach/count
    rs = [float(case["r"]((k + .5)*d)) for k in range(count)]
    plates = stack(rs, 0, reach, start=case["start"], turn=turn, gap=.03, stripe=.12)
    return plates

def sheet(case, angle, grown):
    reach = W if case["along"] == "x" else H
    look = dict(color="#1f7fd0", roughness=.4, resolution=(24, 1), casts_shadows=False)
    def at(u, v):
        w, r = case["start"] + angle, case["r"](u)*v
        return r*X.cos(w), r*X.sin(w), u
    return P.ParametricSurface(at, u_range=(1e-6, reach*grown), v_range=(0, 1), **look) if not hasattr(grown, "has_time") else \
        P.ParametricSurface(lambda u, v: at(u*grown, v), u_range=(1e-6, reach), v_range=(0, 1), **look)

def placed(thing, case):
    if case["along"] == "x":
        thing.rotate(P.PI/2, axis=P.UP, about_point=P.ORIGIN)
    return thing.shift(case["at"])

def sides():
    s = P.Scene(fps=60, background=GROUND, look="vivid")
    view = s.camera
    FLAT = dict(azimuth=-90*D, elevation=0*D)
    view.set(look_at=(5.4, 0, 1.), distance=54, fov=8.6*D, bloom=.5, **FLAT)
    s.add(panel((-16, -24, 20), (14, 14), 9, "#fff3e2", to=(2, 0, 1)), panel((22, -10, 6), (6, 16), 3, "#ffc891", to=(2, 0, 1)), fill(.5))
    corners = [(0, 0, 0), (W, 0, 0), (W, 0, H), (0, 0, H)]
    box = [rod(a, b, DIM, .014) for a, b in zip(corners, corners[1:] + corners[:1])]
    curve = P.Curve3D(lambda t: (t*t, -.02, t), t_range=(0, H), color=GOLD, thickness=.035, casts_shadows=False)
    page = lambda x, z: np.array(((x - 5.4)*8/(108*math.tan(4.3*D)), (z - 1)*8/(108*math.tan(4.3*D)), 0))
    sizes = [P.MathTex(t, font_size=44, color=CREAM).move_to(page(*at)) for t, at in (("4", (2, -.45)), ("2", (4.45, 1)))]
    law = P.MathTex(r"y=\sqrt{x}", font_size=56, color=GOLD).move_to(page(1.35, 2.6))
    a = s.narrate("box", "Then why not any other line? Take one curve, the square root of x, in a box four wide and two high. The box has four sides. Turn it about "
                  "each of them: always what lies between the curve and that line.", **VOICE)
    s.play(a, P.Create(curve, run_time=1.4).at(a.cue("take one") - .6), P.FadeIn(law, run_time=.5).at(a.cue("the square root")),
           P.LaggedStart(*(P.FadeIn(b, run_time=.5) for b in box), lag_ratio=.6).at(a.cue("in a box")), P.FadeIn(sizes[0], run_time=.4).at(a.cue("four wide")),
           P.FadeIn(sizes[1], run_time=.4).at(a.cue("two high")))
    s.wait(.4)
    s.play(P.FadeOut(law, *sizes), run_time=.4)
    note = P.Area(1.55, -3.2, 6.55, 2.9)
    FAR = 2.3                                            # each finished body waits out of sight, and comes back at the end
    bodies = []
    for name, c in SIDES.items():
        turn, grown = P.ValueTracker(0), P.ValueTracker(0)
        x_way = c["along"] == "x"
        reach = W if x_way else H
        away = tuple(FAR*q for q in c["away"])
        body_ = placed(body(c, turn.value), c)
        sheets = [placed(sheet(c, 0., grown.value), c), placed(sheet(c, turn.value*P.TAU, grown.value), c)]
        # its line, the one radius, and which way the slices are stacked
        A, B = (((-1.1, 0, c["at"][2]), (W + 1.1, 0, c["at"][2])) if x_way else ((c["at"][0], 0, -1.), (c["at"][0], 0, H + 1.)))
        axis = rod(A, B, CREAM, .04)
        m, rr = c["mark"], float(c["r"](c["mark"]))
        up = np.array({"bottom": (0, 0, 1), "top": (0, 0, -1), "left": (1, 0, 0), "right": (-1, 0, 0)}[name], float)
        foot = np.array((m, -.05, c["at"][2]) if x_way else (c["at"][0], -.05, m), float)
        way = np.array((1., 0, 0) if x_way else (0, 0, 1.))
        d = reach/24
        radius = rod(tuple(foot), tuple(foot + rr*up), GOLD, .05)
        step = bracket(tuple(foot - .16*up), tuple(foot - .16*up + way*2*d), MINT, .045, ends=.09, across=tuple(up))
        rows = [tex(r"\text{about }", c["line"], size=52), tex("r", "=", c["radius"], size=60, c0=GOLD, c2=GOLD),
                tex(r"\text{stacked along }", c["along"], r":\ \ d" + c["along"], size=48, c1=MINT, c2=MINT),
                tex("V", "=", c["head"], c["square"], r"\,d" + c["along"], size=52, c3=GOLD, c4=MINT), tex("=", c["value"], size=60)]
        column(note, *rows, gap=.42)
        rows[4].shift((rows[3][1].get_center()[0] - rows[4][0].get_center()[0])*P.RIGHT)
        says = c["says"] or ("From the line back to the curve: four, minus y squared. Stacked up along y, from zero to two. The sum is two hundred and "
                             "fifty-six fifteenths of pi.")
        s.play(view.animate(run_time=1.2).set(look_at=c["look"], **FLAT))
        if c["says"] is None:
            q = s.narrate("ask-you", "The last one is yours. About the right side: the line x equals four. What is the radius? And which way do you stack?", **VOICE)
            asks = [tex("r", "=", r"\,?", size=60, c0=GOLD, c2=GOLD), tex(r"\text{stacked along }", r"\,?", size=48, c1=MINT)]
            for ask, row in zip(asks, rows[1:3]):
                ask.move_to(row, aligned_edge=P.LEFT)
            s.play(q, P.FadeIn(axis, rows[0]).at(q.cue("right side")), P.FadeIn(asks[0], run_time=.4).at(q.cue("the radius")),
                   P.FadeIn(asks[1], run_time=.4).at(q.cue("which way")))
            s.wait(4)
        v = s.narrate(name, says, **VOICE)
        s.add(body_, *sheets)
        first = v.cue("about") if c["says"] else v.cue("from")
        s.play(v, *([P.FadeIn(axis, rows[0]).at(first)] if c["says"] else [P.FadeOut(*asks, run_time=.3).at(v.cue("curve") - .5)]),
               grown.animate(run_time=1.2).set_value(1).at(v.cue("the line")),
               P.FadeIn(radius, rows[1], run_time=.5).at(v.cue("curve") - .1),
               P.FadeIn(*step, rows[2], run_time=.5).at(v.cue("stacked")),
               view.animate(run_time=1.8).set(azimuth=c["lean"][0]*D, elevation=c["lean"][1]*D).at(v.cue("stacked") + .5),
               turn.animate(run_time=2).set_value(1).at(v.cue("stacked") + .8),
               P.FadeIn(rows[3], run_time=.5).at(v.cue("the sum") - .9), P.FadeIn(rows[4], run_time=.5).at(v.cue("the sum") + .5))
        s.wait(.8)
        s.play(P.FadeOut(*rows, radius, *step), run_time=.4)
        group = [body_, *sheets, axis]
        s.play(*(q.animate.shift(away) for q in group), view.animate.set(**FLAT), run_time=1.1)
        bodies.append((c, group))
    t = s.narrate("sentence", "Four lines, four bodies, and one sentence. The radius is measured from the line you turn about, and the slices are stacked along it.", **VOICE)
    k, drop = 8/(2*124*math.tan(4.3*D)), .85
    seen = lambda x, z: np.array(((x - 2)*k, (z - 1)*k + drop, 0))
    results = [tex(c["head"], c["square"], r"\,d" + c["along"], "=", c["value"], size=38, c1=GOLD, c2=MINT).move_to(seen(*at))
               for (c, _), at in zip(bodies, ((10.1, -4.8), (10.2, 6.2), (-5.6, -1.6), (10.55, -2.6)))]
    said = [P.Text("The radius is measured from the line you turn about,", font_size=37, color=CREAM, t2c={"radius": GOLD}).move_to((0, -2.75, 0)),
            P.Text("and the slices are stacked along it.", font_size=37, color=CREAM, t2c={"stacked along": MINT}).move_to((0, -3.4, 0))]
    s.play(t, view.animate(run_time=2.4).set(look_at=(2, 0, 1 - drop/k), distance=124, elevation=14*D, azimuth=-76*D),
           *(q.animate(run_time=2.4).shift(tuple(-(FAR - 1)*w for w in c["away"])) for c, group in bodies for q in group),
           P.LaggedStart(*(P.FadeIn(m, run_time=.5) for m in results), lag_ratio=.4).at(t.cue("four bodies") + .6),
           P.FadeIn(said[0], run_time=.5).at(t.cue("the radius")), P.FadeIn(said[1], run_time=.5).at(t.cue("the slices")))
    s.wait(3)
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
    WIDE = dict(look_at=(9.4, 0, 10.1), distance=64, azimuth=-90*D, elevation=11*D, fov=23.5*D)
    view.set(bloom=.5, **WIDE)
    day, open_, poured, spoon, tip = P.ValueTracker(.3), P.ValueTracker(P.PI), P.ValueTracker(0), P.ValueTracker(0), P.ValueTracker(0)
    level = X.sampled(level_table(), poured.value)
    left = X.maximum(1000 - poured.value, 0)/(math.pi*GLASS**2)
    BASE = 15.6
    s.add(shell(open_.value, skin(wet=0., glazed=1.)), wheel(0., light=.7), table(.35), room(day.value, ceiling=1.), *daylight())
    water_in = whole(f, 0, level, on=X.minimum(1, poured.value))
    s.add(water_in)
    metal = dict(color="#b9bcc0", metalness=.85, roughness=.3)
    litre = ring(0, GLASS, BASE - .2, BASE + left - X.where(left > .004, 0, .15), tone="blue", stripe=0.)
    glass = P.Cylinder(GLASS + .15, 7.6, color="#dff1ff", opacity=.13, roughness=.05, casts_shadows=False).shift((0, 0, BASE + 3.8))
    lip = P.Torus(GLASS + .1, .13, color="#e9f6ff", roughness=.1, casts_shadows=False).shift((0, 0, BASE + 7.6))
    floor_ = P.Cylinder(GLASS + .25, .3, **metal).shift((0, 0, BASE - .16))
    tap = P.Cylinder(.55, 1.2, **metal).shift((0, 0, BASE - .9))
    post = P.Cylinder(.32, 27, **metal).shift((GLASS + 2.6, 3.5, 11.5))
    arm = P.Line3D((GLASS - .5, 0, BASE - .3), (GLASS + 2.6, 3.5, BASE - .3), thickness=.25, **metal)
    stand = P.Group(litre, glass, lip, floor_, tap, post, arm)
    s.add(stand)
    runs = P.ValueTracker(0)
    low = P.interpolate(BASE - 1.5, level, X.minimum(runs.value, 1))
    high = P.interpolate(BASE - 1.5, level + .02, X.maximum(runs.value - 1, 0))
    stream = P.Line3D((0, 0, high), (0, 0, low - .001), thickness=.2, color="#8fd0ff", roughness=.08, casts_shadows=False)

    say = view.label(P.MathTex(r"1\text{ litre}", font_size=60, color=CREAM), at=(0, -GLASS, BASE + 3.4), side=P.ORIGIN)
    amount = P.DecimalNumber(poured.value, num_decimal_places=0, value_range=(0, 1005), font_size=84, color=BLUE)
    ml = P.Readout(amount, P.MathTex(r"\text{ ml}", font_size=60, color=BLUE)).move_to((2.7, .3, 0), aligned_edge=P.LEFT)
    depth = P.Readout(P.DecimalNumber(level, num_decimal_places=1, value_range=(0, 12), font_size=56, color=MINT),
                      P.MathTex(r"\text{ cm high}", font_size=48, color=MINT)).move_to((2.7, -.9, 0), aligned_edge=P.LEFT)
    should = tex(r"V\approx", rf"{VOLUME:.1f}\text{{ cm}}^3", size=54).move_to((2.7, 1.5, 0), aligned_edge=P.LEFT)
    a = s.narrate("glazed", "Back to the pot: fired, glazed, and open to our eyes. It should hold a thousand and five.", **VOICE)
    s.play(a, P.FadeIn(should, run_time=.6).at(a.cue("it should hold")))
    s.wait(.4)
    b = s.narrate("pouring", "Here is one litre. See how it climbs: slowly through the belly, where a slice is wide, and faster in the neck. Each new film of water is one "
                  "of our discs.", **VOICE)
    s.add(stream)
    flow = poured.animate(run_time=15, rate_func=P.linear).set_value(1000).at(b.cue("see how") + .3)
    s.add_sound("sounds/pour.wav", at=flow.start, gain=-20)
    s.play(b, P.FadeIn(say, run_time=.5).at(b.cue("one litre")), P.FadeIn(ml, depth, run_time=.5).at(b.cue("see how")),
           runs.animate(run_time=.35, rate_func=P.linear).set_value(1).at(flow.start - .3), flow,
           runs.animate(run_time=.4, rate_func=P.linear).set_value(2).at(flow.end),
           P.FadeOut(say, run_time=.6).at(flow.start + 3))
    s.wait(.5)

    # close the pot, and look at its rim
    s.play(P.FadeOut(should, ml, depth, run_time=.5), open_.animate(run_time=2.2).set_value(P.TAU), stand.animate(run_time=2.2).shift((0, 0, 40)))
    s.remove(stand)
    s.remove(stream)
    RIM = dict(look_at=(0, 3.6, 12.35), distance=64, elevation=20*D, fov=4.3*D)
    c = s.narrate("short", "The litre is gone. And the water stands one millimetre below the rim.", **VOICE)
    dry = P.VGroup(*(P.Line(view.project((x0, 3.98, z)), view.project((x1, 3.98, z)), color=CREAM, stroke_width=5) for z in (11.894, 12.0) for x0, x1 in ((-.32, .32),)),
                   P.Line(view.project((0, 3.98, 12.0)), view.project((0, 3.98, 12.75)), color=CREAM, stroke_width=4))
    mm = view.label(P.MathTex(r"1\text{ mm}", font_size=66, color=CREAM), at=(0, 3.98, 12.78), side=P.UP)
    s.play(c, view.animate(run_time=2.6).set(**RIM).at(c.cue("and the water") - .8), P.FadeIn(dry, mm, run_time=.5).at(c.cue("one millimetre") + .4))
    s.wait(1.4)
    R = (15/(2*math.pi))**(1/3)                           # a hemisphere that holds 5 ml
    bowl = P.ParametricSurface(lambda u, v: (R*X.cos(u)*X.sin(v), R*X.sin(u)*X.sin(v), -R*X.cos(v)), u_range=(0, P.TAU), v_range=(0, P.PI/2),
                               resolution=(64, 24), color="#c9ccd0", metalness=.9, roughness=.25)
    handle = P.Line3D((R, 0, -.05), (R + 9, 0, 1.2), thickness=.14, color="#c9ccd0", metalness=.9, roughness=.25)
    held = P.Cylinder(R - .04, .04, color="#7cc4f5", roughness=.08).shift((0, 0, -.04)).scale(1 - tip.value*.98)
    tool = P.Group(bowl, handle, held).rotate(-tip.value*62*D, axis=P.UP, about_point=(-R, 0, 0))
    tool.shift((R + .1 + 12*(1 - spoon.value), 2.4, 13.75))
    s.add(tool)
    d = s.narrate("spoon", "One teaspoon.", **VOICE)
    s.add_sound("sounds/spoon.wav", at=d.end + .5, gain=-14)
    s.play(d, P.FadeOut(dry, mm, run_time=.4), spoon.animate(run_time=1.6).set_value(1))
    drip = P.Line3D((.1, 2.4, 13.7), (.1, 2.4, 12), thickness=.05, color="#8fd0ff", roughness=.08, casts_shadows=False)
    s.play(tip.animate(run_time=1.6).set_value(1), P.Succession(P.Wait(.5), P.Add(drip), P.Wait(1.3)),
           P.Succession(P.Wait(.7), poured.animate(run_time=1.3).set_value(1005)))
    s.remove(drip)
    s.play(spoon.animate(run_time=1.2).set_value(0))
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
    way = SPIN*X.time()
    s.add(vessel(r, skin(wet=wet.value)).rotate(way, about_point=P.ORIGIN), wheel(way, light=.25 + .7*day.value), table(day.value), room(day.value), *daylight())
    edge = P.Curve3D(lambda t: (-r(t) - THICK - .06, 0, t), t_range=(0, 12), color=GOLD, thickness=.09, casts_shadows=False)
    s.add(edge)
    form = tex("V", "=", r"\int_a^b", r"\pi\,", "r^2", r"\,dx", size=70, c4=GOLD, c5=MINT).move_to((4.1, -2.55, 0))
    plate = P.BackgroundRectangle(form, color=GROUND, fill_opacity=.55, buff=.25, corner_radius=.15) if hasattr(P, "BackgroundRectangle") else P.VGroup()
    def to(k):
        return [w.animate(run_time=1.5).set_value(1. if i == k else 0.) for i, w in enumerate(share)]
    a = s.narrate("another", "Another curve would be another pot. You'd know what to do: find the line it turns about, measure the radius from there, and add up the slices "
                  "along it.", **VOICE)
    s.wait(.6)
    s.play(a, *(q.at(a.cue("another curve")) for q in to(1)), *(q.at(a.cue("you'd know")) for q in to(2)), *(q.at(a.cue("measure")) for q in to(3)),
           P.FadeIn(plate, form[:4], run_time=.5).at(a.cue("find the line")), P.FadeIn(form[4], run_time=.5).at(a.cue("radius")),
           P.FadeIn(form[5], run_time=.5).at(a.cue("along it")))
    s.wait(.6)
    s.play(*to(0), P.FadeOut(plate, form, edge, run_time=.8), day.animate(run_time=1.6).set_value(1), wet.animate(run_time=1.6).set_value(1))
    s.wait(.3)
    s.add_sound("sounds/wheel.wav", at=0, gain=-26)
    clip = s.video("wheel/hands-return", HANDS_RETURN, duration_s=8, first=True)
    b = s.narrate("last", "The hands hold still. The clay goes round. And one curve says how much there is room for.", **VOICE)
    s.play(clip, b.at(clip.start + .8))
    return s

film = P.Film(P.FadeThrough("#000", 1.), hands, P.Shot(slice_, name="slice"), stacks, cone, sides, P.Dissolve(.8), pour, P.Dissolve(.8), another, P.FadeThrough("#000", 1.4))
if __name__ == "__main__":
    P.run(film)
