"""8. The iron and the Sun, and the smithy at night."""
from common import *
from s2 import to, tr
from s4 import View


def night_():
    s = new_scene()
    on, line, zinc, skin, fires, sun, lucky, red_, pile, deep = (tr(v) for v in (1., 1., 0., 0., 0., 0., 0., 0., 0., 0.))
    late, back, red, gone, steam, steamred, end, light_ = (tr(v) for v in (0., 9e3, 1., 0., 0., 0., 1., 1.9))
    who, two = Drawings("art/names3.json", "night", "n_wake"), Drawings("art/names3.json", "ends", "n_end")
    view = View()
    scale = P.ShaderEffect("sale.slang", "Sale", values=dict(t=X.time(), on=on.value, view=view.value, line=line.value, zinc=zinc.value, skin=skin.value, fires=fires.value, sun=sun.value,
                                                             lucky=lucky.value, red=red_.value, pile=pile.value, deep=deep.value))
    # from the hearth's coals back to the whole room: the width grows by equal factors
    gone_by = X.minimum(X.maximum((X.time() - back.value) / 3.8, 0.), 1.)
    w = 172 * X.exp((.5 - .5 * X.cos(P.PI * gone_by)) * 2.1695)
    way = (w - 172) / (1506 - 172)
    room = P.ShaderEffect("painted.slang", "Late", values=dict(acts="art/night.png", end="art/ends.png", near="art/nh.png", who=who.value, view=(87 + (768 - 87) * way, 431 + (432 - 431) * way, w),
                                                               red=red.value, out_=gone.value, steam=steam.value, steamRed=steamred.value, t=X.time(), gain=1.2, embers=1., on=late.value,
                                                               stars=(two.value, light_.value), pail=(888., 640., 88.)))
    finish(s, scale, room, spill=.34 - .06 * late.value, corners=.42, fade=end.value)

    law = view.pin(P.MathTex("E = hf", font_size=42, color=WARM), 1078, 404.7).rotate(27.3 * P.DEGREES)
    s.add(law)
    a = s.narrate("down", "Down here is all that the iron's heat can pay.", **VOICE)
    iron = view.pin(words("the iron's heat", 27, "#ffb08a"), 36, 996)
    tall = view.pin(words("the price of one lump  \u2192", 24, "#cfe0ff").rotate(90 * P.DEGREES), 122, 622)
    s.play(a, P.FadeIn(tall, run_time=.7).at(a.start + .9), *view.go(790, 540, 2060, a.start, run_time=1.5), to(fires, 1, run_time=.9).at(a.start + .3), P.FadeIn(iron, run_time=.6).at(a.cue("iron's")), P.Wait(.4).at(a.end))
    b = s.narrate("up", "Up here is the price of an electron in zinc, or of damage in the skin: about four.", **VOICE)
    z = view.pin(words("zinc: 4.3 eV", 32, "#ffd9a0"), 372, 218); k = view.pin(words("skin: about 4 eV", 32, "#ffb3a2"), 404, 376)
    s.play(b, to(zinc, 1, run_time=.9).at(b.cue("electron")), P.FadeIn(z, run_time=.6).at(b.cue("zinc")), to(skin, 1, run_time=.9).at(b.cue("damage")), P.FadeIn(k, run_time=.6).at(b.cue("skin")), P.Wait(.5).at(b.end))
    c = s.narrate("sun", "The Sun, nearly five times as hot, can pay it now and then.", **VOICE)
    star = view.pin(words("the Sun's heat", 27, "#fff1e2"), 36, 996)
    s.play(c, to(sun, 1, run_time=1.4).at(c.cue("Sun")), P.FadeOut(iron, tall, run_time=.4).at(c.start), P.FadeIn(star, run_time=.6).at(c.cue("Sun")),
           lucky.animate(run_time=1.7, rate_func=P.linear).set_value(2).at(c.cue("pay") - .5), P.Sequential(P.Wait(.01).at(c.cue("pay") + 1.2), lucky.animate(run_time=2.2, rate_func=P.linear).set_value(4)), P.Wait(1.5).at(c.end))
    d = s.narrate("small", "Small lumps add up to warmth. They never add up to one big one.", **VOICE)
    dive = d.cue("They never") + .7
    one = view.pin(words("one red lump: 1.9 eV", 30, "#ff9a84"), 1290, 660)
    s.play(d, to(sun, 0, run_time=1.).at(d.start - 0), P.FadeOut(star, law, run_time=.4).at(d.start), to(red_, 1, run_time=.5).at(d.start + .1), P.FadeIn(one, run_time=.5).at(d.start + .1),
           to(pile, 1, run_time=2.4, rate_func=P.linear).at(d.cue("lumps") - .1),
           P.FadeOut(z, k, one, run_time=.6).at(dive - .1), to(zinc, 0, run_time=1.).at(dive), to(skin, 0, run_time=1.).at(dive), *view.go(750, 922, 250, dive, run_time=2.8, rate_func=P.ease_in_out_sine),
           to(deep, 1, run_time=1.3).at(dive + 1.5), to(late, 1, run_time=1.4).at(dive + 1.7),
           on.animate(run_time=0).set_value(0).at(dive + 3.09))
    s.play(back.animate(run_time=0).set_value(X.time()))  # lint: ok DEAD_AIR the camera draws back from the coals to the whole room (a shader's camera), on into the next words
    s.wait(2.9)
    e = s.narrate("years", "He could stand there for a thousand years.", **VOICE)
    s.play(e, who.act((e.cue("could"), "n_b1 n_take", 5), (e.cue("thousand"), "n_tkblink"), (e.cue("thousand") + .15, "n_take")), P.Wait(.35).at(e.end))
    light = s.narrate("light", "There is light enough.", **VOICE)
    s.play(light, who.act((light.start + .02, "n_cloth")), P.Wait(.7).at(light.end))
    none = s.narrate("lump", "There is no lump big enough.", **VOICE)
    s.play(none, who.act((none.cue("no lump"), "n_smile"), (none.end + .1, "n_smblink"), (none.end + .24, "n_smile")))
    # the quiet after the last words: she looks up at him, he nods, and puts the iron into the water
    look = P.Wait(3.1)
    s.play(look, who.act((look.start + .55, "n_lk0 n_look_up", 7), (look.start + 1.5, "n_nd0 n_nod2", 7), (look.start + 2.2, "n_nd0 n_look_up", 7)))
    dip = P.Wait(11.8)
    s.play(dip, P.Sequential(*sheet(who.shown, *((dip.start + t, who.number[n]) for t, n in (
               (.02, "n_b4"), (.24, "n_b5"), (.46, "n_over"), (1.25, "n_b6"), (1.42, "n_dip"), (1.62, "n_dipf"), (2.1, "n_dip"))))),
           P.Sequential(P.Wait(1.3), to(steam, 1, run_time=1.6, rate_func=P.ease_out_cubic), P.Wait(.4), to(steam, 2., run_time=3.4, rate_func=P.ease_in_out_sine)),
           P.Sequential(P.Wait(1.3), to(steamred, 1, run_time=.3), to(steamred, 0, run_time=2.0)),
           P.Sequential(P.Wait(1.7), to(gone, 1, run_time=2.6, rate_func=P.ease_in_out_sine)), P.Sequential(P.Wait(2.6), to(light_, 4.2, run_time=3.5)),
           two.act((dip.start + 5.0, "n_eg"), (dip.start + 6.5, "n_e1 n_e1b n_e2coat", 5)))
    s.wait(.3)
    s.play(to(end, 0, run_time=2.2, rate_func=P.ease_in_out_sine))
    s.wait(2.8)                                      # black, until the last note and the night are gone
    noise(s, "night_music", 0)
    noise(s, "night_embers", dive, 1.2)
    noise(s, "night_crickets", dive, 3.0)
    noise(s, "night_hiss", dip.start, 1.25)
    return s


if __name__ == "__main__":
    P.run(P.Film(night_))
