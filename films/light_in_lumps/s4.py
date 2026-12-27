"""4. Planck's steps."""
from common import *
from s2 import levels, to, tr


class View:
    """What is seen of the large picture, and labels that hold to a place in it."""

    def __init__(self, x=960., y=540., w=1920.):
        self.x, self.y, self.w = tr(x), tr(y), tr(w)

    @property
    def value(self): return (self.x.value, self.y.value, self.w.value)

    def go(self, x, y, w, at, until=None, **kw):
        acts = [to(k, v, **kw).at(at) for k, v in ((self.x, x), (self.y, y), (self.w, w))]
        return [a.until(until) for a in acts] if until is not None else acts

    def pin(self, mob, x, y):
        k = 1920 / self.w.value
        return mob.move_to(((x - self.x.value) * k / 1920 * FW, -(y - self.y.value) * k / 1080 * FH, 0))


def study(dive, reveal, lamp, dusk, ember, nod, season, turn, on=1., pen=0.):
    return P.ShaderEffect("painted.slang", "Study", values=dict(rooms="art/study.png", dip="art/study_dip.png", sheet="art/sheet.png", pen=pen,
                          season=season, turn=turn, nod=nod, reveal=reveal, lamp=lamp, dive=dive, dusk=dusk, t=X.time(), ember=ember, on=on))


FAR = 870 / 6.868 / 256            # pixels for the iron's crest when the old curve is seen up to 1,250 THz


def left_at(mob, x, y):
    """The writing with its left end at x."""
    return mob.move_to(px(x + mob.width / FW * 960, y))


def steps():
    s = new_scene()
    dive, reveal, lamp, dusk, ember, nod, room, pen = (tr(v) for v in (0., 0., 0., 0., 0., 0., 1., 1.))
    on, ink, axis, curve, measured, meet, ruler, line, fires, level, m1, m2, m3, pays, lucky, gauge = (tr(0.) for _ in range(16))
    box, slow, fast, amp1, amp2, share, laid, paid, tall, tried, row, places, one, tops, warm, lit_e, lit_f, seen = (
        tr(v) for v in (0., 0., 0., 0., 0., 0., 0., 0., 0., 0., 0., 0., 1., 0., 0., 0., 0., 1.))
    out, bow, close, piles = (tr(0.) for _ in range(4))
    view = View()
    o = out.value
    per, cell = X.exp(X.log(8.6) * (1 - o) + X.log(1.28) * o), X.exp(X.log(140.) * (1 - o) + X.log(FAR * 6.868) * o)
    # the size of a step: from nothing to a fifteenth while the picture stands still; then to its own size, and the picture follows the crest, that it is always large
    START, c = .065, close.value
    size = X.minimum(8 * bow.value, 1.) * START * X.exp(-2.6 * (1 - bow.value)) * X.exp(-X.log(START) * c)
    m = X.minimum(3.2 * c, 1.); m = m * m * (3 - 2 * m)
    unit = FAR * X.exp(m * X.log(430. * START ** 2 / FAR) - 2 * X.log(START) * c)
    a_room = study(dive.value, reveal.value, lamp.value, dusk.value, ember.value, nod.value, (0., 0.), 0., room.value, pen.value)
    fx = P.ShaderEffect("steps.slang", "Steps", values=dict(
        t=X.time(), on=on.value, view=view.value, paper=(dive.value, 0.), ink=ink.value, axis=axis.value, unit=unit, step=size, curve=curve.value, measured=measured.value, meet=meet.value,
        ruler=ruler.value, line=line.value, fires=fires.value, level=level.value, marks=(m1.value, m2.value, m3.value), pays=pays.value, lucky=lucky.value, gauge=gauge.value))
    many = P.ShaderEffect("ways.slang", "Ways", values=dict(t=X.time(), on=piles.value, base=960., cell=unit * 6.868, columns=17., stack=16.2, share=1., big=0., step=size, tinted=1.))
    ways = P.ShaderEffect("share.slang", "Share", values=dict(
        t=X.time(), on=on.value, box=box.value, strings=(slow.value, fast.value), amps=(amp1.value, 0.), ghost=amp2.value, share=share.value, laid=laid.value, paid=paid.value, tall=tall.value, tried=tried.value,
        row=row.value, places=places.value, step=one.value, line=tops.value, axis=(300 - 140 * o, per), cell=cell, warm=warm.value, lit=(lit_e.value, lit_f.value), seen=seen.value))
    finish(s, a_room, fx, many, ways, spill=.32)

    # out of the blue: nothing, then the bar alone
    s.play(P.Wait(.9))
    z = s.narrate("stops", "Something stops it.", **VOICE)
    s.play(z, to(ember, 1, run_time=1.4).at(z.start), P.Wait(2.2))

    a = s.narrate("berlin", "Berlin, 1900. Max Planck has a formula that fits the glow, and no reason for it.", **VOICE)
    berlin = words("Berlin, 1900", 32, "#e6d3ae").move_to(px(300, 990))
    s.play(a, to(lamp, 1, run_time=1.2).at(a.start), to(ember, 0, run_time=1.2).at(a.start + .5), to(reveal, 1, run_time=3.2, rate_func=P.ease_in_out_sine).at(a.start + .3),
           P.Sequential(P.FadeIn(berlin, run_time=.8).at(a.start + 1.3), P.FadeOut(berlin, run_time=.6).at(a.end)),
           pen.animate(run_time=0).set_value(0).at(a.cue("no reason") - .1), nod.animate(run_time=0).set_value(1).at(a.cue("no reason") + .2))
    s.wait(.6)

    # into the sheet; the night; then one way to shake, large, and the heat there is for it
    b = s.narrate("find", "He finds only one: heat can be taken only in whole steps.", **VOICE)
    heat = words("its share of heat", 30, "#ffb68a").move_to(px(1040, 1000))
    price = words("one step", 30, "#cfe0ff").move_to(px(1430, 1007))
    s.play(b, nod.animate(run_time=0).set_value(0).at(b.start), to(dive, 1, run_time=3.0, rate_func=P.ease_in_out_sine).at(b.start),
           to(dusk, 1, run_time=1.3).at(b.start + 2.0), to(on, 1, run_time=1.2).at(b.start + 2.1), to(ink, 1, run_time=.7).at(b.start + 2.0),
           room.animate(run_time=0).set_value(0).at(b.start + 3.28), P.Sequential(P.Wait(.01).at(b.start + 3.4), to(ink, 0, run_time=.9)),
           to(box, 1, run_time=.9).at(b.start + 3.7), to(slow, 1, run_time=.9).at(b.start + 3.7), to(share, 1, run_time=.9).at(b.start + 4.3), P.FadeIn(heat, run_time=.8).at(b.start + 4.4), P.Wait(5.6).at(b.start))
    c = s.narrate("slow", "Take a slow way to shake. Its steps are small. They fit into its share of heat, so it shakes.", **VOICE)
    lazy = words("a slow way to shake", 32, WARM).move_to(px(470, 316))
    steps_, fit, so = c.cue("Its steps"), c.cue("They fit"), c.cue("so it") - .1
    s.play(c, P.FadeIn(lazy, run_time=.7).at(c.cue("slow way")), to(laid, 1, run_time=.45).at(steps_), P.FadeIn(price, run_time=.6).at(steps_ + .1),
           to(laid, 5, run_time=1.5, rate_func=P.linear).at(fit), to(paid, 5, run_time=1.3, rate_func=P.linear).at(so), to(amp1, 1, run_time=1.5, rate_func=P.ease_in_quad).at(so + .15), to(warm, 1, run_time=1.4).at(so + .15), P.Wait(1.3).at(c.end))
    # the same place, the same scale: a fast one
    s.play(*(to(k, 0, run_time=.6) for k in (laid, slow, warm)), P.FadeOut(lazy, price, run_time=.5), to(share, 0, run_time=.5))
    d = s.narrate("fast", "For a fast one, a single step costs far more than its share of heat. It stays still.", **VOICE)
    quick = words("a fast way to shake", 32, WARM).move_to(px(470, 316)); price2 = words("one step", 30, "#cfe0ff").move_to(px(1430, 1007))
    try_, still = d.cue("than its"), d.cue("It stays")
    s.play(d, paid.animate(run_time=0).set_value(0).at(d.start), to(share, 1, run_time=.5).at(d.start), to(fast, 1, run_time=.5).at(d.start), to(amp2, 1, run_time=.6).at(d.cue("fast")), to(amp2, 0, run_time=.6).at(still), P.FadeIn(quick, run_time=.6).at(d.cue("fast")),
           P.FadeIn(price2, run_time=.5).at(d.cue("single")), to(tall, 1, run_time=1.5, rate_func=P.ease_in_out_sine).at(d.cue("single")), to(tried, 1, run_time=.6).at(try_), to(tried, 0, run_time=.7).at(still), P.Wait(1.3).at(d.end))

    # each at its place, and the line through the tops
    e = s.narrate("rule", "The faster the light shakes, the bigger the step: E equals h f.", **VOICE)
    right = view.pin(words("how fast it shakes  \u2192", 28, "#c9bfae"), 1180, 998)
    tall1 = words("the size of one step  \u2192", 28, "#c9bfae").rotate(90 * P.DEGREES).move_to(px(116, 640))
    law = P.MathTex("E", "=", "h", "f", font_size=104).move_to(px(420, 196)); law[0].set_color("#cfe0ff"); law[1].set_color(WARM); law[2].set_color("#ffffff"); law[3].set_color("#ffd9a0")
    s.play(P.FadeOut(quick, heat, price2, run_time=.5), to(row, 1, run_time=1.2))
    s.play(e, to(places, 6, run_time=(1, 5), rate_func=P.linear).at(e.start).until(e.cue("bigger") + .3), P.FadeIn(right, run_time=.6).at(e.cue("shakes")), P.FadeIn(tall1, run_time=.6).at(e.cue("bigger")),
           to(tops, 1, run_time=.9).at(e.cue("step")), P.FadeIn(law, run_time=.6).at(e.cue("equals") - .3), P.Wait(.7).at(e.end))
    f = s.narrate("names", "E is the step. f is how fast it shakes. And h is one small number, the same for every colour.", **VOICE)
    rows = []
    for k, (t, tone, say) in enumerate((("E", "#cfe0ff", "one step"), ("f", "#ffd9a0", "how fast it shakes"), ("h", "#ffffff", "one small number,"))):
        rows.append(P.VGroup(P.MathTex(t, font_size=48, color=tone).move_to(px(212, (300, 364, 428)[k])), left_at(words(say, 30, tone), 256, (312, 366, 436)[k])))
    rows.append(left_at(words("the same for every colour", 30, "#ffffff"), 256, 487))
    e1, e2, e3 = f.cue("E"), f.cue("f"), f.cue("h")
    s.play(f, P.FadeIn(rows[0], run_time=.5).at(e1), to(lit_e, 1, run_time=.35).at(e1), to(lit_e, 0, run_time=.6).at(e2), P.FadeIn(rows[1], run_time=.5).at(e2), to(lit_f, 1, run_time=.35).at(e2),
           to(lit_f, 0, run_time=.6).at(e3), P.FadeIn(rows[2], run_time=.5).at(e3), P.FadeIn(rows[3], run_time=.5).at(f.cue("the same")), P.Wait(.8).at(f.end))

    # no steps, and the picture goes back to where the old curve climbs
    g = s.narrate("shrink", "Shrink the steps to nothing, and every way can pay again: the old curve climbs for ever.", **VOICE)
    tall2 = words("how much light  \u2192", 28, "#c9bfae").rotate(90 * P.DEGREES).move_to(px(116, 640))
    old = words("the old theory", 34, "#b9c8ff").move_to(px(560, 300))
    back = g.cue("the old") - .5
    s.play(g, P.FadeOut(*rows, run_time=.5).at(g.start), tall.animate(run_time=0).set_value(0).at(g.start), to(one, 0, run_time=(1, 3), rate_func=P.ease_in_out_sine).at(g.start + .15).until(g.cue("every way") + .2),
           law[2].animate(run_time=(1, 3), rate_func=P.ease_in_out_sine).scale(.22).at(g.start + .15).until(g.cue("every way") + .2), P.FadeOut(law, tall1, run_time=.6).at(back), to(tops, 0, run_time=.4).at(back), to(out, 1, run_time=1.5).at(back), to(seen, 0, run_time=.6).at(back + 1.0), to(axis, 1, run_time=.9).at(back + .8), to(piles, 1, run_time=.9).at(back + .7),
           to(curve, 1, run_time=.8).at(back + 1.1), P.FadeIn(tall2, run_time=.6).at(back + .8), P.FadeIn(old, run_time=.6).at(back + 1.2), P.Wait(.9).at(g.end))
    h = s.narrate("grow", "Let them grow. The fast ways fall still, and the curve bows down.", **VOICE)
    i = s.narrate("one", "At one size of step, it lies exactly on what was measured.", **VOICE)
    size_of = words("the size of the steps", 28, "#cfe0ff").move_to(px(900, 406)); letter = P.MathTex("h", font_size=96, color="#ffffff").move_to(px(800, 242))
    fit2 = words("measured", 34, "#ff8a5c").move_to(px(600, 770))
    met = i.cue("exactly") + .15
    s.play(h, to(gauge, 1, run_time=.5).at(h.start), P.FadeIn(size_of, run_time=.5).at(h.start), P.FadeOut(old, run_time=.6).at(h.cue("grow")), to(bow, 1, run_time=(1, 9), rate_func=P.ease_in_out_sine).at(h.cue("grow")).until(h.end + .1))
    # how much light there is at the crest, in crests of the iron: it falls all the way
    crest = X.exp(-2 * X.log(size)); peak = X.maximum(X.minimum(160 + 90.24 / size, 1560.), 380.)
    much = P.Readout(P.DecimalNumber(crest, num_decimal_places=0, value_range=(1, 400), font_size=32, color="#fff3e2"), words(" \u00d7 the iron", 30, "#fff3e2"))
    much.move_to(((peak / 1920 - .5) * FW, (.5 - (960 - unit * crest - 40) / 1080) * FH, 0))
    marks = levels(960, unit, ruler.value, right=1800, clear=None, low=(95, 150))
    s.add(*marks)
    s.play(P.FadeIn(much, run_time=.5), to(piles, 0, run_time=.7), P.Wait(.7))
    s.play(to(measured, 1, run_time=.8), to(ruler, 1, run_time=.6), to(close, .62, run_time=3.2, rate_func=P.ease_in_sine))
    s.play(i, to(close, 1, run_time=(1, 9), rate_func=P.ease_out_sine).at(i.start).until(met), P.FadeIn(letter, scale=.6, run_time=.45).at(i.cue("size of step") - .05), P.FadeOut(much, run_time=.35).at(met - 1.3), to(ruler, 0, run_time=.4).at(met - .5),
           P.FadeIn(fit2, run_time=.5).at(met - .45), P.Sequential(to(meet, 1, run_time=.12).at(met), to(meet, .15, run_time=1.8)))
    s.wait(2.4)
    noise(s, "steps_bend", h.cue("grow"), .2)
    noise(s, "steps_meet", met)
    noise(s, "steps_rest", i.end, -.9)             # the chord of the title, in the rest after the words

    # upward changes its meaning
    j = s.narrate("price", "Now let upward mean the price of one step.", **VOICE)
    tall3 = view.pin(words("the price of one step  \u2192", 28, "#cfe0ff").rotate(90 * P.DEGREES), 124, 520)
    law2 = view.pin(P.MathTex("E = hf", font_size=44, color=WARM), 1000, 448).rotate(27.3 * P.DEGREES)
    s.play(j, P.FadeOut(tall2, fit2, size_of, letter, run_time=.6).at(j.start), *(to(k, 0, run_time=.9).at(j.start) for k in (curve, measured, gauge)), *view.go(790, 540, 2060, j.start, run_time=1.6),
           P.FadeIn(tall3, run_time=.7).at(j.cue("upward")), to(line, 1, run_time=1.4).at(j.cue("price")), P.FadeIn(law2, run_time=.6).at(j.end - .2), P.Wait(.4).at(j.end))
    k = s.narrate("small", "A step must be paid for whole, and heat deals in small change: in this iron, about a tenth of an electron volt at a time.", **VOICE)
    note = words("electron volt (eV): a small unit of energy", 30, "#e6d3ae").move_to(px(560, 170))
    iron = view.pin(words("the iron's heat", 27, "#ffb08a"), 36, 992)
    tenth = view.pin(words("0.1 eV", 30, "#ffb27a"), 118, 902)
    s.play(k, to(fires, 1, run_time=1.2).at(k.cue("and heat")), P.FadeIn(iron, run_time=.6).at(k.cue("heat")), P.FadeOut(tall3, law2, right, run_time=.6).at(k.cue("small change")),
           *view.go(330, 800, 940, k.cue("small change"), k.cue("about"), run_time=(1, 5)),
           P.FadeIn(tenth, run_time=.6).at(k.cue("tenth")), to(level, 1, run_time=.6).at(k.cue("tenth")), P.FadeIn(note, run_time=.7).at(k.cue("electron volt") - .2), P.Wait(.7).at(k.end))
    l = s.narrate("buys", "That buys infrared. One step of red costs eighteen times as much: one try in a hundred million can pay.", **VOICE)
    n1 = view.pin(words("infrared", 30, "#ffa98c"), 330, 916)
    n2 = P.VGroup(words("red: 1.9 eV", 30, "#ff9a84"), words("18 times the iron's heat", 28, "#ff9a84")).arrange(P.DOWN, buff=.08); view.pin(n2, 600, 588)
    tally = tr(0.)
    count = P.VGroup(words("tries", 28, "#ffd0b4"), P.DecimalNumber(tally.value, num_decimal_places=0, value_range=(0, 100000000), group_with_commas=True, font_size=34, color="#ffe6d6")).arrange(P.DOWN, buff=.08, aligned_edge=P.LEFT).move_to(px(330, 330))
    can, go = l.cue("can pay"), l.cue("One step") - .1
    s.play(l, to(m1, 1, run_time=.7).at(l.start), to(pays, 1, run_time=.4).at(l.cue("infrared") - .1), P.FadeIn(n1, run_time=.6).at(l.cue("infrared")), P.FadeOut(tenth, note, run_time=.6).at(go), to(pays, 0, run_time=.6).at(go), P.FadeOut(n1, run_time=.6).at(go),
           *view.go(470, 690, 1220, go, l.cue("eighteen") - .1, run_time=(1, 5)), to(level, 0, run_time=.6).at(go),
           to(m2, 1, run_time=1.1).at(l.cue("red") - .1), P.FadeIn(n2, run_time=.6).at(l.cue("eighteen")),
           P.FadeIn(count, run_time=.4).at(l.cue("one try") - .3), tally.animate(run_time=(1, 5), rate_func=lambda t: t ** 3).set_value(1e8).at(l.cue("one try") - .1).until(can),
           lucky.animate(run_time=.5, rate_func=P.ease_out_sine).set_value(1).at(can - .3), P.Sequential(lucky.animate(run_time=.3, rate_func=P.linear).set_value(2).at(can + .2), lucky.animate(run_time=2., rate_func=P.linear).set_value(4)), P.Wait(1.3).at(l.end))
    m = s.narrate("ultra", "Ultraviolet costs forty. It is as good as never paid.", **VOICE)
    n3 = P.VGroup(words("ultraviolet: 4.1 eV", 30, "#d6d2ff"), words("40 times the iron's heat", 28, "#d6d2ff")).arrange(P.DOWN, buff=.08); view.pin(n3, 1205, 204)
    right2 = view.pin(words("how fast it shakes  \u2192", 28, "#c9bfae"), 1180, 998)
    s.play(m, P.FadeOut(count, n2, run_time=.5).at(m.start), *view.go(790, 540, 2060, m.start, m.cue("forty") + .4, run_time=(1, 5)), to(m3, 1, run_time=1.4).at(m.cue("costs") - .2), P.FadeIn(n3, run_time=.6).at(m.cue("forty")), P.FadeIn(right2, run_time=.6).at(m.cue("forty")))
    s.wait(1.2)
    s.play(P.FadeOut(n3, iron, right2, run_time=.5), P.Sequential(P.Wait(.5), to(on, 0, run_time=1.)))
    noise(s, "steps_air", 0)
    noise(s, "steps_rain", a.start)
    noise(s, "steps_embers", k.cue("heat"))
    return s


def seasons():
    s = new_scene()
    turn, reveal = tr(0.), tr(0.)
    k = X.minimum(X.floor(turn.value), 2.)
    fx = study(0., reveal.value, 1., 0., 0., 0., (k, k + 1), X.clamp(turn.value - k, 0., 1.) if hasattr(X, "clamp") else X.minimum(X.maximum(turn.value - k, 0.), 1.))
    finish(s, fx, spill=.32)
    a = s.narrate("device", "Planck took the steps for a device in the calculation, and spent years trying to fit them into the old physics.", **VOICE)
    years = a.cue("spent years")
    s.play(to(reveal, 1, run_time=1.6, rate_func=P.ease_in_out_sine), a,
           P.Sequential(to(turn, 1, run_time=1.4).at(years - 1.0), to(turn, 2, run_time=1.4).at(years + 1.0), to(turn, 3, run_time=1.4).at(years + 3.0)),
           )
    s.wait(1.4)
    noise(s, "seasons_seasons", a.start)
    return s


if __name__ == "__main__":
    P.run(P.Film(steps, seasons))
