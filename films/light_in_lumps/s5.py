"""5. Hertz's spark."""
from common import *
from s2 import to, tr
from s4 import study


def hertz():
    s = new_scene()
    reveal, lamp, room, halo, smooth, apart, hx, hy, hz, dx, dy, fade = (tr(v) for v in (1., 1., 1., 1., 0., 0., 1287., 565., 0., 0., 0., 1.))
    who, wide, near, flash, faint, length, hot, what, push, mark, gain = (tr(v) for v in (0., 0., 0., 0., 0., 1., 0., 0., 0., 0., 1.))
    here, bright, who1, ax, ay, atom, full = (tr(v) for v in (0., 1., 0., -120., 500., 0., 0.))
    clock = X.maximum(X.time() - mark.value, 0.)
    nearer = X.minimum((X.time() - push.value) * .15, 1.3)            # from the cut on, a slow way in
    a_room = study(0., reveal.value, lamp.value, 0., 0., 0., (3., 3.), 0., room.value)
    beads = P.ShaderEffect("painted.slang", "Halo", values=dict(on=halo.value, t=X.time(), apart=apart.value, smoothly=smooth.value, hero=(hx.value, hy.value, hz.value),
                                                                drift=(dx.value, dy.value), fade_=fade.value, atom=(ax.value, ay.value, atom.value, full.value)))
    bern = P.ShaderEffect("painted.slang", "Bern", values=dict(men="art/bern.png", who=who1.value, t=X.time(), bright=bright.value, on=here.value))
    him = P.ShaderEffect("painted.slang", "Hertz", values=dict(men="art/hertz.png", who=who.value, view=(768 + 60 * nearer, 432 + 20 * nearer, 1530 - 170 * nearer),
                                                               flash=flash.value, number=0., faint=faint.value, t=clock, gain=gain.value, on=wide.value))
    gap = P.ShaderEffect("painted.slang", "Gap", values=dict(hands="art/gap.png", what=what.value, view=(740 + 14 * nearer, 400 - 16 * nearer, 1400 - 200 * nearer),
                                                             flash=flash.value, number=7., faint=faint.value, length_=length.value, hot=hot.value, t=clock, gain=gain.value, on=near.value))
    finish(s, a_room, bern, beads, him, gap, spill=.38, radius=1.4)

    def cut(at, shot):
        return [wide.animate(run_time=0).set_value(float(shot == "wide")).at(at), near.animate(run_time=0).set_value(float(shot == "near")).at(at),
                push.animate(run_time=0).set_value(X.time()).at(at)]

    struck, lit = [], []

    def strike(at, seconds, on=True):
        """The strong spark begins again: its strokes, and their sound."""
        struck.append(at); noise(s, f"hertz_cracks{len(struck)}", at)
        return [mark.animate(run_time=0).set_value(X.time()).at(at), flash.animate(run_time=0).set_value(1).at(at)]

    def alive(at):
        lit.append(at); noise(s, f"hertz_ticks{len(lit)}", at)
        return [length.animate(run_time=0).set_value(1).at(at), faint.animate(run_time=0).set_value(1).at(at)]

    def dies(at, over=.35):
        return [to(length, .25, run_time=over).at(at), P.Sequential(to(faint, .35, run_time=.06).at(at + .5 * over), to(faint, .9, run_time=.05), to(faint, 0, run_time=.10).at(at + over))]

    a = s.narrate("einstein", "In 1905 Albert Einstein took them seriously. Suppose light itself comes in lumps: sent whole, carried whole, swallowed whole.", **VOICE)
    lumps, sent, carried, gone = a.cue("comes in lumps"), a.cue("sent whole"), a.cue("carried whole"), a.cue("swallowed") + .35
    name = words("Albert Einstein, Bern, 1905", 34, "#ecd9b4").move_to(px(440, 992))
    s.play(a, to(here, 1, run_time=.8).at(a.start + .05), room.animate(run_time=0).set_value(0).at(a.start + .84), P.Sequential(P.FadeIn(name, run_time=.6).at(a.cue("Albert") - .2), P.FadeOut(name, run_time=.6).at(a.cue("light itself"))),
           *(who1.animate(run_time=0).set_value(n).at(t) for t, n in ((a.cue("them"), 1), (a.cue("them") + .14, 0), (a.cue("Suppose") - .1, 2))),
           to(smooth, 1, run_time=1.4).at(a.cue("Suppose")), to(apart, 1, run_time=1.5).at(lumps - .5), to(bright, .30, run_time=1.4).at(lumps - .3), to(bright, 0, run_time=1.3).at(carried - .3),
           to(hz, 3.2, run_time=.8).at(sent - .5), to(hx, 1010, run_time=1.6, rate_func=P.ease_in_out_sine).at(sent - .2), to(hy, 500, run_time=1.6, rate_func=P.ease_in_out_sine).at(sent - .2),
           to(dx, -900, run_time=(1, 9), rate_func=P.ease_in_sine).at(carried - .4).until(a.end + .6), to(dy, 160, run_time=(1, 9), rate_func=P.ease_in_sine).at(carried - .4).until(a.end + .6),
           to(atom, 1, run_time=.3).at(gone - 1.1), to(ax, 1010, run_time=1.1, rate_func=P.linear).at(gone - 1.1), to(hz, 0, run_time=.16).at(gone - .03), to(full, 1, run_time=.18, rate_func=P.ease_out_cubic).at(gone),
           to(smooth, 0, run_time=1.2).at(a.end - .5), P.Wait(1.1).at(a.end))
    b = s.narrate("clue", "There had been a clue since 1887.", **VOICE)
    there = b.cue("1887") + .35
    s.play(b, to(ax, 392.5, run_time=(1, 5), rate_func=P.ease_in_out_sine).at(b.start - 0).until(there), to(ay, 486, run_time=(1, 5), rate_func=P.ease_in_out_sine).at(b.start).until(there),
           to(atom, 0, run_time=.5).at(there - .5), halo.animate(run_time=0).set_value(0).at(there + .02),
           *cut(there + .01, "wide"), *strike(there + .02, 7), P.Wait(.4).at(there))
    c = s.narrate("karlsruhe", "In Karlsruhe, Heinrich Hertz was setting off a faint spark with a strong one.", **VOICE)
    place = words("Karlsruhe, 1887", 32, "#d3d8fb").move_to(px(960, 990))
    weak = c.cue("faint spark") - .1
    s.play(c, faint.animate(run_time=0).set_value(1).at(c.start), P.Sequential(P.FadeIn(place, run_time=.8).at(c.start + .2), P.FadeOut(place, run_time=.3).at(weak - .4)),
           *(who.animate(run_time=0).set_value(n).at(t) for t, n in ((c.start + 1.0, 1), (c.start + 1.13, 0), (weak - 1.3, 2))),
           *cut(weak, "near"), *strike(weak + .01, 4), *alive(weak + .02), P.Wait(.4).at(c.end))
    d = s.narrate("boxed", "He boxed the faint one in, to see it better, and it shrank.", **VOICE)
    box, off = d.cue("boxed") + .12, d.end + .5
    s.play(d, *strike(d.start, 5), *(what.animate(run_time=0).set_value(n).at(t) for t, n in ((d.start + .02, 1), (box - .10, 7), (box, 2))), to(length, .34, run_time=.5).at(d.cue("shrank") - .1), to(faint, .5, run_time=.5).at(d.cue("shrank") - .1),
           *(what.animate(run_time=0).set_value(n).at(off + t) for t, n in ((0, 7), (.10, 1), (.22, 0))), *alive(off + .26), P.Wait(1.0).at(off))
    e = s.narrate("fed", "By accident he had found that it fed on the other's light, and only on the ultraviolet: a pane of glass, which lets no ultraviolet through, put it out.", **VOICE)
    look, glass = e.start + .1, e.cue("a pane") + .1
    s.play(e, *cut(look, "wide"), *(who.animate(run_time=0).set_value(n).at(t) for t, n in ((look, 2), (look + .7, 4), (e.cue("fed on") - .1, 3))), *strike(look + .01, 7),
           *cut(glass - .5, "near"), *strike(glass - .49, 4), what.animate(run_time=0).set_value(3).at(glass - .1), what.animate(run_time=0).set_value(4).at(glass + .06), *dies(glass + .3), P.Wait(.7).at(e.end))
    f = s.narrate("platinum", "White-hot platinum did nothing for it.", **VOICE)
    wire, back = f.start + .55, f.end + .5
    s.play(f, what.animate(run_time=0).set_value(3).at(f.start), what.animate(run_time=0).set_value(0).at(f.start + .14), flash.animate(run_time=0).set_value(0).at(f.start + .3),
           what.animate(run_time=0).set_value(5).at(wire), to(hot, .8, run_time=.3).at(wire - .06), what.animate(run_time=0).set_value(6).at(wire + .16), to(hot, 1, run_time=.3).at(wire + .24),
           what.animate(run_time=0).set_value(5).at(back), to(hot, .5, run_time=.12).at(back), what.animate(run_time=0).set_value(0).at(back + .14), to(hot, 0, run_time=.1).at(back + .12),
           *strike(back + .5, 2), *alive(back + .52), P.Wait(1.5).at(back))
    g = s.narrate("year", "He was a year from showing that light is an electric wave, and had just met the first sign that it is not only a wave.", **VOICE)
    writes = g.cue("just met")
    s.play(g, *cut(g.start, "wide"), *strike(g.start + .01, 12), *(who.animate(run_time=0).set_value(n).at(t) for t, n in ((g.start, 4), (writes - 2.2, 3), (writes - .9, 5), (writes + 1.2, 6))))
    noise(s, "hertz_air", 0)
    noise(s, "hertz_pen", writes - .7)
    s.wait(.6)
    return s


if __name__ == "__main__":
    P.run(P.Film(hertz))
