"""6. The zinc, and 7. The same number: one take, from the knob of the small gap to the letter h."""
import random

import numpy as np

from common import *
from s2 import to, tr

RED, UV, UV2 = 461.2, 1180.3, 1249.1             # THz: 650, 254 and 240 nm
EV = 4.135667e-3
PHI, SODIUM = 4.3, 1.83
g = random.Random(11)


def many():
    """The lumps of the bright lamp: x, seconds, depth of the electron in eV, colour (below 0: frees nothing), and the seconds of the ticks."""
    rows, ticks, x = [], [], lambda: 430 + 1060 * g.random()
    start, spans = 0., ((2, 1.7), (4, 1.7), (8, 1.7), (16, 4.4))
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
    assert len(rows) <= 255, len(rows)
    table = np.zeros((2, 256, 4), np.uint8)
    for k, (at_x, at, depth, f) in enumerate(rows):
        a, b = round(at_x * 32), round(at * 512)
        table[0, k] = a >> 8, a & 255, b >> 8, b & 255
        table[1, k] = round(depth * 255), {UV: 0, -UV: 1, UV2: 2}[f], 0, 255
    return table, len(rows), ticks, later


def zinc():
    s = new_scene()
    fall, flat, ww, hz, power, gather, shine, out, seen, well, aside, one_red, rain, warm, up, cut, away, one, clock, ceil, limit = (tr(v) for v in (
        0., 0., 0., RED, 0., 0., 1., 9e3, 1., 0., 0., 0., 0., 0., 0., 0., 0., 0., 9e3, 0., .58))
    bars, spread, line, axis, rim, rimline, over, corner, dim = (tr(v) for v in (0., 0., 0., 0., PHI, 0., 1., 0., 0.))
    points = [tr(0.) for _ in range(6)]
    graph, plate1, plate2, flown, left_, shot, there, beam, over, ink, gx, gy, gw = (tr(v) for v in (1., 0., 0., 0., 0., 0., 0., 9e3, 0., 0., 768., 432., 1500.))
    he, blade, desk = Drawings("art/names3.json", "lab", "mk_room"), Drawings("art/names3.json", "knife", "mk_near"), Drawings("art/names3.json", "desk", "mk_desk0")
    lab = P.ShaderEffect("lab.slang", "Lab", values=dict(room="art/lab.png", knife="art/knife.png", desk="art/desk.png", paper="art/paper.png", shot=shot.value,
        who=X.where(shot.value < 1.5, he.value, X.where(shot.value < 2.5, blade.value, desk.value)), view=(gx.value, gy.value, gw.value), t=X.time(), on=there.value,
        beam=X.maximum(X.time() - beam.value, -1.), over=over.value, points=[p.value for p in points], ink=ink.value))
    first = [(560., .12, .22, 300.), (1130., .60, -.15, 340.), (840., 1.15, .10, 280.), (1330., 1.6, .3, 330.), (690., 2.15, -.3, 350.), (1010., 2.6, .16, 300.),
             (1240., 3.1, -.1, 320.), (480., 3.6, .2, 300.), (910., 4.05, -.2, 320.), (1390., 4.6, -.15, 310.), (640., 5.0, .12, 340.),
             (1080., 5.55, .22, 300.), (760., 5.95, -.1, 330.), (1290., 6.5, .1, 320.), (520., 7.0, .25, 310.), (980., 7.4, -.22, 340.), (1160., 8.0, .1, 300.), (700., 8.5, -.12, 320.)]
    crowd, number, ticks, later = many()
    metal = P.ShaderEffect("zinc.slang", "Metal", values=dict(
        gap="art/hc0.png", zinc="art/pailnear.png", t=X.time(), fall=(fall.value, flat.value), wave=(hz.value, power.value, gather.value, X.time()), shine=shine.value,
        out_=(X.maximum(X.time() - out.value, -10.), seen.value), well=(well.value, aside.value), count=len(first), first=first + [(0., 0., 0., 0.)] * (24 - len(first)), on=graph.value, plates=(plate1.value, plate2.value)))
    open_ = aside.value * aside.value * (3 - 2 * aside.value)
    lumps = P.ShaderEffect("zinc.slang", "Lumps", values=dict(
        t=X.time(), half_=600 + 500 * open_, red=(one_red.value, rain.value, warm.value), one=(up.value, cut.value, away.value, one.value), flown=flown.value,
        crowd=X.maximum(X.time() - clock.value, -50.), ceiling_=ceil.value, limit=limit.value, count=number, many=crowd, exact=P.ShaderSampler(smooth=False)))
    straight = P.ShaderEffect("zinc.slang", "Line", values=dict(
        t=X.time(), bars=(bars.value, spread.value), line=line.value, axis=axis.value, rim=(rim.value, rimline.value, over.value), points=[p.value for p in points],
        corner=corner.value, dim=dim.value, count=12, on=graph.value, left=left_.value))
    finish(s, lab, metal, lumps, straight, spill=.34)

    def once(t, v, at): return t.animate(run_time=0).set_value(v).at(at)

    a = s.narrate("knock", "The ultraviolet was knocking electrons out of the metal.", **VOICE)
    dots = words("electrons", 34, "#ffffff").move_to(px(1500, 720))
    s.play(a, P.FadeIn(dots, run_time=.6).at(a.end - .5), to(fall, 1, run_time=2.6, rate_func=P.ease_in_sine).at(a.start + .1), to(flat, 1, run_time=1.9, rate_func=P.ease_out_sine).at(a.start + 2.4), P.Wait(.9).at(a.end))
    b = s.narrate("pail", "So take the smith's zinc pail, and shine the brightest red lamp there is on it. Nothing comes out, however long you wait.", **VOICE)
    what = words("the pail's zinc, in a vacuum", 32, "#ffffff").move_to(px(1600, 96)); inside(what)
    tally = tr(0.)
    count = P.Readout(words("electrons out:  ", 34, "#e4ecff"), P.DecimalNumber(tally.value, num_decimal_places=0, value_range=(0, 19), font_size=34, color="#ffffff")).move_to(px(324, 96))
    s.play(b, P.FadeOut(dots, run_time=.5).at(b.start), P.FadeIn(what, run_time=.8).at(b.cue("zinc")), to(power, .9, run_time=1.3).at(b.cue("shine")), to(power, 1.7, run_time=2.2, rate_func=P.ease_in_sine).at(b.cue("red lamp") + .7),
           P.FadeIn(count, run_time=.6).at(b.cue("Nothing")))
    s.wait(1.2)
    c = s.narrate("dim", "One dim ultraviolet lamp: electrons, at once.", **VOICE)
    go = c.cue("electrons") - .35
    s.play(c, to(power, 0, run_time=.5).at(c.start - 0), once(hz, UV, c.start + .55), to(power, .24, run_time=.25).at(go), once(out, X.time(), go),
           P.Sequential(*(once(tally, k + 1, go + e[1]) for k, e in enumerate(first) if e[1] < 3.)), P.Wait(2.5).at(go))
    noise(s, "zinc_first", go)
    d = s.narrate("sense", "For a wave that makes no sense: enough red should do it.", **VOICE)
    count2 = words("electrons out:  0", 34, "#e4ecff").move_to(px(330, 96))
    s.play(d, P.FadeOut(count, run_time=.4).at(d.start), P.FadeIn(count2, run_time=.5).at(d.start + .8), to(seen, 0, run_time=.6).at(d.start), to(power, 0, run_time=.4).at(d.start), once(hz, RED, d.start + .45), to(power, 1.2, run_time=.9).at(d.start + .5),
           to(power, 3.4, run_time=(1, 5), rate_func=P.ease_in_sine).at(d.cue("enough red") - .2).until(d.end + .5))
    e = s.narrate("lump", "But an electron gets one lump. Draw the zinc as a pit, as deep as the price of leaving it: four point three electron volts. A red lump lifts an electron one point nine.", **VOICE)
    e43 = words("4.3 eV", 34, "#ffd9a0").move_to(px(270, 246)); zero = words("0", 32, "#dfe7ff").move_to(px(392, 926))
    e19 = P.VGroup(words("1.9 eV", 34, "#ffc0b0").move_to(px(270, 655)), P.DashedLine(px(362, 655), px(1560, 655), stroke_color="#ff8a70", stroke_width=1.8, dash_length=u(9)))
    energy = words("energy  \u2192", 30, "#dfe7ff").rotate(90 * P.DEGREES).move_to(px(122, 590))
    down = e.cue("A red lump") - .7
    deep = P.VGroup(P.Line(px(470, 958), px(470, 274)), P.Line(px(452, 274), px(488, 274)), P.Line(px(452, 958), px(488, 958))).set_stroke("#ffcf8f", 3)
    s.play(e, to(power, 1.0, run_time=1.2).at(e.start), to(gather, 1, run_time=1.9, rate_func=P.ease_in_out_sine).at(e.start + .1), P.FadeOut(what, count2, run_time=.5).at(e.cue("Draw the zinc") - .3), P.FadeIn(energy, run_time=.7).at(e.cue("pit")), to(plate1, 1, run_time=.7).at(e.cue("four point three")), to(plate2, 1, run_time=.5).at(e.cue("one point nine")),
           to(well, 1, run_time=2.0).at(e.cue("Draw the zinc") - .2), P.Create(deep, run_time=1.4).at(e.cue("as deep")), P.FadeOut(deep, run_time=.6).at(down), to(power, 0, run_time=1.2).at(e.cue("Draw the zinc") + .4), P.FadeIn(e43, zero, run_time=.7).at(e.cue("four point three")),
           one_red.animate(run_time=.7, rate_func=P.linear).set_value(1).at(down), one_red.animate(run_time=.6, rate_func=P.linear).set_value(2).at(down + .72), P.FadeIn(e19, run_time=.5).at(e.cue("one point nine")),
           P.Sequential(one_red.animate(run_time=1.6, rate_func=P.linear).set_value(3.6).at(e.end), P.Wait(.01)), to(warm, 1, run_time=.2).at(e.end + 1.35))
    f = s.narrate("million", "A million red lumps are a million electrons, every one of them short.", **VOICE)
    s.play(f, once(one_red, 4., f.start), to(warm, 0, run_time=1.5).at(f.start), to(rain, .9, run_time=1.6, rate_func=P.linear).at(f.start - 0), P.Wait(.4).at(f.end))
    h = s.narrate("ultra", "This ultraviolet brings four point nine. The metal keeps a fixed part, phi, and the electron leaves with the rest: nought point six, at most.", **VOICE)
    hf = P.VGroup(P.MathTex("hf", font_size=50, color="#dcd9ff"), words("4.9 eV", 28, "#dcd9ff")).arrange(P.DOWN, buff=.14).move_to(px(690, 640))
    keep = P.MathTex(r"\varphi", font_size=50, color="#ffcf8f").move_to(px(932, 618))
    part = words("4.3 eV", 28, "#ffcf8f").next_to(keep, P.DOWN, buff=.14)
    law = P.VGroup(words("the rest", 38, "#bfe0ff"), P.MathTex("=", font_size=50), P.MathTex("hf", font_size=50, color="#dcd9ff"), P.MathTex("-", font_size=50), P.MathTex(r"\varphi", font_size=50, color="#ffcf8f")).arrange(P.RIGHT, buff=.16)
    law.move_to(px(1262, 420))
    nums = P.VGroup(words("0.6", 34, "#bfe0ff"), words("=", 34), words("4.9", 34, "#dcd9ff"), words("\u2212", 34), words("4.3 eV", 34, "#ffcf8f")).arrange(P.RIGHT, buff=.14).move_to(px(1262, 515))
    left = words("the rest: 0.6 eV", 32, "#bfe0ff").move_to(px(1060, 118))
    s.play(h, to(rain, 0, run_time=.5).at(h.start), P.Sequential(to(one, 1, run_time=.2).at(h.cue("ultraviolet")), to(up, 1, run_time=1.2, rate_func=P.ease_in_out_cubic)), P.FadeIn(hf, run_time=.5).at(h.cue("four point nine")), P.FadeOut(e19, run_time=.4).at(h.start), to(plate2, 0, run_time=.4).at(h.start),
           to(cut, 1, run_time=.7).at(h.cue("keeps")), to(flown, 1, run_time=1.1, rate_func=P.ease_in_quad).at(h.cue("leaves")), P.FadeIn(keep, part, run_time=.6).at(h.cue("phi") - .1), P.FadeIn(left, run_time=.6).at(h.cue("the rest")),
           P.FadeIn(law[0], run_time=.6).at(h.cue("nought")), P.FadeIn(law[1], law[3], run_time=.6).at(h.cue("nought") + .4), P.FadeIn(law[2], run_time=.6).at(h.cue("nought") + .4), P.FadeIn(law[4], run_time=.6).at(h.cue("nought") + .8),
           P.FadeIn(nums, run_time=.7).at(h.cue("at most")))
    s.wait(1.3)
    i = s.narrate("bright", "Brighter light is more lumps, and more electrons. Some start deeper and keep less, but not one is faster. Philipp Lenard had measured just that.", **VOICE)
    knob = P.VGroup(P.Circle(u(40), stroke_color="#cfcbff", stroke_width=2.2), P.Line((0, u(12), 0), (0, u(35), 0), stroke_color="#ffffff", stroke_width=3)).move_to(px(200, 104)).rotate(125 * P.DEGREES)
    lamp = words("brightness", 28, "#d6d2ff").move_to(px(200, 172)); most = words("the fastest", 28, "#e6dcc4").move_to(px(1700, 152))
    who = words("Lenard, 1902", 32, WARM).move_to(px(1660, 84))
    s.play(i, to(away, 1, run_time=.6, rate_func=P.ease_in_sine).at(i.start), to(one, 0, run_time=.6).at(i.start + .1), P.FadeOut(keep, part, hf, left, nums, run_time=.5).at(i.start), law.animate(run_time=1.).move_to(px(700, 100)).scale(.8).at(i.start),
           P.FadeIn(knob, lamp, run_time=.5).at(i.start), once(clock, X.time(), i.start), to(ceil, 1, run_time=.8).at(i.cue("not one")), P.FadeIn(most, run_time=.6).at(i.cue("not one") + .3),
           *(P.Rotate(knob, -62 * P.DEGREES, run_time=.35).at(i.start + t) for t in (1.6, 3.3, 5.0)), P.FadeIn(who, run_time=.7).at(i.cue("Philipp")), P.Wait(8.6).at(i.start))
    noise(s, "zinc_crowd", i.start)
    j = s.narrate("colour", "For a faster electron, change the colour: from red, through the rainbow, into the ultraviolet.", **VOICE)
    s.play(j, once(clock, 9e3, j.start), to(ceil, 0, run_time=.5).at(j.start), P.FadeOut(who, most, knob, lamp, run_time=.5).at(j.start),
           bars.animate(run_time=(1, 9), rate_func=P.linear).set_value(1).at(j.cue("faster")).until(j.end + .1), P.Wait(2.).at(j.end))
    noise(s, "zinc_faster", j.end, -.6)

    k = s.narrate("place", "Set each colour in its place, and the lumps make a straight line.", **VOICE)
    axis1 = words("how fast it shakes  \u2192", 28, "#c9bfae").move_to(px(1180, 1000)); axis2 = words("the price of one lump  \u2192", 28, "#c9bfae").rotate(90 * P.DEGREES).move_to(px(112, 560))
    zinc_ = words("zinc: 4.3 eV", 32, "#ffd9a0").move_to(px(420, 236))
    s.play(k, P.FadeOut(law, e43, zero, energy, run_time=.6).at(k.start), to(plate1, 0, run_time=.6).at(k.start), P.FadeIn(axis1, run_time=.6).at(k.cue("place")), P.FadeIn(axis2, run_time=.6).at(k.cue("lumps")), P.FadeIn(zinc_, run_time=.6).at(k.cue("lumps")), to(aside, 1, run_time=2.0).at(k.start + .5), to(axis, 1, run_time=1.4).at(k.start + .8),
           to(rimline, 1, run_time=1.2).at(k.start + .5), to(spread, 1, run_time=2.0).at(k.start + .8), to(line, 1, run_time=(1, 3)).at(k.cue("make") - .1).until(k.end + .4))
    law2 = P.MathTex("E = hf", font_size=42, color=WARM).move_to(px(1078, 404.7)).rotate(27.3 * P.DEGREES)
    s.play(P.FadeIn(law2, run_time=.6), P.Wait(.9))

    # Chicago
    def go(at, n, x, y, w, x2=None, y2=None, w2=None, long=4.):
        """A cut to another picture of his, and a slow way through it."""
        acts = [once(shot, n, at), once(gx, x, at), once(gy, y, at), once(gw, w, at)]
        return acts + [to(v, z, run_time=long, rate_func=P.linear).at(at + .02) for v, z in ((gx, x2), (gy, y2), (gw, w2)) if z is not None]

    room_ = P.Wait(1.5)
    who_ = words("Robert Millikan, Chicago, 1905\u20131915", 34, "#d9efe9").move_to(px(1180, 1000))
    s.play(room_, *go(room_.start, 1, 790, 425, 1480, 700, 415, 1330, long=5.2), to(there, 1, run_time=.7).at(room_.start), to(graph, 0, run_time=.7).at(room_.start), P.FadeOut(axis1, axis2, zinc_, law2, run_time=.5).at(room_.start),
           P.FadeIn(who_, run_time=.7).at(room_.start + .5), he.act((room_.start + 1.1, "mk_b0"), (room_.start + 1.24, "mk_room")))
    l = s.narrate("millikan", "Robert Millikan called the idea reckless, and set out to prove it wrong. He used sodium, which lets its electrons go more cheaply than zinc. After ten years, every point fell on the line.", **VOICE)
    reck, prove, near_, knock, back_, ten, point = l.cue("reckless"), l.cue("prove"), l.cue("He used") - .28, l.cue("electrons"), l.cue("more cheaply") + .1, l.cue("After ten"), l.cue("every point")
    axis3 = words("the price of one lump  \u2192", 28, "#c9bfae").rotate(90 * P.DEGREES).move_to(px(112, 560)); law3 = P.MathTex("E = hf", font_size=42, color=WARM).move_to(px(1078, 404.7)).rotate(27.3 * P.DEGREES)
    sodium = P.VGroup(words("sodium: 1.8 eV", 32, "#ffd9a0"), words("as he measured it", 28, "#e6c79a")).arrange(P.DOWN, buff=.08).move_to(px(1500, 742))
    along_ = words("how fast it shakes  \u2192", 28, "#ffffff").move_to(px(1000, 708)); rest_ = words("the energy left over  \u2192", 28, "#ffffff").rotate(90 * P.DEGREES).move_to(px(256, 396))
    year = words("Millikan, 1916", 36, WARM).move_to(px(560, 190))
    sheet_, taps = point - .12, [point + .05 + .2 * n for n in range(5)] + [l.cue("line") + .05]
    s.play(l, he.act((reck - .15, "mk_shake"), (reck + .75, "mk_room"), (prove - .35, "mk_b1"), (prove - .15, "mk_grab"), (prove + .22, "mk_b2 mk_slid", 6)), P.FadeOut(who_, run_time=.4).at(near_ - .45),
           *go(near_, 2, 768, 432, 1470, 830, 420, 1330, long=3.6),
           blade.act((near_ + .12, "mk_k1"), (near_ + .34, "mk_cut1"), (near_ + .54, "mk_k2"), (near_ + .72, "mk_cut2"), (near_ + .92, "mk_k3"), (near_ + 1.1, "mk_cut3"), (near_ + 1.42, "mk_r1 mk_r2 mk_win", 7)), once(beam, X.time(), knock - .1),
           # back at the picture: what sodium asks
           once(there, 0, back_), once(graph, 1, back_), once(bars, 0, near_), P.FadeIn(axis3, law3, run_time=.4).at(back_ + .02), to(rim, SODIUM, run_time=1.1).at(back_ + .25), P.FadeIn(sodium, run_time=.5).at(back_ + .7),
           # ten years on
           P.FadeOut(axis3, law3, sodium, run_time=.25).at(ten - .32), *go(ten - .05, 3, 800, 420, 1470, 760, 440, 1250, long=2.), once(there, 1, ten - .05), once(graph, 0, ten - .05), once(left_, 1, ten + .1),
           to(over, 1, run_time=.45).at(sheet_ - .3), P.FadeIn(along_, rest_, run_time=.4).at(sheet_ - .1), desk.act((sheet_ + .6, "mk_desk")),
           *(to(p, 1, run_time=.24, rate_func=P.ease_in_quad).at(t) for p, t in zip(points, taps)), to(ink, 1, run_time=.7, rate_func=P.ease_in_out_sine).at(l.cue("line") + .1), P.Wait(1.1).at(l.end))
    for k, t in enumerate(taps):
        noise(s, f"zinc_tap{k + 1}", t, .20)
    noise(s, "zinc_pump", room_.start)
    noise(s, "zinc_slide", prove + .1)
    noise(s, "zinc_shave", near_ + .3)
    # his face, and nothing is said
    face = P.Wait(3.5)
    s.play(face, *(to(k, 0, run_time=.35).at(face.start) for k in (over,)), P.FadeOut(along_, rest_, run_time=.3).at(face.start), *go(face.start - 0, 3, 700, 330, 1180, 690, 310, 1090, long=2.6),
           desk.act((face.start + .9, "mk_deskb"), (face.start + 1.05, "mk_desk"), (face.start + 1.5, "mk_deskb"), (face.start + 1.66, "mk_desk2")),
           to(gx, 930, run_time=.8, rate_func=P.ease_in_sine).at(face.start + 2.7), to(gy, 700, run_time=.8, rate_func=P.ease_in_sine).at(face.start + 2.7), to(gw, 560, run_time=.8, rate_func=P.ease_in_sine).at(face.start + 2.7),
           to(over, 1, run_time=.45).at(face.start + 3.05))
    m = s.narrate("slope", "The slope of that line is a number. Planck had found it in the glow of hot things. Millikan found it in cold metal.", **VOICE)
    old = P.VGroup(words("Planck, from the glow", 32, "#ffb08a"), words("6.55 × 10⁻³⁴ J s", 48, "#ffd0b4")).arrange(P.DOWN, buff=.16).move_to(px(560, 862))
    new = P.VGroup(words("Millikan, from the metal", 32, "#bcd6ff"), words("6.57 × 10⁻³⁴ J s", 48, "#e2ecff")).arrange(P.DOWN, buff=.16).move_to(px(1380, 862))
    letter = P.MathTex("h", font_size=130, color="#ffffff").move_to(px(1040, 340))
    along2 = words("how fast it shakes  \u2192", 28, "#c9bfae").move_to(px(1500, 708)); rest2 = words("the energy left over  \u2192", 28, "#c9bfae").rotate(90 * P.DEGREES).move_to(px(256, 396))
    side1 = words("how much faster it shakes", 28, WARM).move_to(px(1160, 625)); side2 = P.VGroup(words("how much", 28, WARM), words("more is left", 28, WARM)).arrange(P.DOWN, buff=.08, aligned_edge=P.LEFT).move_to(px(1580, 450))
    s.play(m, to(there, 0, run_time=1.).at(m.start), to(graph, 1, run_time=1.).at(m.start), to(dim, .45, run_time=1.).at(m.start), to(axis, 0, run_time=1.).at(m.start), P.FadeIn(along2, rest2, run_time=.6).at(m.start + .6), to(corner, 1, run_time=1.5, rate_func=P.linear).at(m.cue("line")),
           P.FadeIn(side1, run_time=.5).at(m.cue("line") + .4), P.FadeIn(side2, run_time=.5).at(m.cue("number")),
           P.FadeIn(old, run_time=.7).at(m.cue("Planck")), P.FadeIn(new, run_time=.7).at(m.cue("Millikan")), P.Wait(.7).at(m.end))
    o = s.narrate("number", "The same number: h.", **VOICE)
    today = words("today: 6.63 × 10⁻³⁴ J s", 28, "#c9bfae").move_to(px(970, 998))
    s.play(o, P.FadeIn(letter, scale=.6, run_time=.5).at(o.cue("h") - .1), P.FadeIn(today, run_time=.7).at(o.end + .8))
    s.wait(2.9)
    s.play(P.FadeOut(letter, old, new, side1, side2, along2, rest2, today, run_time=.7), to(corner, 0, run_time=.8), *(to(p, 0, run_time=.6) for p in points), to(left_, 0, run_time=.9), to(rimline, 0, run_time=.7), to(dim, 0, run_time=.9), to(axis, 1, run_time=.9), P.FadeIn(P.MathTex("E = hf", font_size=42, color=WARM).move_to(px(1078, 404.7)).rotate(27.3 * P.DEGREES), run_time=.8))
    noise(s, "zinc_air", 0)
    noise(s, "zinc_red1", b.cue("shine"))
    noise(s, "zinc_red2", d.start, .5)
    noise(s, "zinc_absorb", down, .7)
    noise(s, "zinc_anvil", o.start)
    noise(s, "zinc_h", o.cue("h"))                  # the chord of the title once more
    noise(s, "zinc_same", m.start)
    return s


if __name__ == "__main__":
    P.run(P.Film(zinc))
