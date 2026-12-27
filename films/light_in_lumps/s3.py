"""3. The old theory: the ways light can shake, the curve that never comes down, and the smithy in the light it would give."""
from common import *
from s2 import levels, names_of_the_axes, night, to, tr

CELL = 6.868                # one share of heat at the first place, 78 THz, in peaks of the iron's hump


def old():
    s = new_scene()
    tip, on, faint, flood, off, ruler, ways, columns, stack, share, spark, big, floor, tint = (tr(v) for v in (30., 0., 1., 0., 0., 1., 0., 0., 1., 0., 0., 1., 1., 0.))
    front = tip.value
    # the picture draws back as the curve climbs, so that its end is always just in it: one share is `cell` pixels high
    unit = X.minimum(500., 870 / CELL * (78.125 / front) ** 2)
    fx = night(axis=(960., floor.value), band=floor.value, ghost=1.6 - .6 * ways.value, old=(on.value * faint.value, front, 0., 0.), flood=flood.value,
               pull=(unit, unit, spark.value), off=off.value, ruler=ruler.value * (1 - ways.value))
    many = P.ShaderEffect("ways.slang", "Ways", values=dict(t=X.time(), on=ways.value * (1 - off.value), base=960., cell=unit * CELL, columns=columns.value, stack=stack.value, share=share.value, big=big.value, step=0., tinted=tint.value))
    burn, which, shine, near, gain, flinch = (tr(v) for v in (1., 0., 0., 0., 1.1, 0.))
    z = near.value
    blue = P.ShaderEffect("painted.slang", "Blue", values=dict(
        wide="art/b_wide.png", wide2="art/b_wide2.png", mug="art/b_mug.png", hand="art/b_hand.png", hand2="art/b_hand2.png", which=which.value, shine=shine.value, flinch=flinch.value,
        view=(768 + X.where(which.value < .5, -30 * z, X.where(which.value < 1.5, -60 * z, 0.)), 432 + 10 * z, 1520 - 110 * z), gain=gain.value, burn=burn.value,
        t=X.time(), on=off.value))
    finish(s, fx, many, blue, spill=.35 - .2 * off.value)
    infra = words("infrared", 28, "#e0a08c").move_to(px(420, 998))
    ultra = words("ultraviolet", 28, "#d6d2ff").move_to(px(1660, 998))
    right, tall = names_of_the_axes()
    marks = levels(960, unit, ruler.value * (1 - ways.value) * X.minimum(X.maximum((front - 560) / 200, 0.), 1.), left=196, clear=None)
    right2, tall2 = names_of_the_axes()
    s.add(infra, ultra, right, tall, *marks)

    a = s.narrate("more", "By the old theory, there should be more of it than of anything else.", **VOICE)
    iron = words("measured", 28, "#ff8a5c").move_to(px(560, 640))
    theory = words("the old theory", 34, "#b9c8ff").move_to(px(780, 236))
    s.add(iron)
    s.play(a, to(on, 1, run_time=.3).at(a.cue("old")), to(tip, 1250, run_time=(2, 9), rate_func=P.ease_in_out_sine).at(a.cue("old")).until(a.end - .1),
           P.FadeOut(iron, run_time=.4).at(a.cue("old") + .1), to(spark, 1, run_time=1.).at(a.cue("more of it")), P.FadeIn(theory, run_time=.7).at(a.cue("more of it") + .5), P.Wait(1.).at(a.end))

    # why: go near again, to where there are few ways
    b = s.narrate("way", "Look at one way for light to shake. Here is a faster one. And there are faster still.", **VOICE)
    first, second, third = b.cue("one way"), b.cue("Here is"), b.cue("And there")
    one, two, more = (words(t, 34, WARM).move_to(px(480 * n, 696 if n == 1 else 690)) for n, t in ((1, "one way to shake"), (2, "a faster one"), (3, "faster still")))
    s.play(b, to(tip, 273.4, run_time=1.5).at(b.start - 0), to(faint, 0, run_time=1.2).at(b.start), P.FadeOut(theory, run_time=.5).at(b.start), to(spark, 0, run_time=.6).at(b.start), to(floor, .12, run_time=.8).at(b.start), P.FadeOut(right, tall, infra, ultra, run_time=.6).at(b.start),
           to(ways, 1, run_time=.6).at(b.start + .3), to(columns, 1, run_time=.7).at(first - .3), P.FadeIn(one, run_time=.6).at(first),
           to(columns, 2, run_time=.7).at(second), P.FadeIn(two, run_time=.6).at(second + .3), to(columns, 3, run_time=.7).at(third), P.FadeIn(more, run_time=.6).at(third + .3), P.Wait(1.).at(b.end))
    # each goes to its place, and all the others are there too
    s.play(P.FadeOut(one, two, more, run_time=.4), to(big, 0, run_time=1.3), P.Sequential(P.Wait(.7), to(columns, 16.5, run_time=1.5, rate_func=P.linear)), to(floor, 1, run_time=1.2), P.Sequential(P.Wait(.8), P.FadeIn(right2, tall2, run_time=.7)))
    c = s.narrate("share", "Heat, it says, is shared out equally. Every way gets the same.", **VOICE)
    same = words("the same share of heat for each", 28, "#ffb68a").move_to(px(960, 846))
    s.play(c, to(share, 1, run_time=1.2).at(c.cue("shared") - .2), P.FadeIn(same, run_time=.7).at(c.cue("equally")), P.Wait(.7).at(c.end))
    d = s.narrate("climbs", "But the faster the light, the more ways there are. So the glow climbs, and never comes down.", **VOICE)
    go = d.cue("the more ways") - .6
    s.play(d, P.FadeOut(same, run_time=.6).at(go), to(tint, 1, run_time=1.2).at(go), to(stack, 3.5, run_time=1.8, rate_func=P.linear).at(go), P.Sequential(P.Wait(.01).at(go + 1.8), P.AnimationGroup(
               to(stack, 16.2, run_time=4.6, rate_func=lambda t: t ** 1.5), to(tip, 1250, run_time=4.6, rate_func=lambda t: t ** 1.5))),
           to(faint, 1, run_time=1.5).at(d.cue("climbs")), P.Wait(.9).at(d.end))
    label = words("if the old theory were true", 42, "#ffffff").move_to(px(960, 986))
    e = s.narrate("blaze", "The iron should blaze blue, and beyond blue, fiercely enough to kill him.", **VOICE)
    there = e.start + 1.2
    s.play(e, to(flood, 1, run_time=1.15, rate_func=P.ease_in_cubic).at(e.start), P.FadeOut(right2, tall2, run_time=.5).at(e.start + .3),
           off.animate(run_time=0).set_value(1).at(there), burn.animate(run_time=.6, rate_func=P.ease_out_cubic).set_value(0).at(there + .02),
           near.animate(run_time=6, rate_func=P.linear).set_value(1).at(there), P.FadeIn(label, run_time=.5).at(there + .4),
           *(flinch.animate(run_time=0).set_value(v).at(there + t) for t, v in ((1.5, 1), (2.9, 0), (3.6, 1)) ), P.Wait(.6).at(e.end))
    noise(s, "old_air", 0)
    noise(s, "old_climb", go)
    # the flood is the light of a room: the voice goes on over it
    a = s.narrate("tea", "So should a cup of tea.", **VOICE)
    b = s.narrate("you", "So should you.", **VOICE)
    s.play(a, which.animate(run_time=0).set_value(1).at(a.cue("cup") - .15), near.animate(run_time=0).set_value(0).at(a.cue("cup") - .15),
           near.animate(run_time=2.4, rate_func=P.linear).set_value(1).at(a.cue("cup") - .13), P.Wait(.45).at(a.end))
    you = b.cue("you")
    s.play(b, which.animate(run_time=0).set_value(2).at(b.start), near.animate(run_time=0).set_value(0).at(b.start), near.animate(run_time=2.2, rate_func=P.ease_in_quad).set_value(1.9).at(b.start + .02),
           to(shine, 1, run_time=.9, rate_func=P.ease_in_quad).at(you), to(gain, 2.6, run_time=1.2, rate_func=P.ease_in_cubic).at(you + .5), to(burn, 1, run_time=.7, rate_func=P.ease_in_quad).at(you + .95),
           P.FadeOut(label, run_time=.3).at(you + .9), P.Wait(2.4))
    noise(s, "old_roar", there)
    return s


if __name__ == "__main__":
    P.run(P.Film(old))
