"""1. The smithy."""
from common import *

def him(first): return Drawings("art/names1.json", "smith", first)
def her(first): return Drawings("art/names1.json", "girl", first)


ART = {n: f"art/{n}.png" for n in "smith girl room light far0 far1 far2 near0 near1".split()}


def stage(**kw):
    v = dict(view=(768., 432., 1536.), man=0, child=-1, walk=(0., 0., 1.), iron=1., day=1., close=0., t=X.time(), blow=-1., strike=0.,
             sink=0., temper=1.)
    v.update(kw)
    v.update(ART)
    return P.ShaderEffect("smithy.slang", "Smithy", values=v)


def smithy():
    s = new_scene()
    man, child = him("s_up"), her("")
    last, amp, base, day, count = (P.ValueTracker(v) for v in (-9., 0., 0., 0., 0.))
    zoom, yard = P.ValueTracker(0), P.ValueTracker(0)
    since = X.time() - last.value
    w = 1536 - 86 * zoom.value
    size = 1 / ((1 - yard.value) / .62 + yard.value / 1.24)          # she comes at an even pace: from the gate to the door
    way = (1 / .62 - 1 / size) / (1 / .62 - 1 / 1.24)
    fx = stage(view=(768 - 26 * zoom.value, 432 + 6 * zoom.value, w), man=man.value, child=child.value,
               iron=base.value + amp.value * X.exp(-X.maximum(since, 0) / .16), day=day.value, blow=since, strike=count.value,
               walk=(-176 + 156 * way, 340 + 217.7 * size - 572, size))
    finish(s, fx)

    blows = (1.0, 2.35, 3.7)
    acts = []
    for k, (t, a, b) in enumerate(zip(blows, (.75, .9, .7), (.015, .06, 1.))):
        acts += [last.animate(run_time=0).set_value(t).at(t), amp.animate(run_time=0).set_value(a).at(t),
                 count.animate(run_time=0).set_value(k).at(t), base.animate(run_time=0).set_value(b).at(t)]
    swing = []
    for t in blows:
        swing += [(t - .11, "s_mid"), (t, "s_hit"), (t + .17, "s_reb")] + [(t + .32, "s_up")] * (t < 3.6)
    s.play(*acts, man.act(*swing, (4.35, "s_look")), day.animate(run_time=2.6, rate_func=P.smooth).set_value(1).at(3.9),
           P.Wait(6.0))

    v = s.narrate("iron", "This iron is at more than nine hundred degrees. He has worked beside it for thirty years, "
                          "and it has never once given him a sunburn.", **VOICE)
    heat = words("927 °C", 36, "#ffd9b0").move_to(px(585, 838))
    kelvin = words("1,200 K", 27, "#e8c8a4").next_to(heat, P.DOWN, buff=.09, aligned_edge=P.LEFT)
    work, never, burn = v.cue("He has worked"), v.cue("never once"), v.cue("sunburn")
    years = v.cue("thirty years")
    s.play(v, zoom.animate(run_time=(1, 60), rate_func=P.smooth).set_value(1).until(v.end),
           P.Sequential(P.FadeIn(P.VGroup(heat, kelvin), shift=.08 * P.UP, run_time=.9).at(v.cue("nine hundred")),
                        P.FadeOut(P.VGroup(heat, kelvin), run_time=1.).at(years)),
           man.act((work - .5, "i_look_lay s_lay"), (work + .2, "s_reach s_reach s_reach i_lay_rag s_rag i_rag_w1 s_w1"), (work + .95, "i_w1_w2 s_w2 i_w2_w3 s_w3", 9),
                   (work + 1.75, "i_w1_w2 s_w1", 9), (work + 2.05, "i_w1_w2 s_w2 i_w2_w3 s_w3", 8), (never - .1, "i_w3_w4 s_w4"),
                   (burn + .7, "i_w4_w5 s_w5 i_w5_see s_see s_see2", 9)),
           child.act(*((never + .16 * k, ("g_ya", "g_yb", "g_yc", "g_yd")[k % 4]) for k in range(30))),
           yard.animate(run_time=4.8, rate_func=P.linear).set_value(1).at(never))
    s.wait(.9)
    for k, t in enumerate(blows):
        noise(s, f"smithy_anvil{k + 1}", t, -.001)
    noise(s, "smithy_fire", 3.6)
    noise(s, "smithy_swallows", 5.0)
    noise(s, "smithy_rag", work + .75)
    return s


def daughter():
    s = new_scene()
    face, zoom = Drawings("art/names1.json", "close", "c1"), P.ValueTracker(0)
    fx = P.ShaderEffect("medium.slang", "Medium", girls="art/medium.png",
                        values=dict(which=face.value, t=X.time(), zoom=zoom.value))
    finish(s, fx, spill=.35)
    v = s.narrate("hay", "His daughter spent one afternoon in the hay.", **VOICE)
    s.play(P.Wait(.35))
    noon = v.cue("afternoon")
    s.play(v, zoom.animate(rate_func=P.linear, run_time=5).set_value(1),
           face.act((noon + .05, "c_1_12 c12 c_12_2 c2"), (noon + 1.2, "c_2_23 c23 c_23_3 c3", 10), (noon + 2.1, "c_blink c3", 8)))
    s.play(P.Wait(.25))
    noise(s, "daughter_swallows", 0)
    return s


def near(z):
    """The way in: width falls by equal factors, the middle goes by the pail to the bar."""
    a, b, c = (768., 432.), (715., 640.), (497.5, 590.)
    q = [a[i] + z * (4 * b[i] - 3 * a[i] - c[i]) + z * z * (2 * a[i] + 2 * c[i] - 4 * b[i]) for i in (0, 1)]
    return (q[0], q[1], 1536 * X.exp(z * float(__import__("math").log(226 / 1536))))


def pail():
    s = new_scene()
    man, child = him("s_see2"), her("g_w1")
    z, sink, close = (P.ValueTracker(v) for v in (0., 0., 0.))
    fx = stage(view=near(z.value), man=man.value, child=child.value, sink=sink.value, close=close.value)
    finish(s, fx, spill=.5 - .3 * z.value)
    s.play(child.act((.08, "j_w1_b g_w1b j_b_c g_w1c j_c_2 g_w2 j_2_2b g_w2b j_2b_k g_kneel", 11), (1.22, "j_k_pl g_plunge j_pl_pl2 g_pl2", 11),
                     (2.0, "j_pl2_r1 j_pl2_r1b g_rel1", 6), (3.35, "j_r1_r2 g_rel2", 5)),
           man.act((.62, "s_see2"), (.98, "s_see3 i_see_sd"), (1.28, "s_sd i_sd_down s_down", 10), (2.75, "s_dl i_dl_laugh s_laugh", 10)), P.Wait(3.1))
    v = s.narrate("weak", "The iron isn't weak. A hand's width away, it heats your skin harder than the Sun ever will. "
                          "It just can't do what the Sun does.", **VOICE)
    hand, cant = v.cue("A hand's width"), v.cue("just can't")
    s.play(v, man.act(*((v.start + .02 + .16 * k, ("s_laugh2", "s_laugh")[k % 2]) for k in range(7)), (v.start + 1.2, "i_laugh_smile s_smile", 8)),
           close.animate(run_time=0).set_value(1).at(hand - .05),
           z.animate(run_time=(1, 60), rate_func=P.smooth).set_value(1).at(hand).until(v.end + .6))
    title = words("LIGHT COMES IN LUMPS", 66, "#FFE9CF", THIN)
    title.move_to(px(960, 300))
    w = s.narrate("title", "To explain that, physics had to give up something it was sure of: that light comes in any amount you like.", **VOICE)
    s.play(w, sink.animate(run_time=3.2, rate_func=P.smooth).set_value(1).at(w.start + .3),
           P.Sequential(P.FadeIn(title, shift=.35 * P.UP, run_time=1.5).at(w.end - .05),
                        P.FadeOut(title, shift=.35 * P.DOWN, run_time=1.5).at(w.end + 3.1)))
    s.wait(.3)
    noise(s, "pail_fire", 0)
    noise(s, "pail_feet", .05)
    noise(s, "pail_splash", 1.27)
    noise(s, "pail_breath", 2.25)
    noise(s, "pail_title", w.end, -.5)
    return s


if __name__ == "__main__":
    P.run(P.Film(smithy, daughter, pail))
