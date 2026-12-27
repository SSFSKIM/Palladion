"""2. The hump: one bar of light becomes an axis, and stays it."""
from common import *


def night(**kw):
    v = dict(bar="art/far2.png", arms="art/arms.png", hands="art/hand.png", palm=(0., 0., 0., 0.), beads=0., beam=0., t=X.time(), melt=1., dark=1., ready=0., axis=(960., 1.), wave=0., band=0., hump=0., body=(1200., 500., 1.),
             ghost=0., glass=(0., 0., 190., 0.), cold=0., disc=(330., 250., 0.), old=(0., 0., 0., 0.), flood=0., pull=(500., 500., 0.), off=0., gather=(0., 0.), ruler=0., inset=(0., 0., 0.))
    v.update(kw)
    return P.ShaderEffect("hump.slang", "Hump", values=v)


def tr(v=0.): return P.ValueTracker(v)


def to(t, v, **kw): return t.animate(rate_func=kw.pop("rate_func", P.smooth), **kw).set_value(v)


def soft(x, a, b):
    """0 at a, 1 at b, straight between."""
    return X.minimum(X.maximum((x - a) / (b - a), 0.), 1.)


def levels(y0, unit, strong, right=1824, below=False, names=("the iron", "10 × the iron", "100 × the iron", "1,000 × the iron"), left=None, clear=(70, 452), low=(40, 90), high=905):
    """Names for the level lines, 1, 10, 100 and 1,000 times the iron's peak; they come down as the picture draws back. None is seen between the heights `clear`."""
    out = []
    for n, name in enumerate(names):
        h = unit * 10. ** n
        t = words(name, 26, "#d3cbe0")
        y = y0 - h + (26 if below else -30)
        t.move_to((px(right, 0)[0] - t.width / 2 if left is None else px(left, 0)[0] + t.width / 2, (.5 - y / 1080) * FH, 0))
        gone = 1 - soft(y, clear[0] - 20, clear[0]) * (1 - soft(y, clear[1], clear[1] + 20)) if clear else 1
        out.append(t.set_opacity(strong * soft(h, *low) * (1 - soft(h, high - 65, high)) * gone))
    return out


def names_of_the_axes(y=998, up=690):
    """What right and up mean, in writing one can read."""
    right = words("how fast it shakes  →", 28, "#c9bfae").move_to(px(1180, y))
    tall = words("how much light  →", 28, "#c9bfae").rotate(90 * P.DEGREES).move_to(px(116, up))
    return right, tall


def hump():
    s = new_scene()
    melt, dark, ready, axis, wave, band, shape, T, strong, ghost, lens, gx, cold, disc, back, rise, stream, base, ruler, arms, beads, beam, reach, warm, felt = (tr(v) for v in (
        0., 0., 1., 0., 0., 0., 0., 1200., 1., 0., 0., 1010., 0., 0., 0., 0., 0., 500., 0., 0., 0., 0., 0., 0., 0.))
    palm = Drawings("art/names3.json", "hand", "w_hand1")
    size = X.minimum(base.value, 512 / ((T.value / 1200) ** 3))      # pixels for the iron's peak: when the hump would leave the picture, the picture draws back
    unit = X.exp(X.log(size) * (1 - back.value) + X.log(500.) * back.value)
    fx = night(melt=melt.value, dark=dark.value, ready=ready.value, axis=(960., axis.value), wave=wave.value, band=band.value, hump=shape.value,
               body=(T.value, unit, strong.value), ghost=ghost.value, glass=(gx.value, 838., 174., lens.value), cold=cold.value,
               disc=(1560., 250., 74 * disc.value), gather=(rise.value, stream.value), pull=(500., unit, 0.), ruler=ruler.value, inset=(1180., 290., arms.value),
               palm=(palm.value, reach.value, warm.value, felt.value), beads=beads.value, beam=beam.value)
    finish(s, fx, spill=.2 + .15 * X.minimum(melt.value, 1), corners=.42)
    s.play(P.Wait(.5))

    a = s.narrate("wave", "Light is a wave, and its colour is how fast it shakes.", **VOICE)
    infra = words("infrared", 28, "#e0a08c").move_to(px(420, 998))
    ultra = words("ultraviolet", 28, "#d6d2ff").move_to(px(1660, 998))
    right, tall = names_of_the_axes()
    s.play(a, P.Sequential(to(melt, 1, run_time=2.6).at(a.start)),
           to(dark, 1, run_time=2.6).at(a.start + .5), P.Sequential(to(axis, 1, run_time=1.).at(a.start + 1.9)),
           to(ready, 0, run_time=1.).at(a.start + 2.1),
           to(wave, 1, run_time=1.6).at(a.start + 1.5), to(beads, 1, run_time=.7).at(a.cue("how fast") - .1),
           to(band, 1, run_time=1.6).at(a.cue("colour") + .3), P.FadeIn(right, run_time=1.).at(a.cue("how fast")),
           P.FadeIn(infra, run_time=1.).at(a.end - .2), P.FadeIn(ultra, run_time=1.).at(a.end + .1))
    s.wait(1.2)

    b = s.narrate("sort", "Sort the iron's light that way, from slow to fast, see how much there is of each, and it makes a hump.", **VOICE)
    kelvin = P.Readout(P.DecimalNumber(T.value, num_decimal_places=0, value_range=(1200, 5772), group_with_commas=True, font_size=36, color=WARM), words(" K", 36))
    celsius = P.Readout(P.DecimalNumber(T.value - 273.15, num_decimal_places=0, value_range=(927, 5499), group_with_commas=True, font_size=26, color="#d9c8a8"), words(" °C", 26, "#d9c8a8"))
    iron, star = (words(n, 32, WARM).move_to(px(1560, 134)) for n in ("the iron", "the Sun"))
    kelvin.move_to(px(1560, 376)); celsius.move_to(px(1560, 430))
    s.play(b, to(shape, 1, run_time=(1, 5)).at(b.cue("from slow") + .4).until(b.cue("hump") + .2), to(wave, 0, run_time=1.1).at(b.start), to(beads, 0, run_time=.5).at(b.start),
           P.FadeIn(tall, run_time=.8).at(b.cue("how much")), P.Wait(.5).at(b.end),
           to(disc, 1, run_time=.8, rate_func=P.ease_out_cubic).at(b.cue("iron's")), P.FadeIn(P.VGroup(kelvin, celsius, iron), run_time=.8).at(b.cue("iron's") + .2))

    c = s.narrate("slow", "Nearly all of it is slower than red: warmth you can't see. One part in ten thousand is light for the eye, "
                          "and nearly all of that is red.", **VOICE)
    times = words("drawn 1,000 times taller", 26, "#ffd9a0")
    times.move_to((gx.value / 1920 * FW - FW / 2 + u(410), px(0, 700)[1], 0))
    felt_, seen = c.cue("warmth"), c.cue("One part")
    s.play(c, to(felt, 1, run_time=1.2).at(c.start), to(reach, 1, run_time=1.5, rate_func=P.ease_out_cubic).at(c.start - 0), infra.animate(run_time=.5).set_color("#ffd2c2").at(c.cue("slower")),
           palm.act((felt_ - .35, "w_h12a w_h12b w_hand2", 8), (felt_ + .75, "w_hand3"), (felt_ + 1.2, "w_hand2"), (seen - .45, "w_h12b w_h12a", 8)), to(warm, 1, run_time=.7).at(felt_ - .05), to(warm, 0, run_time=.5).at(seen - .5),
           to(reach, 0, run_time=.9, rate_func=P.ease_in_cubic).at(seen - .6), to(felt, 0, run_time=.6).at(seen - .6), infra.animate(run_time=.6).set_color("#e0a08c").at(seen),
           to(lens, 1, run_time=.9).at(c.cue("One part") - .5), to(gx, 738., run_time=2.2).at(c.cue("One part") - .5),
           P.FadeIn(times, run_time=.8).at(c.cue("One part") + .2))
    s.wait(.7)

    d = s.narrate("hotter", "Hotter, the hump grows, and slides towards the blue. Red, then orange.", **VOICE)
    marks = levels(960, unit, ruler.value, below=True, clear=(70, 480))
    s.add(*marks)
    s.play(d, to(base, 230., run_time=.9).at(d.start - 0), to(ruler, 1, run_time=.8).at(d.start), P.FadeOut(times, run_time=.5).at(d.start), to(lens, 0, run_time=.7).at(d.start),
           to(ghost, 1, run_time=.8).at(d.start), to(T, 1567., run_time=(1, 9), rate_func=P.ease_in_out_sine).at(d.cue("the hump")).until(d.end + .2), P.Wait(.4).at(d.end))

    e = s.narrate("sun", "At the heat of the Sun, five and a half thousand degrees, it covers every colour, and every colour together is white.", **VOICE)
    s.play(e, to(T, 5772., run_time=(1, 9), rate_func=P.ease_in_out_sine).at(e.start).until(e.cue("covers") + .2),
           stream.animate(run_time=0).set_value(1).at(e.cue("every colour together") - .5), to(rise, 1, run_time=1.5, rate_func=P.ease_in_out_sine).at(e.cue("every colour together") - .5),
           P.FadeOut(iron, run_time=.4).at(e.cue("Sun") - .3), P.FadeIn(star, run_time=.5).at(e.cue("Sun")), P.Wait(.9).at(e.end))
    g = s.narrate("beyond", "It runs on past violet, into the ultraviolet. That is what burned her arms.", **VOICE)
    s.play(g, to(stream, 0, run_time=1.4).at(g.start), to(cold, 1, run_time=1.6).at(g.cue("past violet")), ultra.animate(run_time=1.).set_color("#ffffff").at(g.cue("ultraviolet")),
           to(arms, 1, run_time=.7).at(g.cue("That is what") - .1), to(beam, 1, run_time=.8).at(g.cue("That is what")), P.Wait(1.2).at(g.end))
    i = s.narrate("none", "In the iron's light, there is none worth counting.", **VOICE)
    s.play(i, to(arms, 0, run_time=.6).at(i.start), to(beam, 0, run_time=.5).at(i.start), to(back, 1, run_time=2.4).at(i.start + .2), to(disc, 0, run_time=.9).at(i.start + .5), P.FadeOut(kelvin, celsius, star, run_time=.7).at(i.start + .4), to(shape, 0, run_time=1.4).at(i.start + 1.2), to(ghost, 1.6, run_time=1.4).at(i.start + .6),
           to(cold, 0, run_time=1.5).at(i.start + .6))
    s.play(P.FadeIn(words("measured", 28, "#ff8a5c").move_to(px(560, 640)), run_time=.6))
    s.wait(.7)
    noise(s, "hump_air", 0)
    noise(s, "hump_pure", a.start)
    noise(s, "hump_hotter", d.start)
    return s


if __name__ == "__main__":
    P.run(P.Film(hump))
