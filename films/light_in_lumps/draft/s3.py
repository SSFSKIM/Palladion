"""3. The old theory: the axis again, the curve that never comes down, and the smithy in the light it would give."""
from common import *
from s2 import night, to, tr


def old():
    s = new_scene()
    y0, strip, lines, tip, on, flood, spark, off = (tr(v) for v in (960., 0., 0., 2., 0., 0., 0., 0.))
    # the scale follows the curve's end: 5.6 crests at the crest, 1,758 at the axis' end
    unit = X.minimum(500., 540 / (tip.value * tip.value * 1200 / 1.06644e6))
    fx = night(axis=(y0.value, 1.), band=1., ghost=1.6 - .8 * strip.value, old=(on.value, tip.value, strip.value, lines.value), flood=flood.value,
               pull=(unit, unit, spark.value), off=off.value)
    burn, which, shine, near, gain = (tr(v) for v in (1., 0., 0., 0., 1.1))
    z = near.value
    blue = P.ShaderEffect("painted.slang", "Blue", values=dict(
        wide="art/b_wide.png", mug="art/b_mug.png", hand="art/b_hand.png", hand2="art/b_hand2.png", which=which.value, shine=shine.value,
        view=(768 + X.where(which.value < .5, -30 * z, X.where(which.value < 1.5, -60 * z, 0.)), 432 + 10 * z, 1520 - 110 * z), gain=gain.value, burn=burn.value,
        t=X.time(), on=off.value))
    finish(s, fx, blue, spill=.35 - .2 * off.value)
    infra = words("infrared", 23, "#c98a78").move_to(px(420, 1010))
    ultra = words("ultraviolet", 23, "#cfcbff").move_to(px(1460, 1010))
    s.add(infra, ultra)
    a = s.narrate("more", "By the old theory, there should be more of it than of anything else.", **VOICE)
    share = words("the same share of heat for each", 16, "#ffb27a").move_to(px(960, 1010))
    s.play(a, to(y0, 640, run_time=1.6).at(a.start + .3), to(strip, 1, run_time=2.).at(a.start + 1.1),
           P.VGroup(infra, ultra).animate(run_time=1.6, rate_func=P.smooth).shift((0, px(0, 690)[1] - px(0, 1010)[1], 0)).at(a.start + .3))
    b = s.narrate("ways", "Heat shares itself equally among all the ways light can shake, and there are always more fast ways than slow.", **VOICE)
    s.play(b, P.FadeIn(share, run_time=.8).at(b.cue("equally")), to(lines, 1, run_time=(2, 9), rate_func=P.linear).at(b.cue("all the ways")).until(b.end - .4))
    c = s.narrate("climbs", "So the curve climbs, and never comes down.", **VOICE)
    s.play(c, P.Sequential(to(on, 1, run_time=.3).at(c.start)), to(tip, 1250, run_time=(2, 12), rate_func=lambda t: t ** 1.6).at(c.cue("curve")).until(c.end + .9),
           to(spark, 1, run_time=1.2).at(c.cue("never")))
    label, label2, label3 = (words("what the old theory says", 18, "#dfe8ff").move_to(px(*at)) for at in ((1640, 800), (1640, 690), (1660, 800)))
    d = s.narrate("blaze", "The iron should blaze blue, and beyond blue, fiercely enough to kill him.", **VOICE)
    there = d.start + 1.2
    s.play(d, to(flood, 1, run_time=1.15, rate_func=P.ease_in_cubic).at(d.start), P.FadeOut(infra, ultra, share, run_time=.5).at(d.start + .3),
           off.animate(run_time=0).set_value(1).at(there), burn.animate(run_time=.6, rate_func=P.ease_out_cubic).set_value(0).at(there + .02),
           near.animate(run_time=6, rate_func=P.linear).set_value(1).at(there), P.FadeIn(label, run_time=.5).at(there + .4))
    s.add_sound("sound/climb.wav", at=c.start, gain=-8)
    # the flood is the light of a room: the voice goes on over it
    a = s.narrate("tea", "So should a cup of tea.", **VOICE)
    b = s.narrate("you", "So should you.", **VOICE)
    s.play(a, which.animate(run_time=0).set_value(1).at(a.cue("cup") - .15), near.animate(run_time=0).set_value(0).at(a.cue("cup") - .15),
           near.animate(run_time=2.4, rate_func=P.linear).set_value(1).at(a.cue("cup") - .13),
           P.Do(label.set_opacity, 0).at(a.cue("cup") - .15), P.Add(label2).at(a.cue("cup") - .15))
    you = b.cue("you")
    s.play(b, P.Do(label2.set_opacity, 0).at(b.start), P.Add(label3).at(b.start), which.animate(run_time=0).set_value(2).at(b.start), near.animate(run_time=0).set_value(0).at(b.start), near.animate(run_time=2.2, rate_func=P.ease_in_quad).set_value(1.9).at(b.start + .02),
           to(shine, 1, run_time=.9, rate_func=P.ease_in_quad).at(you), to(gain, 2.6, run_time=1.2, rate_func=P.ease_in_cubic).at(you + .5), to(burn, 1, run_time=.7, rate_func=P.ease_in_quad).at(you + .95),
           P.FadeOut(label3, run_time=.3).at(you + .9), P.Wait(2.4))
    s.add_sound("sound/roar.wav", at=there, gain=-12)
    return s


if __name__ == "__main__":
    P.run(P.Film(old))
