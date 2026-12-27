"""2. The hump, and 3. The old theory: one bar of light becomes an axis, and stays it."""
from common import *


def night(**kw):
    v = dict(bar="art/far2.png", t=X.time(), melt=1., dark=1., ready=0., axis=(960., 1.), wave=0., band=0., hump=0., body=(1200., 500., 1.),
             ghost=0., glass=(0., 0., 190., 0.), cold=0., disc=(330., 250., 0.), old=(0., 0., 0., 0.), flood=0., pull=(500., 500., 0.), off=0.)
    v.update(kw)
    return P.ShaderEffect("hump.slang", "Hump", values=v)


def tr(v=0.): return P.ValueTracker(v)


def to(t, v, **kw): return t.animate(rate_func=kw.pop("rate_func", P.smooth), **kw).set_value(v)


def hump():
    s = new_scene()
    melt, dark, ready, axis, wave, band, shape, T, strong, ghost, lens, gx, cold, disc, back = (tr(v) for v in (
        0., 0., 1., 0., 0., 0., 0., 1200., 1., 0., 0., 1010., 0., 0., 0.))
    size = 500 / ((T.value / 1200) ** 3)                       # pixels for the first hump's crest: the scale follows the crest
    unit = X.exp(X.log(size) * (1 - back.value) + X.log(500.) * back.value)
    fx = night(melt=melt.value, dark=dark.value, ready=ready.value, axis=(960., axis.value), wave=wave.value, band=band.value, hump=shape.value,
               body=(T.value, unit, strong.value), ghost=ghost.value, glass=(gx.value, 838., 174., lens.value), cold=cold.value,
               disc=(1560., 250., 74 * disc.value), pull=(500., unit, 0.))
    finish(s, fx, spill=.2 + .15 * X.minimum(melt.value, 1), corners=.42)
    s.play(P.Wait(.5))

    a = s.narrate("wave", "Light is a wave, and its colour is how fast it shakes.", **VOICE)
    infra = words("infrared", 23, "#c98a78").move_to(px(420, 1010))
    ultra = words("ultraviolet", 23, "#cfcbff").move_to(px(1460, 1010))
    s.play(a, P.Sequential(to(melt, 1, run_time=2.6).at(a.start)),
           to(dark, 1, run_time=2.6).at(a.start + .5), P.Sequential(to(axis, 1, run_time=1.).at(a.start + 1.9)),
           to(ready, 0, run_time=1.).at(a.start + 2.1),
           to(wave, 1, run_time=1.6).at(a.start + 1.5),
           to(band, 1, run_time=1.6).at(a.cue("colour") + .3),
           P.FadeIn(infra, run_time=1.).at(a.cue("fast")), P.FadeIn(ultra, run_time=1.).at(a.cue("fast") + .3))
    s.wait(.5)

    b = s.narrate("sort", "Sort the iron's light that way, from slow to fast, and it makes a hump.", **VOICE)
    foot = words("glow in each equal step of frequency", 15, "#a99f8c").move_to(px(960, 1046))
    kelvin = P.Readout(P.DecimalNumber(T.value, num_decimal_places=0, value_range=(1200, 5772), group_with_commas=True, font_size=32, color=WARM), words(" K", 32))
    celsius = P.Readout(P.DecimalNumber(T.value - 273.15, num_decimal_places=0, value_range=(927, 5499), group_with_commas=True, font_size=21, color="#cbb99a"), words(" °C", 21, "#cbb99a"))
    kelvin.move_to(px(1560, 374)); celsius.move_to(px(1560, 424))
    s.play(b, to(shape, 1, run_time=(1, 3)).at(b.cue("from slow")).until(b.cue("hump") + .3), to(wave, 0, run_time=1.6).at(b.cue("hump") - .2),
           P.FadeIn(foot, run_time=1.).at(b.cue("hump") + .5),
           to(disc, 1, run_time=.8, rate_func=P.ease_out_cubic).at(b.cue("iron's")), P.FadeIn(P.VGroup(kelvin, celsius), run_time=.8).at(b.cue("iron's") + .2))

    c = s.narrate("slow", "Nearly all of it is slower than red: warmth you can't see. One part in ten thousand is light for the eye, "
                          "and nearly all of that is red.", **VOICE)
    times = words("×1,000", 23, "#ffd9a0").move_to(px(960, 640))
    times.move_to((gx.value / 1920 * FW - FW / 2 + u(212), px(0, 676)[1], 0))
    s.play(c, to(lens, 1, run_time=.9).at(c.cue("One part") - .5), to(gx, 738., run_time=2.2).at(c.cue("One part") - .5),
           P.FadeIn(times, run_time=.8).at(c.cue("ten thousand")))
    s.wait(.3)

    d = s.narrate("hotter", "Hotter, the hump grows, and slides towards the blue. Red, then orange.", **VOICE)
    scale = P.Readout(words("scale  1 : ", 19, "#c98a78"), P.DecimalNumber((T.value / 1200) ** 3, num_decimal_places=0, value_range=(1, 111), font_size=19, color="#c98a78"))
    scale.move_to(px(236, 500))
    s.play(d, to(T, 1560., run_time=(1, 9)).at(d.start + .2).until(d.end + .2), to(ghost, 1, run_time=1).at(d.start + .3),
           P.FadeOut(times, run_time=.7).at(d.cue("slides")), to(lens, 0, run_time=1.1).at(d.cue("slides") + .2), P.FadeIn(scale, run_time=.6).at(d.cue("grows")))

    e = s.narrate("sun", "At the heat of the Sun, five and a half thousand degrees, it covers every colour, and every colour together is white.", **VOICE)
    s.play(e, to(T, 5772., run_time=(1, 9), rate_func=P.ease_in_out_sine).at(e.start).until(e.cue("covers") + .2))
    g = s.narrate("beyond", "It runs on past violet, into the ultraviolet. That is what burned her arms.", **VOICE)
    s.play(g, to(cold, 1, run_time=1.6).at(g.cue("past violet")), ultra.animate(run_time=1.).set_color("#ffffff").at(g.cue("ultraviolet")))
    s.wait(.4)
    i = s.narrate("none", "In the iron's light, there is none worth counting.", **VOICE)
    s.play(i, to(back, 1, run_time=2.2).at(i.start), to(disc, 0, run_time=.9).at(i.start + .5), P.FadeOut(kelvin, celsius, foot, run_time=.7).at(i.start + .4), P.FadeOut(scale, run_time=.6).at(i.start + 1.2), to(shape, 0, run_time=1.4).at(i.start + 1.0), to(ghost, 1.6, run_time=1.4).at(i.start + .6),
           to(cold, 0, run_time=1.5).at(i.start + .6))
    s.wait(1)
    s.add_sound("sound/pure.wav", at=a.start, gain=-6)
    s.add_sound("sound/hotter.wav", at=d.start, gain=-6)
    return s


if __name__ == "__main__":
    P.run(P.Film(hump))
