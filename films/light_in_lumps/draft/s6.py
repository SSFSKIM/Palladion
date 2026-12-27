"""6. The zinc, and 7. The same number: one take, from the knob of the small gap to the letter h."""
import random

from common import *
from s2 import to, tr

RED, UV, UV2 = 461.2, 1180.3, 1249.1             # THz: 650, 254 and 240 nm
EV = 4.135667e-3
PHI, SODIUM = 4.3, 1.83
g = random.Random(11)


def many():
    """The lumps of the bright lamp: x, seconds, depth of the electron in eV, colour (below 0: frees nothing), and the seconds of the ticks."""
    rows, ticks, x = [], [], lambda: 380 + 1160 * g.random()
    start, spans = 0., ((2, 1.7), (4, 1.7), (8, 1.7), (16, 4.0))
    for rate, long in spans:
        n = round(rate * long)
        for k in range(n):
            at = start + (k + .5 + .5 * (g.random() - .5)) / rate + .12
            rows.append((x(), at, .55 * g.random() ** .8, UV)); ticks.append(at + .16)
        for k in range(round(n * .55)):
            rows.append((x(), start + long * g.random(), .7 * g.random(), -UV))
        start += long
    later = []
    for k in range(9):
        at = .5 + k * .30
        rows.append((x(), 100 + at, .10 + .5 * g.random() if k % 3 else .03, UV2)); later.append(at + .16)
    assert len(rows) <= 160, len(rows)
    return rows + [(0., 0., 0., 0.)] * (160 - len(rows)), ticks, later


def zinc():
    s = new_scene()
    fall, flat, ww, hz, power, gather, shine, out, seen, well, aside, one_red, rain, warm, up, cut, away, one, clock, ceil, limit = (tr(v) for v in (
        0., 0., 0., RED, 0., 0., 1., -10., 1., 0., 0., 0., 0., 0., 0., 0., 0., 0., -50., 0., .58))
    bars, spread, line, axis, rim, rimline, over, corner, dim = (tr(v) for v in (0., 0., 0., 0., PHI, 0., 1., 0., 0.))
    points = [tr(0.) for _ in range(6)]
    first = [(560., .12, .22, 300.), (1130., .60, -.15, 340.), (840., 1.15, .10, 280.), (1330., 1.6, .3, 330.), (690., 2.15, -.3, 350.), (1010., 2.6, .16, 300.),
             (1240., 3.1, -.1, 320.), (480., 3.6, .2, 300.), (920., 4.1, -.2, 330.)]
    crowd, ticks, later = many()
    fx = P.ShaderEffect("zinc.slang", "Zinc", values=dict(
        gap="art/hc0.png", zinc="art/zinc.png", t=X.time(), fall=(fall.value, flat.value), view=(960., 540., 1920.), wave=(hz.value, power.value, gather.value, X.time()),
        shine=shine.value, out_=(out.value, seen.value), well=(well.value, aside.value), red=(one_red.value, rain.value, warm.value), one=(up.value, cut.value, away.value, one.value),
        crowd=clock.value, ceiling_=ceil.value, limit=limit.value, bars=(bars.value, spread.value), line=line.value, axis=axis.value, rim=(rim.value, rimline.value, over.value),
        points=[p.value for p in points], corner=corner.value, dim=dim.value, first=first + [(0., 0., 0., 0.)] * (24 - len(first)), many=crowd))
    finish(s, fx, spill=.34)

    def once(t, v, at): return t.animate(run_time=0).set_value(v).at(at)
    def run(t, at, seconds, start=0.): return P.Sequential(t.animate(run_time=0).set_value(start).at(at), t.animate(run_time=seconds, rate_func=P.linear).set_value(start + seconds))

    a = s.narrate("knock", "The ultraviolet was knocking electrons out of the metal.", **VOICE)
    s.play(a, to(fall, 1, run_time=2.6, rate_func=P.ease_in_sine).at(a.start + .1), to(flat, 1, run_time=1.9, rate_func=P.ease_out_sine).at(a.start + 2.4))
    b = s.narrate("pail", "So take the smith's zinc pail, and shine the brightest red lamp there is on it. Nothing comes out, however long you wait.", **VOICE)
    what = words("zinc, clean, in a vacuum", 17, "#a9a6bd").move_to(px(1640, 1030))
    tally = tr(0.)
    count = P.Readout(words("electrons out  ", 24, "#c9d6f2"), P.DecimalNumber(tally.value, num_decimal_places=0, value_range=(0, 9), font_size=24, color="#ffffff")).move_to(px(330, 1030))
    s.play(b, P.FadeIn(what, run_time=.8).at(b.cue("zinc")), to(power, .9, run_time=1.3).at(b.cue("shine")), to(power, 1.7, run_time=2.2, rate_func=P.ease_in_sine).at(b.cue("red lamp") + .7),
           P.FadeIn(count, run_time=.6).at(b.cue("Nothing")))
    s.wait(1.2)
    c = s.narrate("dim", "One dim ultraviolet lamp: electrons, at once.", **VOICE)
    go = c.cue("electrons") - .35
    s.play(c, to(power, 0, run_time=.5).at(c.start - 0), once(hz, UV, c.start + .55), to(power, .24, run_time=.25).at(go), run(out, go, 9.),
           P.Sequential(*(once(tally, k + 1, go + e[1]) for k, e in enumerate(first))), P.Wait(4.6).at(go))
    for e in first:
        s.add_sound("sound/tick.wav", at=go + e[1], gain=-4)
    d = s.narrate("sense", "For a wave that makes no sense: enough red should do it.", **VOICE)
    s.play(d, to(seen, 0, run_time=.6).at(d.start), to(power, 0, run_time=.4).at(d.start), once(hz, RED, d.start + .45), once(tally, 0, d.start + .45), to(power, 1.2, run_time=.9).at(d.start + .5),
           to(power, 3.4, run_time=(1, 5), rate_func=P.ease_in_sine).at(d.cue("enough red") - .2).until(d.end + .5))
    e = s.narrate("lump", "But an electron gets one lump. To leave zinc it needs four point three electron volts, and a red lump brings one point nine.", **VOICE)
    e43 = words("4.3 eV", 24, "#ffcf8f").move_to(px(278, 246)); zero = words("0", 24, "#a9b9e8").move_to(px(322, 958)); e19 = words("1.9 eV", 24, "#ff8a70").move_to(px(912, 655))
    down = e.cue("a red lump") - .7
    s.play(e, to(power, 1.0, run_time=1.2).at(e.start), to(gather, 1, run_time=1.9, rate_func=P.ease_in_out_sine).at(e.start + .1), P.FadeOut(what, count, run_time=.5).at(e.cue("To leave") - .3),
           to(well, 1, run_time=2.0).at(e.cue("To leave") - .2), to(power, 0, run_time=1.2).at(e.cue("To leave") + .4), P.FadeIn(e43, zero, run_time=.7).at(e.cue("four point three")),
           one_red.animate(run_time=.7, rate_func=P.linear).set_value(1).at(down), one_red.animate(run_time=.6, rate_func=P.linear).set_value(2).at(down + .72), P.FadeIn(e19, run_time=.5).at(e.cue("one point nine")),
           P.Sequential(one_red.animate(run_time=1.6, rate_func=P.linear).set_value(3.6).at(e.end), P.Wait(.01)), to(warm, 1, run_time=.2).at(e.end + 1.35))
    f = s.narrate("million", "A million red lumps are a million electrons, every one of them short.", **VOICE)
    s.play(f, once(one_red, 4., f.start), to(warm, 0, run_time=1.5).at(f.start), to(rain, .9, run_time=1.6, rate_func=P.linear).at(f.start - 0), P.FadeOut(e19, run_time=.5).at(f.cue("every one")), P.Wait(.4).at(f.end))
    h = s.narrate("ultra", "This ultraviolet brings four point nine. The metal keeps a fixed part, phi, and the electron leaves with the rest: nought point six, at most.", **VOICE)
    hf = P.VGroup(P.MathTex("hf", font_size=50, color="#dcd9ff"), words("4.9 eV", 21, "#dcd9ff")).arrange(P.RIGHT, buff=.18).move_to(px(660, 620))
    tall = P.Line(px(776, 960), px(776, 179), stroke_color="#dcd9ff", stroke_width=1.4).set_opacity(.55)
    keep = P.MathTex(r"\varphi", font_size=50, color="#ffcf8f").move_to(px(890, 620))
    part = words("4.3 eV", 21, "#ffcf8f").next_to(keep, P.RIGHT, buff=.18)
    law = P.MathTex(r"K_{\max}", "=", "hf", "-", r"\varphi", font_size=46); law[0].set_color("#bfe0ff"); law[2].set_color("#dcd9ff"); law[4].set_color("#ffcf8f")
    law.move_to(px(1290, 560))
    nums = P.MathTex("0.6", "=", "4.9", "-", "4.3", r"\ \text{eV}", font_size=36); nums[0].set_color("#bfe0ff"); nums[2].set_color("#dcd9ff"); nums[4].set_color("#ffcf8f"); nums.move_to(px(1290, 640))
    joule = words("0.9 = 7.8 − 6.9   × 10⁻¹⁹ J", 16, "#a9a6bd").move_to(px(1290, 700))
    left = P.VGroup(P.MathTex(r"K_{\max}", font_size=40, color="#bfe0ff"), words("0.6 eV", 21, "#bfe0ff")).arrange(P.RIGHT, buff=.18).move_to(px(990, 118))
    s.play(h, to(rain, 0, run_time=.5).at(h.start), P.Sequential(to(one, 1, run_time=.2).at(h.cue("ultraviolet")), to(up, 1, run_time=1.2, rate_func=P.ease_in_out_cubic)), P.FadeIn(hf, run_time=.5).at(h.cue("four point nine")), P.Create(tall, run_time=.7).at(h.cue("four point nine")),
           to(cut, 1, run_time=.7).at(h.cue("keeps")), P.FadeIn(keep, part, run_time=.6).at(h.cue("phi") - .1), P.FadeIn(left, run_time=.6).at(h.cue("the rest")),
           P.TransformFromCopy(left[0], law[0], run_time=1.).at(h.cue("nought")), P.FadeIn(law[1], law[3], run_time=.7).at(h.cue("nought") + .5), P.TransformFromCopy(hf[0], law[2], run_time=1.).at(h.cue("nought") + .25), P.TransformFromCopy(keep, law[4], run_time=1.).at(h.cue("nought") + .5),
           P.FadeIn(nums, run_time=.7).at(h.cue("at most")), P.FadeIn(joule, run_time=.7).at(h.cue("at most") + .5))
    s.wait(1.3)
    i = s.narrate("bright", "Brighter light is more lumps: more electrons, and not one of them faster. Philipp Lenard had measured just that.", **VOICE)
    knob = P.VGroup(P.Circle(u(34), stroke_color="#cfcbff", stroke_width=2.2), P.Line((0, u(12), 0), (0, u(30), 0), stroke_color="#ffffff", stroke_width=3)).move_to(px(150, 130)).rotate(125 * P.DEGREES)
    lamp = words("lamp", 16, "#a9a6bd").move_to(px(150, 192))
    who = words("Lenard, 1902", 20, WARM).move_to(px(1690, 130))
    s.play(i, to(away, 1, run_time=.6, rate_func=P.ease_in_sine).at(i.start), to(one, 0, run_time=.6).at(i.start + .1), P.FadeOut(keep, part, hf, tall, left, joule, nums, run_time=.5).at(i.start), law.animate(run_time=1.).move_to(px(960, 78)).scale(.8).at(i.start),
           P.FadeIn(knob, lamp, run_time=.5).at(i.start), run(clock, i.start, 12.), to(ceil, 1, run_time=.8).at(i.cue("not one")),
           *(P.Rotate(knob, -62 * P.DEGREES, run_time=.35).at(i.start + t) for t in (1.6, 3.3, 5.0)), P.FadeIn(who, run_time=.7).at(i.cue("Philipp")), P.Wait(7.9).at(i.start))
    for t in ticks:
        s.add_sound("sound/tick.wav", at=i.start + t, gain=-7)
    j = s.narrate("colour", "For a faster electron, change the colour.", **VOICE)
    turn = j.cue("faster")
    s.play(j, P.Sequential(P.Wait(.01).at(turn), run(clock, turn + .02, 4., 100.)), to(limit, .87, run_time=1.).at(turn + .1), P.FadeOut(who, run_time=.5).at(j.start), P.Wait(3.6).at(turn))
    for t in later:
        s.add_sound("sound/tick_up.wav", at=turn + .02 + t, gain=-5)

    k = s.narrate("place", "Set each colour in its place, and the lumps make a straight line.", **VOICE)
    s.play(k, once(clock, 200., k.start + .3), P.FadeOut(knob, lamp, law, e43, zero, run_time=.6).at(k.start), to(ceil, 0, run_time=.6).at(k.start), to(bars, 1, run_time=1.1).at(k.start), to(aside, 1, run_time=2.0).at(k.start + .5), to(axis, 1, run_time=1.4).at(k.start + .8),
           to(rimline, 1, run_time=1.2).at(k.start + .5), to(spread, 1, run_time=2.0).at(k.start + .8), to(line, 1, run_time=(1, 3)).at(k.cue("make") - .1).until(k.end + .4))
    law2 = P.MathTex("E = hf", font_size=42, color=WARM).move_to(px(1238, 322)).rotate(27.3 * P.DEGREES)
    phi = P.MathTex(r"\varphi", font_size=46, color="#ffcf8f"); phi.move_to((px(212, 0)[0], (.5 - (960 - 160 * rim.value - 34) / 1080) * FH, 0))
    s.play(P.FadeIn(law2, phi, run_time=.7), P.Wait(.9))
    l = s.narrate("millikan", "Robert Millikan called the idea reckless, and spent ten years on it, expecting it to fail. Every point fell on the line.", **VOICE)
    sodium = words("sodium", 18, "#ffcf8f").move_to(px(300, 632)); name = words("Millikan, 1916", 22, WARM).move_to(px(420, 200))
    tap0 = l.cue("ten years") - .3
    taps = [tap0 + .62 * n for n in range(5)] + [l.cue("Every point") + .55]
    s.play(l, to(bars, 0, run_time=1.4).at(l.start + .3), to(rim, SODIUM, run_time=1.6).at(l.start + .4), P.FadeIn(name, run_time=.7).at(l.cue("Millikan")), P.FadeIn(sodium, run_time=.6).at(l.cue("reckless")),
           *(to(p, 1, run_time=.32, rate_func=P.ease_in_quad).at(t) for p, t in zip(points, taps)), P.Wait(.5).at(l.end))
    for t in taps:
        s.add_sound("sound/tap.wav", at=t, time_offset=.30, gain=-5)
    m = s.narrate("same", "Its slope was a number Planck had already found, in the glow of an oven: the same h, out of cold metal.", **VOICE)
    old = P.VGroup(words("Planck, 1900", 21, "#ff9d6b"), words("6.55 × 10⁻³⁴ J s", 30, "#ffc09a")).arrange(P.DOWN, buff=.10).move_to(px(1120, 740))
    new = P.VGroup(words("Millikan, 1916", 21, "#bcd6ff"), words("6.57 × 10⁻³⁴ J s", 30, "#dbe8ff")).arrange(P.DOWN, buff=.10).move_to(px(1120, 868))
    letter = P.MathTex("h", font_size=92, color=WARM).move_to(px(1335, 552))
    same = m.cue("the same h")
    s.play(m, to(dim, 1, run_time=1.2).at(m.start), P.FadeOut(name, sodium, phi, run_time=.7).at(m.start), to(corner, 1, run_time=1.3, rate_func=P.linear).at(m.cue("slope") - .1),
           P.FadeIn(old, run_time=.7).at(m.cue("Planck")), P.FadeIn(new, run_time=.7).at(m.cue("oven") - .1),
           old.animate(run_time=.9, rate_func=P.ease_in_cubic).move_to(px(1335, 552)).scale(.25).set_opacity(0).at(same - .75), new.animate(run_time=.9, rate_func=P.ease_in_cubic).move_to(px(1335, 552)).scale(.25).set_opacity(0).at(same - .75),
           P.FadeIn(letter, scale=.6, run_time=.5).at(same + .1))
    s.wait(1.3)
    s.play(P.FadeOut(letter, run_time=.7), to(corner, 0, run_time=.8))
    s.add_sound("sound/redhum.wav", at=b.cue("shine"), gain=-16)
    s.add_sound("sound/redhum.wav", at=d.start, time_offset=.5, gain=-12)
    s.add_sound("sound/absorb.wav", at=down, time_offset=.7, gain=-4)
    s.add_sound("sound/anvil_far.wav", at=same, gain=-8)
    s.add_sound("sound/same.wav", at=m.start, gain=-12)
    return s


if __name__ == "__main__":
    P.run(P.Film(zinc))
