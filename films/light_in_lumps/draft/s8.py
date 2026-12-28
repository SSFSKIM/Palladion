"""8. The iron and the Sun, and the smithy at night."""
from common import *
from s2 import to, tr
from s4 import View


def night_():
    s = new_scene()
    on, line, zinc, skin, fires, sun, pays, lucky, pile, deep = (tr(v) for v in (1., 1., 0., 0., 0., 0., 0., 0., 0., 0.))
    late, lw, red, gone, steam, steamred = (tr(v) for v in (0., 0., 1., 0., 0., 0.))
    who = Drawings("art/names2.json", "night", "n_wake")
    view = View()
    scale = P.ShaderEffect("sale.slang", "Sale", values=dict(t=X.time(), on=on.value, view=view.value, line=line.value, zinc=zinc.value, skin=skin.value, fires=fires.value, sun=sun.value,
                                                             pays=pays.value, lucky=lucky.value, pile=pile.value, deep=deep.value))
    # from the hearth's coals back to the whole room: the width grows by equal factors
    w = 172 * X.exp(lw.value * 2.1695)
    way = (w - 172) / (1506 - 172)
    room = P.ShaderEffect("painted.slang", "Late", values=dict(acts="art/night.png", end="art/n_end.png", near="art/nh.png", who=who.value, view=(87 + (768 - 87) * way, 431 + (432 - 431) * way, w),
                                                               red=red.value, out_=gone.value, steam=steam.value, steamRed=steamred.value, t=X.time(), gain=1.2, embers=1., on=late.value, pail=(888., 640., 88.)))
    finish(s, scale, room, spill=.34 - .06 * late.value, corners=.42)

    law = P.MathTex("E = hf", font_size=42, color=WARM).move_to(px(1238, 322)).rotate(27.3 * P.DEGREES)
    s.add(law)
    a = s.narrate("down", "Down here is all that the iron's heat can pay.", **VOICE)
    iron = words("iron", 20, "#ff9d6b").move_to(px(1716, 1006))
    s.play(a, law.animate(run_time=2.2, rate_func=P.smooth).shift((-u(520), -u(520 * .5169), 0)).at(a.start + .2), to(fires, 1, run_time=1.2).at(a.start), P.FadeIn(iron, run_time=.6).at(a.cue("iron's")))
    b = s.narrate("up", "Up here is the price of an electron in zinc, or of damage in the skin: about four.", **VOICE)
    z = words("zinc", 20, "#ffcf8f").move_to(px(226, 246)); k = words("skin", 20, "#ff9f8c").move_to(px(228, 300))
    s.play(b, to(zinc, 1, run_time=.9).at(b.cue("electron")), P.FadeIn(z, run_time=.6).at(b.cue("zinc")), to(skin, 1, run_time=.9).at(b.cue("damage")), P.FadeIn(k, run_time=.6).at(b.cue("skin")))
    c = s.narrate("sun", "The Sun, nearly five times as hot, can pay it now and then.", **VOICE)
    star = words("Sun", 20, "#fff1e2").move_to(px(1716, 1006))
    s.play(c, to(sun, 1, run_time=1.8).at(c.cue("Sun")), P.FadeOut(iron, run_time=.4).at(c.start), P.FadeIn(star, run_time=.6).at(c.cue("Sun")), to(pays, 1, run_time=.5).at(c.cue("five")),
           lucky.animate(run_time=3.6, rate_func=P.linear).set_value(4).at(c.cue("now and") - .8), P.Wait(1.9).at(c.end))
    d = s.narrate("small", "Small lumps add up to warmth. They never add up to one big one.", **VOICE)
    dive = d.cue("They never") + .6
    s.play(d, to(sun, 0, run_time=1.2).at(d.start - 0), to(pays, 0, run_time=.6).at(d.start), P.FadeOut(star, run_time=.4).at(d.start), to(pile, 1, run_time=2.6, rate_func=P.linear).at(d.cue("lumps")),
           P.FadeOut(law, z, k, run_time=.8).at(dive - .2), to(zinc, 0, run_time=1.).at(dive), to(skin, 0, run_time=1.).at(dive), *view.go(640, 922, 250, dive, run_time=3.0, rate_func=P.ease_in_out_sine),
           to(deep, 1, run_time=1.3).at(dive + 1.7), to(late, 1, run_time=1.4).at(dive + 1.9))
    s.play(on.animate(run_time=0).set_value(0), to(lw, 1, run_time=4.2, rate_func=P.ease_in_out_sine))
    s.wait(.4)
    e = s.narrate("stand", "He could stand there for a thousand years. There is light enough. There is no lump big enough.", **VOICE)
    s.play(e, who.act((e.cue("thousand") - .3, "n_b1 n_take", 6), (e.cue("There is light") - .2, "n_b2 n_b3 n_look", 7)))
    s.play(P.Wait(1.1))
    dip = P.Wait(7.4)
    s.play(dip, P.Sequential(*sheet(who.shown, *((dip.start + t, who.number[n]) for t, n in (
               (.02, "n_b4"), (.18, "n_b5"), (.36, "n_over"), (1.25, "n_b6"), (1.42, "n_dip"))))),
           P.Sequential(P.Wait(1.3), to(steam, 1, run_time=1.6, rate_func=P.ease_out_cubic), P.Wait(.6), to(steam, .0, run_time=3.2)),
           P.Sequential(P.Wait(1.3), to(steamred, 1, run_time=.3), to(steamred, 0, run_time=2.0)),
           P.Sequential(P.Wait(1.7), to(gone, 1, run_time=2.6, rate_func=P.ease_in_out_sine)))
    s.wait(1.6)
    s.add_sound("sound/embers.wav", at=dive, time_offset=1.2, gain=-14)
    s.add_sound("sound/crickets.wav", at=dive, time_offset=3.0, gain=-12)
    s.add_sound("sound/last.wav", at=e.start, time_offset=-1.5, gain=-11)
    s.add_sound("sound/hiss.wav", at=dip.start, time_offset=1.25, gain=-8)
    return s


if __name__ == "__main__":
    P.run(P.Film(night_))
