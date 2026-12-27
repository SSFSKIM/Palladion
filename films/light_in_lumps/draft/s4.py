"""4. Planck's steps."""
from common import *
from s2 import to, tr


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


def study(dive, reveal, lamp, dusk, ember, nod, season, turn, on=1.):
    return P.ShaderEffect("painted.slang", "Study", values=dict(rooms="art/study.png", dip="art/study_dip.png", sheet="art/sheet.png",
                          season=season, turn=turn, nod=nod, reveal=reveal, lamp=lamp, dive=dive, dusk=dusk, t=X.time(), ember=ember, on=on))


def steps():
    s = new_scene()
    dive, reveal, lamp, dusk, ember, nod, room = (tr(v) for v in (0., 0., 0., 0., 0., 0., 1.))
    on, paper, ink, axis, upper, lstep, small, curve, measured, base, ev, floor, ladders, line, fires, pays, hush, lucky, m1, m2, m3, meet, level = (
        tr(v) for v in (0., 1., 0., 600., 0., 0., 0., 0., 0., 960., 50., 0., 0., 0., 0., 0., 1., 0., 0., 0., 0., 0., 0.))
    view = View()
    # the size of a step: 1 at lstep 0, a seventeenth part at -1, and from there to nothing by `small`
    size = X.exp(2.874 * lstep.value) * (1 - small.value)
    unit = 500 * X.exp(5.748 * lstep.value)                       # the scale follows the crest: (h'/h) squared
    a_room = study(dive.value, reveal.value, lamp.value, dusk.value, ember.value, nod.value, (0., 0.), 0., room.value)
    fx = P.ShaderEffect("steps.slang", "Steps", values=dict(
        t=X.time(), on=on.value, view=view.value, paper=(paper.value, dive.value), ink=ink.value, axis=axis.value, upper=upper.value, unit=unit, step=size,
        curve=curve.value, measured=measured.value, base=base.value, ev=ev.value, floor_=floor.value, ladders=ladders.value, line=line.value,
        fires=fires.value, pays=pays.value, hush=hush.value, lucky=lucky.value, marks=(m1.value, m2.value, m3.value), meet=meet.value, level=level.value))
    finish(s, a_room, fx, spill=.32)

    # out of the blue: nothing, then the bar alone
    s.play(P.Wait(.9))
    z = s.narrate("stops", "Something stops it.", **VOICE)
    s.play(z, to(ember, 1, run_time=1.4).at(z.start), P.Wait(2.2))

    a = s.narrate("berlin", "Berlin, 1900. Max Planck has a formula that fits the glow, and no reason for it.", **VOICE)
    s.play(a, to(lamp, 1, run_time=1.2).at(a.start), to(ember, 0, run_time=1.2).at(a.start + .5), to(reveal, 1, run_time=3.2, rate_func=P.ease_in_out_sine).at(a.start + .3),
           nod.animate(run_time=0).set_value(1).at(a.cue("no reason") + .2))
    s.wait(.5)
    b = s.narrate("steps", "He finds only one: energy must change hands in whole steps, and the faster the light shakes, the bigger the step.", **VOICE)
    s.play(b, nod.animate(run_time=0).set_value(0).at(b.start), to(dive, 1, run_time=3.0, rate_func=P.ease_in_out_sine).at(b.start),
           P.Sequential(to(dusk, 1, run_time=1.3).at(b.start + 2.2)), P.Sequential(to(on, 1, run_time=1.2).at(b.start + 2.3)), to(ink, 1, run_time=.7).at(b.start + 2.2),
           room.animate(run_time=0).set_value(0).at(b.start + 3.7),
           to(paper, 0, run_time=1.7).at(b.start + 3.0), to(upper, 1, run_time=1.2).at(b.start + 3.6), to(floor, 1, run_time=1.).at(b.start + 4.0),
           to(measured, 1, run_time=.8).at(b.start + 4.6), to(ink, 0, run_time=.8).at(b.start + 4.9),
           to(ladders, 1, run_time=(1, 5), rate_func=P.linear).at(b.start + 4.4).until(b.end))
    c = s.narrate("ehf", "E equals h f.", **VOICE)
    law = P.MathTex("E = hf", font_size=38, color=WARM)
    law.move_to(px(1290, 728)).rotate(.1602)
    s.play(c, to(line, 1, run_time=1.3).at(c.start), P.FadeIn(law, run_time=.8).at(c.start + .5))
    s.wait(.6)

    d = s.narrate("shrink", "Shrink the steps to nothing, and the old curve climbs for ever.", **VOICE)
    scale = P.Readout(words("scale  1 : ", 18, "#c98a78"), P.DecimalNumber(X.exp(-5.748 * lstep.value), num_decimal_places=0, value_range=(1, 313), font_size=18, color="#c98a78")).move_to(px(1640, 640))
    s.play(d, to(curve, 1, run_time=.6).at(d.start), to(lstep, -1, run_time=(1, 5)).at(d.start + .1).until(d.cue("the old curve") - .1), P.FadeIn(scale, run_time=.6).at(d.start + .3),
           P.FadeOut(law, run_time=.6).at(d.start), to(small, 1, run_time=1.2).at(d.cue("nothing") - .1))
    e = s.narrate("grow", "Let them grow, and it bows down.", **VOICE)
    f = s.narrate("one", "At one size of step, it lies on the measured glow.", **VOICE)
    s.play(e, to(small, 0, run_time=.8, rate_func=P.ease_in_sine).at(e.start), to(lstep, 0, run_time=5.0, rate_func=P.ease_in_out_sine).at(e.start + .5), P.Wait(3.4))
    s.play(f, P.Sequential(to(meet, 1, run_time=.12).at(f.start + 2.1), to(meet, .15, run_time=1.6)), P.FadeOut(scale, run_time=.8).at(f.start + 2.4))
    s.add_sound("sound/bend.wav", at=e.start, time_offset=.5, gain=-7)
    s.add_sound("sound/meet.wav", at=e.start, time_offset=5.5, gain=-6)

    # the upper panel goes, the lower opens
    g = s.narrate("small", "A step must be paid for whole, and heat deals in small change: in this iron, about a tenth of an electron volt at a time.", **VOICE)
    note = P.VGroup(words("1 eV = 1.6 × 10⁻¹⁹ J", 18, "#cbb99a"), words("what one volt gives one electron", 15, "#a99f8c"))
    note.arrange(P.DOWN, buff=.08, aligned_edge=P.LEFT).move_to(px(1560, 130))
    tenth = words("0.1 eV", 20, "#ffb27a")
    view.pin(tenth, 84, 942)
    s.play(g, *(to(k, 0, run_time=1.).at(g.start) for k in (upper, curve, measured, ladders)), to(ev, 160, run_time=1.8).at(g.start + .3), to(fires, 1, run_time=1.4).at(g.cue("heat")),
           *view.go(455, 800, 860, g.cue("heat"), g.cue("in this iron") + .6, run_time=(1, 5)),
           P.FadeIn(tenth, run_time=.7).at(g.cue("tenth")), to(level, 1, run_time=.7).at(g.cue("tenth")), P.FadeIn(note, run_time=.8).at(g.cue("electron volt")))
    h = s.narrate("buys", "That buys infrared. Red costs eighteen times as much: one try in a hundred million can pay.", **VOICE)
    n1, n2, n3 = (words(t, 22, k) for t, k in (("0.3 eV", "#e09a80"), ("1.9 eV", "#ff8a70"), ("4.1 eV", "#cfcbff")))
    view.pin(n1, 196, 856); view.pin(n2, 660, 640); view.pin(n3, 1330, 285)
    s.play(h, to(pays, 1, run_time=.6).at(h.start), to(m1, 1, run_time=.6).at(h.cue("infrared") - .2), P.FadeIn(n1, run_time=.5).at(h.cue("infrared")), P.FadeOut(tenth, note, run_time=.7).at(h.cue("Red") - .3), to(level, 0, run_time=.7).at(h.cue("Red") - .3),
           *view.go(740, 760, 860, h.cue("Red") - .3, h.cue("times as much") + .3, run_time=(1, 5)),
           to(m2, 1, run_time=1.).at(h.cue("eighteen")), P.FadeIn(n2, run_time=.6).at(h.cue("times")),
           lucky.animate(run_time=3.2, rate_func=P.linear).set_value(4).at(h.cue("million") - .2), P.Wait(.1).at(h.end + .9))
    i = s.narrate("ultra", "Ultraviolet costs forty. It is as good as never paid.", **VOICE)
    s.play(i, lucky.animate(run_time=0).set_value(0).at(i.start + .6), *view.go(1330, 560, 1500, i.start, i.cue("forty") + .5, run_time=(1, 5)), to(m3, 1, run_time=1.3).at(i.cue("costs")), P.FadeIn(n3, run_time=.6).at(i.cue("forty")),
           *view.go(960, 540, 1920, i.cue("as good") + .3, run_time=2.6))
    s.wait(1.2)
    s.play(*(to(k, 0, run_time=1.2) for k in (on,)), P.FadeOut(n1, n2, n3, run_time=.8))
    s.add_sound("sound/rain.wav", at=a.start, gain=-14)
    s.add_sound("sound/embers.wav", at=g.cue("heat"), gain=-13)
    return s


def seasons():
    s = new_scene()
    turn, reveal, nod = tr(0.), tr(0.), tr(0.)
    k = X.minimum(X.floor(turn.value), 2.)
    fx = study(0., reveal.value, 1., 0., 0., nod.value, (k, k + 1), X.clamp(turn.value - k, 0., 1.) if hasattr(X, "clamp") else X.minimum(X.maximum(turn.value - k, 0.), 1.))
    finish(s, fx, spill=.32)
    a = s.narrate("device", "Planck took the steps for a device in the calculation, and spent years trying to fit them into the old physics.", **VOICE)
    years = a.cue("spent years")
    s.play(to(reveal, 1, run_time=1.6, rate_func=P.ease_in_out_sine), a,
           P.Sequential(to(turn, 1, run_time=1.4).at(years - 1.0), to(turn, 2, run_time=1.4).at(years + 1.0), to(turn, 3, run_time=1.4).at(years + 3.0)),
           P.Sequential(nod.animate(run_time=0).set_value(1).at(years + .3), nod.animate(run_time=0).set_value(0).at(years + 2.5)))
    s.wait(1.4)
    s.add_sound("sound/seasons.wav", at=a.start, gain=-10)
    return s


if __name__ == "__main__":
    P.run(P.Film(steps, seasons))
