"""S08_ElasticInelastic, from the owner's AP Physics 1 momentum chapter.

The display begins as kform. The replacement makes karith the live label;
three Transforms update that one object. Times are on the reference's 30 fps
clock. A frozen wait emits only complete frames, including the last hold:
the 42.5-second nominal scene has 1,274 frames in the owner's MP4.
"""

from fractions import Fraction

import numpy as np

import palladion as P
from palladion import (DOWN, GREY_B, LEFT, ORIGIN, WHITE, Circumscribe, Create, DashedLine, FadeIn, FadeOut,
                       GrowFromEdge, Indicate, Line, MathTex, Rectangle, ReplacementTransform, RoundedRectangle,
                       Text, VGroup, Write)
from palladion.morph import Transform

FPS = 30
FRAMES = 1274
HEAVY, LIGHT, TOTAL = "#E8705F", "#4FA3E3", "#F2C14E"
KEC, LOSTC, DIM = "#6FCF8B", "#A98BD6", "#8A8F98"
FURN = GREY_B
SU, CART_DY = 0.78, 0.36
UNIT_P = r"\text{kg}\cdot\text{m/s}"
P_PS = 0.42                       # scene units per metre inside a panel
P_CS = P_PS / SU                  # so a cart keeps its width in metres
P_PTY = 1.10
P_PCY = P_PTY + CART_DY * P_CS
P_CXL, P_CXR = -3.55, 3.55


def _panel_cart(which, cx, speed):
    # At t=1 the carts have travelled one second from their contact pose.
    color, width, side = (HEAVY, 1.10, -1) if which == "A" else (LIGHT, 0.82, 1)
    x = side * (width / 2 + 0.035) / SU + speed
    body = RoundedRectangle(width=width, height=0.58, corner_radius=0.08, stroke_color=color,
                            stroke_width=3.5, fill_color=color, fill_opacity=0.45)
    return body.scale(P_CS).move_to([cx + P_PS * x, P_PCY, 0])


def _panel_track(cx, half=2.65):
    rail = Line(np.array([cx - half, P_PTY, 0.0]),
                np.array([cx + half, P_PTY, 0.0]), color=FURN, stroke_width=3)
    ties = VGroup(*[Line(ORIGIN, DOWN * 0.09, color=FURN, stroke_width=2)
                    .move_to(np.array([x, P_PTY - 0.045, 0.0]))
                    for x in np.arange(cx - half + 0.2, cx + half, 0.40)])
    ties.set_stroke(opacity=0.5)
    return VGroup(rail, ties)


def _money(pre, body, cx, y):
    m = MathTex(pre, body, UNIT_P, color=TOTAL, font_size=26)
    if m.width > 5.9:
        m.scale_to_fit_width(5.9)
    return m.move_to(np.array([cx, y, 0.0]))


def _s07_close():
    """S07's last frame, rebuilt from the same constants so S08 opens on it."""
    sys = Text("system: the two carts, in each panel", font_size=24, color=TOTAL)
    sys.move_to(np.array([0.0, 3.62, 0.0]))
    head = MathTex(r"2\,v'_{Ax} + 1\,v'_{Bx} = 6.0\ ", UNIT_P,
                   color=TOTAL, font_size=32)
    head.move_to(np.array([0.0, 2.95, 0.0]))
    rule = Line(np.array([0.0, 2.55, 0.0]), np.array([0.0, -2.55, 0.0]),
                color=FURN, stroke_width=2).set_stroke(opacity=0.6)
    titL = Text("they bounce apart", font_size=26, color=HEAVY)
    titL.move_to(np.array([P_CXL, 2.25, 0.0]))
    titR = Text("they stick together", font_size=26, color=LIGHT)
    titR.move_to(np.array([P_CXR, 2.25, 0.0]))
    trL, trR = _panel_track(P_CXL), _panel_track(P_CXR)
    cAL = _panel_cart("A", P_CXL, 1.0)
    cBL = _panel_cart("B", P_CXL, 4.0)
    cAR = _panel_cart("A", P_CXR, 2.0)
    cBR = _panel_cart("B", P_CXR, 2.0)

    vL1 = MathTex(r"v'_{Ax} = +1.0\ \text{m/s}", color=HEAVY, font_size=28)
    vL1.move_to(np.array([P_CXL, 0.40, 0.0]))
    vL2 = MathTex(r"v'_{Bx} = +4.0\ \text{m/s}", color=LIGHT, font_size=28)
    vL2.move_to(np.array([P_CXL, -0.35, 0.0]))
    vR1 = MathTex(r"v'_{Ax} = v'_{Bx} = +2.0\ \text{m/s}", color=WHITE, font_size=28)
    vR1.move_to(np.array([P_CXR, 0.40, 0.0]))
    vR2 = Text("a single 3.0 kg lump", font_size=24, color=DIM)
    vR2.move_to(np.array([P_CXR, -0.35, 0.0]))
    aL = _money(r"\text{after: }", r"2(1.0) + 1(4.0) = 6.0\ ", P_CXL, -1.95)
    aR = _money(r"\text{after: }", r"3(2.0) = 6.0\ ", P_CXR, -1.95)
    ask = Text("what quantity is different between them?",
               font_size=34, color=WHITE).move_to(np.array([0.0, -3.20, 0.0]))

    keep = VGroup(sys, head, rule, titL, titR, trL, trR,
                  cAL, cBL, cAR, cBR, vL1, vL2, vR1, vR2)
    return keep, aL, aR, ask


def _hatch(x0, x1, y0, y1, n=6, col=LOSTC):
    """Diagonal fill for a missing-energy gap, clipped to its own box."""
    w, h = x1 - x0, y1 - y0
    out = VGroup()
    step = (w + h) / (n + 1)
    for i in range(1, n + 1):
        s = i * step
        ax, ay = x0 + s, y0
        bx, by = x0 + s - h, y1
        if ax > x1:
            ay += ax - x1
            ax = x1
        if bx < x0:
            by -= x0 - bx
            bx = x0
        out.add(Line(np.array([ax, ay, 0.0]), np.array([bx, by, 0.0]),
                     color=col, stroke_width=2))
    return out



def build():
    scene = P.Scene(fps=FPS)
    items = []
    frame = 0

    def play(start, *animations):
        nonlocal frame
        assert start >= frame
        if start > frame:
            items.append(P.Wait(Fraction(start - frame, FPS)))
        durations = {round(a.run_time * FPS) for a in animations}
        assert len(durations) == 1
        frame = start + durations.pop()
        items.append(animations[0] if len(animations) == 1 else P.Parallel(*animations))

    keep, aL, aR, ask = _s07_close()
    scene.add(keep, aL, aR, ask)

    KY0 = -3.40                 # the bars' common baseline
    KH = 0.20                   # scene units per joule
    BW = 0.50

    def kbar(cx, dx, j_lo, j_hi, col=KEC, op=0.85):
        r = Rectangle(width=BW, height=(j_hi - j_lo) * KH, stroke_width=0,
                      fill_color=col, fill_opacity=op)
        return r.move_to(np.array([cx + dx, KY0 + (j_lo + j_hi) / 2 * KH, 0.0]))

    def jlab(cx, dx, y, txt, col=KEC, fs=26):
        m = MathTex(txt, color=col, font_size=fs)
        return m.move_to(np.array([cx + dx, y, 0.0]), aligned_edge=LEFT)

    # --- s1: the question answered, and the quantity named
    kform = MathTex(r"K = \tfrac{1}{2} m v^2", color=KEC, font_size=30)
    kform.move_to(np.array([0.0, -2.95, 0.0]))
    play(9, FadeOut(ask),
              aL.animate.move_to(np.array([P_CXL, -1.15, 0.0])),
              aR.animate.move_to(np.array([P_CXR, -1.15, 0.0])))
    play(48, Write(kform, run_time=2.0))

    # --- s2: nine joules in, drawn identically in both columns
    barB_L = kbar(P_CXL, -1.80, 0.0, 9.0)
    barB_R = kbar(P_CXR, -1.80, 0.0, 9.0)
    capB_L = Text("before", font_size=22, color=DIM)
    capB_L.move_to(np.array([P_CXL - 1.80, -3.65, 0.0]))
    capB_R = capB_L.copy().move_to(np.array([P_CXR - 1.80, -3.65, 0.0]))
    capA_L = Text("after", font_size=22, color=DIM)
    capA_L.move_to(np.array([P_CXL + 0.30, -3.65, 0.0]))
    capA_R = capA_L.copy().move_to(np.array([P_CXR + 0.30, -3.65, 0.0]))
    numB_L = jlab(P_CXL, -1.10, -1.75, r"9.0\ \text{J}")
    numB_R = jlab(P_CXR, -1.10, -1.75, r"9.0\ \text{J}")
    karith = MathTex(r"\tfrac{1}{2}(2)(3.0)^2 = 9.0\ \text{J}",
                     color=KEC, font_size=26)
    karith.move_to(np.array([0.0, -2.95, 0.0]))
    ref9 = DashedLine(np.array([-5.90, -1.60, 0.0]), np.array([5.90, -1.60, 0.0]),
                      color=WHITE, stroke_width=2, dash_length=0.10)
    ref9.set_stroke(opacity=0.5)

    play(205, FadeIn(capB_L, run_time=1.8), FadeIn(capB_R, run_time=1.8), FadeIn(capA_L, run_time=1.8), FadeIn(capA_R, run_time=1.8),
              GrowFromEdge(barB_L, DOWN, run_time=1.8), GrowFromEdge(barB_R, DOWN, run_time=1.8),
         )
    play(271, ReplacementTransform(kform, karith, run_time=1.6),
              FadeIn(numB_L, run_time=1.6), FadeIn(numB_R, run_time=1.6))
    play(331, Create(ref9, run_time=1.2))

    # --- s3: the bounce column refills to the very same tick
    zoneL = Rectangle(width=5.60, height=1.00).move_to(
        np.array([P_CXL, P_PCY, 0.0]))
    zoneR = Rectangle(width=5.60, height=1.00).move_to(
        np.array([P_CXR, P_PCY, 0.0]))
    # Construction-only guides have a box but no ink. The capture reads
    # scene nodes, so retain each guide explicitly and keep it invisible.
    zoneL.visible = zoneR.visible = False
    scene.add(zoneL, zoneR)
    play(460, Circumscribe(zoneL, color=HEAVY, run_time=1.4))

    seg1 = kbar(P_CXL, 0.30, 0.0, 1.0, op=0.85)
    seg2 = kbar(P_CXL, 0.30, 1.0, 9.0, op=0.55)
    stack = VGroup(seg1, seg2)
    lab1 = jlab(P_CXL, 1.05, -3.30, r"1.0\ \text{J}")
    lab2 = jlab(P_CXL, 1.05, -2.40, r"8.0\ \text{J}")
    k1 = MathTex(r"\tfrac{1}{2}(2)(1.0)^2 = 1.0\ \text{J}",
                 color=KEC, font_size=26).move_to(karith)
    k2 = MathTex(r"\tfrac{1}{2}(1)(4.0)^2 = 8.0\ \text{J}",
                 color=KEC, font_size=26).move_to(karith)
    k3 = MathTex(r"\tfrac{1}{2}(3)(2.0)^2 = 6.0\ \text{J}",
                 color=KEC, font_size=26).move_to(karith)

    play(502, Transform(karith, k1, key="k1", run_time=1.8), GrowFromEdge(seg1, DOWN, run_time=1.8),
              FadeIn(lab1, run_time=1.8))
    play(649, Transform(karith, k2, key="k2", run_time=2.0), GrowFromEdge(seg2, DOWN, run_time=2.0),
              FadeIn(lab2, run_time=2.0))

    topL = Rectangle(width=1.10, height=0.44).move_to(
        np.array([P_CXL + 0.30, -1.60, 0.0]))
    topL.visible = False
    scene.add(topL)
    play(813, Circumscribe(topL, color=KEC, run_time=1.6))
    play(872, Indicate(stack, color=KEC, scale_factor=1.04, run_time=1.6))

    # --- s4: the stick column comes up short
    play(931, Circumscribe(zoneR, color=LIGHT, run_time=1.2))

    barA_R = kbar(P_CXR, 0.30, 0.0, 6.0)
    numA_R = jlab(P_CXR, 0.90, -2.45, r"6.0\ \text{J}")
    play(967, Transform(karith, k3, key="k3", run_time=2.2), GrowFromEdge(barA_R, DOWN, run_time=2.2),
              FadeIn(numA_R, run_time=2.2))

    play(1098, Indicate(barB_R, color=KEC, scale_factor=1.04, run_time=0.9))
    play(1127, Indicate(barA_R, color=KEC, scale_factor=1.04, run_time=0.9))

    gx0, gx1 = P_CXR + 0.05, P_CXR + 0.55
    gap = Rectangle(width=0.50, height=3.0 * KH, stroke_width=0,
                    fill_color=LOSTC, fill_opacity=0.30)
    gap.move_to(np.array([P_CXR + 0.30, KY0 + 7.5 * KH, 0.0]))
    hatch = _hatch(gx0, gx1, KY0 + 6.0 * KH, KY0 + 9.0 * KH, n=6)
    miss = MathTex(r"3.0\ \text{J missing}", color=LOSTC, font_size=26)
    miss.move_to(np.array([P_CXR + 0.90, -1.85, 0.0]), aligned_edge=LEFT)

    play(1156, FadeIn(gap, run_time=1.8), Create(hatch, run_time=1.8), FadeIn(miss, run_time=1.8))
    items.append(P.Wait(Fraction(FRAMES - frame, FPS)))
    scene.timeline = P.Sequential(*items)
    return scene


if __name__ == "__main__":
    P.run(build())
