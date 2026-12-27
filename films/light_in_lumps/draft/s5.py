"""5. Hertz's spark."""
from common import *
from s2 import to, tr
from s4 import study


def hertz():
    s = new_scene()
    reveal, lamp, room, halo, smooth, apart, hx, hy, hz, dx, dy, fade = (tr(v) for v in (1., 1., 1., 1., 0., 0., 1287., 565., 0., 0., 0., 1.))
    who, wide, near, flash, faint, length, hot, what, push, mark, gain = (tr(v) for v in (0., 0., 0., 0., 0., 1., 0., 0., 0., 0., 1.))
    clock = X.maximum(X.time() - mark.value, 0.)
    a_room = study(0., reveal.value, lamp.value, 0., 0., 0., (3., 3.), 0., room.value)
    beads = P.ShaderEffect("painted.slang", "Halo", values=dict(on=halo.value, t=X.time(), apart=apart.value, smoothly=smooth.value, hero=(hx.value, hy.value, hz.value),
                                                                drift=(dx.value, dy.value), fade_=fade.value))
    him = P.ShaderEffect("painted.slang", "Hertz", values=dict(men="art/hertz.png", who=who.value, view=(768 + 60 * push.value, 432 + 20 * push.value, 1530 - 170 * push.value),
                                                               flash=flash.value, number=0., faint=faint.value, t=clock, gain=gain.value, on=wide.value))
    gap = P.ShaderEffect("painted.slang", "Gap", values=dict(hands="art/gap.png", what=what.value, view=(740 + 14 * push.value, 400 - 16 * push.value, 1400 - 200 * push.value),
                                                             flash=flash.value, number=7., faint=faint.value, length_=length.value, hot=hot.value, t=clock, gain=gain.value, on=near.value))
    finish(s, a_room, beads, him, gap, spill=.38, radius=1.4)

    def cut(at, shot, *more):
        return [wide.animate(run_time=0).set_value(float(shot == "wide")).at(at), near.animate(run_time=0).set_value(float(shot == "near")).at(at),
                push.animate(run_time=0).set_value(0).at(at), push.animate(run_time=(1, 12), rate_func=P.linear).set_value(1).at(at + .02).until(more[0])]

    def strike(at, seconds, on=True):
        """The strong spark begins again: its strokes, and their sound."""
        s.add_sound(f"sound/cracks{seconds}.wav", at=at, gain=-15)
        return [mark.animate(run_time=0).set_value(X.time()).at(at), flash.animate(run_time=0).set_value(1).at(at)]

    def alive(at):
        s.add_sound("sound/ticks.wav", at=at, gain=-8)
        return [length.animate(run_time=0).set_value(1).at(at), faint.animate(run_time=0).set_value(1).at(at)]

    def dies(at, over=.35):
        return [to(length, .25, run_time=over).at(at), P.Sequential(to(faint, .35, run_time=.06).at(at + .5 * over), to(faint, .9, run_time=.05), to(faint, 0, run_time=.10).at(at + over))]

    a = s.narrate("einstein", "In 1905 Albert Einstein took them seriously. Suppose light itself comes in lumps: sent whole, carried whole, swallowed whole.", **VOICE)
    lumps = a.cue("comes in lumps")
    s.play(a, to(reveal, 0.02, run_time=2.6, rate_func=P.ease_in_out_sine).at(a.cue("took them")), to(smooth, 1, run_time=2.2).at(a.cue("took them") + .4),
           to(lamp, 0, run_time=1.4).at(lumps - .2), to(apart, 1, run_time=1.7).at(lumps - .7),
           to(hz, 3.2, run_time=.8).at(a.cue("sent whole") - .5), to(hx, 1010, run_time=2.6, rate_func=P.ease_in_out_sine).at(a.cue("sent whole") - .3),
           to(hy, 500, run_time=2.6, rate_func=P.ease_in_out_sine).at(a.cue("sent whole") - .3),
           to(dx, -900, run_time=(1, 9), rate_func=P.ease_in_sine).at(a.cue("carried whole") - .4).until(a.end + .4), to(dy, 160, run_time=(1, 9), rate_func=P.ease_in_sine).at(a.cue("carried whole") - .4).until(a.end + .4),
           P.Sequential(to(smooth, 0, run_time=1.3).at(a.end - .9)), room.animate(run_time=0).set_value(0).at(lumps + 1.3))
    b = s.narrate("clue", "There had been a clue since 1887.", **VOICE)
    there = b.cue("1887") + .35
    s.play(b, to(hx, 392.5, run_time=(1, 5), rate_func=P.ease_in_out_sine).at(b.start - 0).until(there), to(hy, 486, run_time=(1, 5), rate_func=P.ease_in_out_sine).at(b.start).until(there),
           to(hz, .25, run_time=(1, 5), rate_func=P.ease_in_quad).at(b.start).until(there), halo.animate(run_time=0).set_value(0).at(there + .02),
           *cut(there + .01, "wide", there + 7.5), *strike(there + .02, 7), P.Wait(1.2).at(there))
    c = s.narrate("karlsruhe", "In Karlsruhe, Heinrich Hertz was setting off a faint spark with a strong one.", **VOICE)
    place = words("Karlsruhe, 1887", 18, "#b9bfe6").move_to(px(960, 1016))
    weak = c.cue("faint spark") - .1
    s.play(c, faint.animate(run_time=0).set_value(1).at(c.start), P.Sequential(P.FadeIn(place, run_time=.8).at(c.start + .2), P.FadeOut(place, run_time=.3).at(weak - .4)),
           *cut(weak, "near", weak + 6.4), *strike(weak + .01, 4), *alive(weak + .02))
    d = s.narrate("boxed", "He boxed the faint one in, to see it better, and it shrank.", **VOICE)
    box, off = d.cue("boxed"), d.end + .5
    s.play(d, *strike(box - .3, 5), what.animate(run_time=0).set_value(1).at(box - .2), what.animate(run_time=0).set_value(2).at(box), *dies(d.cue("shrank") - .3, .8),
           what.animate(run_time=0).set_value(1).at(off), what.animate(run_time=0).set_value(0).at(off + .14), *alive(off + .2), P.Wait(1.0).at(off))
    e = s.narrate("fed", "By accident he had found that it fed on the other's light, and only on the ultraviolet.", **VOICE)
    look, glass = e.start + .1, e.cue("only on")
    s.play(e, *cut(look, "wide", glass - .55), who.animate(run_time=0).set_value(3).at(look), who.animate(run_time=0).set_value(4).at(e.cue("accident") + .4), *strike(look + .01, 4),
           *cut(glass - .5, "near", glass + 6), *strike(glass - .49, 4), what.animate(run_time=0).set_value(3).at(glass - .1), what.animate(run_time=0).set_value(4).at(glass + .06), *dies(glass + .3))
    f = s.narrate("platinum", "White-hot platinum did nothing for it.", **VOICE)
    wire, back = f.start + .55, f.end + .5
    s.play(f, what.animate(run_time=0).set_value(3).at(f.start), what.animate(run_time=0).set_value(0).at(f.start + .14), flash.animate(run_time=0).set_value(0).at(f.start + .3),
           what.animate(run_time=0).set_value(5).at(wire), to(hot, .8, run_time=.3).at(wire - .06), what.animate(run_time=0).set_value(6).at(wire + .16), to(hot, 1, run_time=.3).at(wire + .24),
           what.animate(run_time=0).set_value(5).at(back), to(hot, .5, run_time=.12).at(back), what.animate(run_time=0).set_value(0).at(back + .14), to(hot, 0, run_time=.1).at(back + .12),
           *strike(back + .5, 2), *alive(back + .52), P.Wait(1.5).at(back))
    g = s.narrate("year", "He was a year from showing that light is an electric wave, and had just met the first sign that it is not only a wave.", **VOICE)
    writes = g.cue("just met")
    s.play(g, *cut(g.start, "wide", g.end + 1), *strike(g.start + .01, 12), who.animate(run_time=0).set_value(4).at(g.start), who.animate(run_time=0).set_value(5).at(writes - .2))
    s.add_sound("sound/pen.wav", at=writes, gain=-14)
    s.wait(.6)
    return s


if __name__ == "__main__":
    P.run(P.Film(hertz))
