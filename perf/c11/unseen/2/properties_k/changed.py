"""Magnitude and Properties of the Equilibrium Constant K (AP Chemistry).

A ~52-second narrated science lesson at 60 fps, 16:9:
  1. Magnitude of K (K << 1, K ~ 1, K >> 1) on a logarithmic scale centered at K = 1,
     coupled to a live equilibrium reaction chamber and concentration ratio bar.
  2. Property 1 — Reversing a reaction: K_rev = 1/K mirrors across K = 1.
  3. Property 2 — Scaling coefficients by n: K_new = K^n scales distance from 1 by n.
  4. Property 3 — Adding reaction steps: K_net = K_1 * K_2 adds shifts along the log scale,
     ending with a three-card visual summary anchored over the K = 1 fulcrum.
"""

import math
import numpy as np
import palladion as P
from palladion import expr as X

# --------------------------------------------------------------------------- palette & theme
BG_TOP, BG_BOT = "#101b2d", "#070c15"
CARD_TOP, CARD_BOT = "#15243a", "#0e192a"
CARD_EDGE = "#2c4666"
CHAMBER_TOP, CHAMBER_BOT = "#111e32", "#0a1322"
CHAMBER_EDGE = "#385a82"

CYAN_A = "#45c4f5"       # Reactants [A]
CYAN_HI = "#c2f0ff"

AMBER_B = "#ffb74a"      # Products [B]
AMBER_HI = "#fff1cc"

FULCRUM = "#6ee7c8"      # K = 1 pivot
INK = "#f2f6fb"
MUTED = "#92a8c2"
DIM = "#4a627d"

CORAL = "#ff7676"        # Property 1: Reverse (1/K)
VIOLET = "#b58cff"       # Property 2: Scale (K^n)
EMERALD = "#57e3b6"      # Property 3: Add (K1 * K2)

VOICE = dict(
    provider="elevenlabs",
    model="eleven_multilingual_v2",
    voice="JBFqnCBsd6RMkjVDRZzb",
)

LN10 = math.log(10.0)


def panel_box(area, top=CARD_TOP, bot=CARD_BOT, edge=CARD_EDGE, radius=0.22, accent=None):
    """Elevated dark-glass card fitted to an area, with optional top accent stripe."""
    cx = area.x0 + area.width / 2
    cy = area.y0 + area.height / 2
    box = P.RoundedRectangle(
        width=area.width,
        height=area.height,
        corner_radius=radius,
        fill_color=P.LinearGradient(top, bot),
        fill_opacity=0.96,
        stroke_color=edge,
        stroke_width=1.6,
        shadow=P.Shadow(blur=0.35, opacity=0.45, offset=(0.0, -0.14)),
    ).move_to((cx, cy, 0.0))
    if accent is None:
        return box
    bar = P.RoundedRectangle(
        width=area.width - 2 * radius,
        height=0.065,
        corner_radius=0.03,
        fill_color=accent,
        fill_opacity=1.0,
        stroke_width=0,
    ).move_to((cx, area.y1 - 0.04, 0.0))
    return P.VGroup(box, bar)


def make_particles(inner_area, frac_b, count=48):
    """48 glossy equilibrium particles with continuous thermal drift and live A <-> B conversion."""
    rng = np.random.default_rng(42)
    cols, rows = 8, 6
    dx = inner_area.width / cols
    dy = inner_area.height / rows

    order = rng.permutation(count)
    thresholds = (order + 0.5) / count

    particles = P.VGroup()
    t = X.time()
    for idx in range(count):
        c = idx % cols
        r = idx // cols
        bx = inner_area.x0 + (c + 0.5) * dx + rng.uniform(-0.22 * dx, 0.22 * dx)
        by = inner_area.y0 + (r + 0.5) * dy + rng.uniform(-0.22 * dy, 0.22 * dy)
        bx = float(np.clip(bx, inner_area.x0 + 0.22, inner_area.x1 - 0.22))
        by = float(np.clip(by, inner_area.y0 + 0.22, inner_area.y1 - 0.22))

        wx = float(rng.uniform(1.1, 2.3))
        wy = float(rng.uniform(1.1, 2.3))
        px = float(rng.uniform(0, P.TAU))
        py = float(rng.uniform(0, P.TAU))
        amp = float(rng.uniform(0.028, 0.048))
        rad = float(rng.uniform(0.086, 0.104))

        u_i = float(thresholds[idx])
        w = X.minimum(X.maximum((frac_b - u_i) / 0.025 + 0.5, 0.0), 1.0)
        core_col = P.interpolate_color(CYAN_A, AMBER_B, w)
        hi_col = P.interpolate_color(CYAN_HI, AMBER_HI, w)

        pos = (bx + amp * X.sin(wx * t + px), by + amp * X.cos(wy * t + py), 0.0)
        dot = P.Circle(
            radius=rad,
            fill_color=P.RadialGradient(hi_col, core_col, focus=0.35 * P.UL),
            fill_opacity=0.95,
            stroke_width=0,
        ).move_to(pos)
        particles.add(dot)
    return particles


def build():
    P.set_theme(font="Noto Sans", number_font="Noto Sans Mono", background=BG_BOT)
    scene = P.Scene(fps=60, background=BG_BOT)

    # ------------------------------------------------------------------ background atmosphere
    bg = P.FullScreenRectangle(
        fill_color=P.LinearGradient(BG_TOP, BG_BOT),
        fill_opacity=1.0,
        stroke_width=0,
    )
    ambient_left = P.Circle(
        4.6,
        fill_color=P.RadialGradient((CYAN_A, 0.085), (CYAN_A, 0.0)),
        fill_opacity=1.0,
        stroke_width=0,
        blend="screen",
    ).move_to((-4.8, -1.8, 0.0))
    ambient_right = P.Circle(
        4.6,
        fill_color=P.RadialGradient((AMBER_B, 0.085), (AMBER_B, 0.0)),
        fill_opacity=1.0,
        stroke_width=0,
        blend="screen",
    ).move_to((4.8, -1.8, 0.0))
    scene.add(bg, ambient_left, ambient_right)

    # ------------------------------------------------------------------ master layout grids
    page = P.Grid(
        width=13.2,
        height=7.3,
        columns=(5.65, "1fr"),
        rows=(0.98, 3.66, "1fr"),
        column_gap=0.48,
        row_gap=0.18,
        areas=[
            "header  eq_top",
            "chamber panel",
            "scale   scale",
        ],
    )
    header_area = page.area("header")
    eq_top_area = page.area("eq_top")
    chamber_area = page.area("chamber")
    panel_area = page.area("panel")
    scale_area = page.area("scale")

    # Wide upper stage for Parts 2-4a (leaves extra open headroom above the log scale!)
    wide_card_area = P.Area(chamber_area.x0, chamber_area.y0 + 0.58, panel_area.x1, chamber_area.y1)

    # Summary 3-card grid sharing the main stage row
    summary_grid = P.Grid(
        width=13.2,
        height=7.3,
        columns=("1fr", "1fr", "1fr"),
        rows=(0.98, 3.66, "1fr"),
        column_gap=0.38,
        row_gap=0.18,
        areas=[
            "s_head s_head s_head",
            "card1  card2  card3",
            "s_bot  s_bot  s_bot",
        ],
    )

    # ------------------------------------------------------------------ header
    title = P.Text("Magnitude & Properties of K", font_size=27, weight=P.BOLD, color=INK)
    subtitle = P.Text("AP Chemistry  ·  Chemical Equilibrium", font_size=14, color=MUTED)
    header_stack = header_area.place(
        P.Flex(title, subtitle, direction="column", gap=0.14, align="start"),
        align=P.LEFT,
    )

    # Top-right core definition pill (Part 1) and Geometry subtitle pill (Parts 2-4)
    rxn_pill_bg = P.RoundedRectangle(
        width=eq_top_area.width,
        height=0.80,
        corner_radius=0.16,
        fill_color="#122136",
        fill_opacity=0.92,
        stroke_color=CARD_EDGE,
        stroke_width=1.4,
    ).move_to((eq_top_area.x0 + eq_top_area.width / 2, eq_top_area.y0 + eq_top_area.height / 2, 0.0))

    eq_rxn = P.MathTex(r"A", r"\rightleftharpoons", r"B", font_size=30)
    eq_rxn[0].set_color(CYAN_A)
    eq_rxn[1].set_color(MUTED)
    eq_rxn[2].set_color(AMBER_B)
    eq_sep = P.Line(P.UP * 0.22, P.DOWN * 0.22, color=DIM, stroke_width=1.8)
    eq_def = P.MathTex(r"K", r"=", r"\frac{[B]}{[A]}", font_size=30)
    eq_def[0].set_color(INK)
    eq_def[1].set_color(MUTED)
    eq_def.select_tex("B").set_color(AMBER_B)
    eq_def.select_tex("A").set_color(CYAN_A)
    eq_top_content = eq_top_area.place(
        P.Flex(eq_rxn, eq_sep, eq_def, direction="row", gap=0.45, align="center", justify="center"),
        align=P.ORIGIN,
    )

    geo_pill_text = eq_top_area.place(
        P.Text("Algebraic Rules  =  Geometry Around K = 1", font_size=19, weight=P.BOLD, color=FULCRUM),
        align=P.ORIGIN,
    )

    # ------------------------------------------------------------------ live exponent tracker p = log10(K)
    p = P.ValueTracker(0.0)
    frac_b = 1.0 / (1.0 + X.exp(-p.value * LN10))
    frac_a = 1.0 - frac_b

    # ------------------------------------------------------------------ Part 1 left: reaction chamber + mix bar
    chamber_card = panel_box(chamber_area, top=CHAMBER_TOP, bot=CHAMBER_BOT, edge=CHAMBER_EDGE)
    ch_head, ch_body, ch_bar_area = chamber_area.rows((0.46, "1fr", 0.84), gap=0.06)

    ch_head_pad = P.Area(ch_head.x0 + 0.26, ch_head.y0, ch_head.x1 - 0.26, ch_head.y1)
    ch_head_l, ch_head_r = ch_head_pad.columns((2.7, "1fr"), gap=0.16)
    ch_label = ch_head_l.place(P.Text("EQUILIBRIUM MIXTURE", font_size=15, weight=P.BOLD, color=MUTED), align=P.LEFT)

    leg_a = P.VGroup(P.Dot(radius=0.068, color=CYAN_A), P.Text("A (react.)", font_size=14, color=CYAN_A)).arrange(P.RIGHT, buff=0.08)
    leg_b = P.VGroup(P.Dot(radius=0.068, color=AMBER_B), P.Text("B (prod.)", font_size=14, color=AMBER_B)).arrange(P.RIGHT, buff=0.08)
    ch_legend = ch_head_r.place(
        P.Flex(leg_a, leg_b, direction="row", gap=0.22, align="center", justify="end"),
        align=P.RIGHT,
    )

    vessel_area = P.Area(ch_body.x0 + 0.24, ch_body.y0 + 0.02, ch_body.x1 - 0.24, ch_body.y1 - 0.02)
    vessel_cx = vessel_area.x0 + vessel_area.width / 2
    vessel_cy = vessel_area.y0 + vessel_area.height / 2
    vessel_bg = P.RoundedRectangle(
        width=vessel_area.width,
        height=vessel_area.height,
        corner_radius=0.16,
        fill_color="#08101c",
        fill_opacity=0.94,
        stroke_color="#254060",
        stroke_width=1.4,
        shadow=P.Shadow(inner=True, blur=0.25, opacity=0.55),
    ).move_to((vessel_cx, vessel_cy, 0.0))
    vessel_sheen = P.Line(
        (vessel_area.x0 + 0.35, vessel_area.y1 - 0.04, 0.0),
        (vessel_area.x1 - 0.35, vessel_area.y1 - 0.04, 0.0),
        color="#9ad3ff",
        stroke_width=1.2,
        stroke_opacity=0.18,
    )

    particles = make_particles(vessel_area, frac_b, count=48)

    # Live composition ratio bar below the vessel
    bar_pad = P.Area(ch_bar_area.x0 + 0.26, ch_bar_area.y0 + 0.14, ch_bar_area.x1 - 0.26, ch_bar_area.y1 - 0.02)
    bar_y = bar_pad.y1 - 0.14
    bar_x0, bar_x1 = bar_pad.x0, bar_pad.x1
    bar_mid_x = (bar_x0 + bar_x1) / 2
    bar_h = 0.20
    split_x = bar_x0 + (bar_x1 - bar_x0) * frac_a

    bar_track = P.RoundedRectangle(
        width=bar_x1 - bar_x0,
        height=bar_h,
        corner_radius=0.08,
        fill_color="#0b1524",
        fill_opacity=1.0,
        stroke_color="#263e5c",
        stroke_width=1.0,
    ).move_to((bar_mid_x, bar_y, 0.0))

    bar_a = P.Polygon(
        (bar_x0, bar_y - bar_h / 2, 0.0),
        (split_x, bar_y - bar_h / 2, 0.0),
        (split_x, bar_y + bar_h / 2, 0.0),
        (bar_x0, bar_y + bar_h / 2, 0.0),
        fill_color=CYAN_A,
        fill_opacity=0.92,
        stroke_width=0,
    )
    bar_b = P.Polygon(
        (split_x, bar_y - bar_h / 2, 0.0),
        (bar_x1, bar_y - bar_h / 2, 0.0),
        (bar_x1, bar_y + bar_h / 2, 0.0),
        (split_x, bar_y + bar_h / 2, 0.0),
        fill_color=AMBER_B,
        fill_opacity=0.92,
        stroke_width=0,
    )
    bar_clip = P.RoundedRectangle(
        width=bar_x1 - bar_x0,
        height=bar_h,
        corner_radius=0.08,
    ).move_to((bar_mid_x, bar_y, 0.0))
    bar_fill_layer = P.Layer(bar_a, bar_b, clip=bar_clip)
    bar_mid_tick = P.Line(
        (bar_mid_x, bar_y - bar_h / 2 - 0.05, 0.0),
        (bar_mid_x, bar_y + bar_h / 2 + 0.05, 0.0),
        color=FULCRUM,
        stroke_width=1.4,
        stroke_opacity=0.55,
    )
    bar_divider = P.Line(
        (split_x, bar_y - bar_h / 2 - 0.03, 0.0),
        (split_x, bar_y + bar_h / 2 + 0.03, 0.0),
        color=INK,
        stroke_width=2.2,
    )

    pct_row = P.Area(bar_pad.x0, bar_pad.y0, bar_pad.x1, bar_y - 0.14)
    num_a = P.DecimalNumber(100.0 * frac_a, num_decimal_places=1, value_range=(0, 100), unit="%", font="Noto Sans Mono", font_size=21, color=CYAN_A)
    num_b = P.DecimalNumber(100.0 * frac_b, num_decimal_places=1, value_range=(0, 100), unit="%", font="Noto Sans Mono", font_size=21, color=AMBER_B)
    readout_a = pct_row.place(P.Readout("[A] ", num_a, font_size=20, color=CYAN_A), align=P.LEFT)
    readout_b = pct_row.place(P.Readout("[B] ", num_b, font_size=20, color=AMBER_B), align=P.RIGHT)

    chamber_group = P.Group(
        chamber_card, ch_label, ch_legend, vessel_bg, vessel_sheen, particles,
        bar_track, bar_fill_layer, bar_mid_tick, bar_divider, readout_a, readout_b,
    )

    # ------------------------------------------------------------------ Part 1 right: Live K + 3 regimes
    right_card = panel_box(panel_area)
    p_inner = P.Area(panel_area.x0 + 0.30, panel_area.y0 + 0.22, panel_area.x1 - 0.30, panel_area.y1 - 0.20)
    p1_top, p1_mid = p_inner.rows((1.02, "1fr"), gap=0.14)

    k_base = P.MathTex(r"K = 10", font_size=50, color=INK)
    p_exp = P.DecimalNumber(
        p.value,
        num_decimal_places=1,
        value_range=(-6, 6),
        include_sign=True,
        font_size=28,
        color=FULCRUM,
    )
    k_base_placed = p1_top.place(k_base, align=P.ORIGIN).shift(0.42 * P.LEFT + 0.12 * P.UP)
    p_exp.next_to(k_base_placed, P.UR, buff=0.03).shift(0.20 * P.DOWN)

    p1_sub = P.Text("K > 0 always  ·  1 is the dividing line", font_size=16, color=MUTED)
    p1_sub.next_to(k_base_placed, P.DOWN, buff=0.14).set_x(p1_top.x0 + p1_top.width / 2)

    r_rows = p1_mid.rows(3, gap=0.11)
    REGIMES = [
        (r"K \ll 1", "Reactant-favored", "Mixture stays mostly A", CYAN_A, -3.0),
        (r"K \approx 1", "Comparable amounts", "Significant A and B present", FULCRUM, 0.0),
        (r"K \gg 1", "Product-favored", "Proceeds nearly to completion", AMBER_B, 3.0),
    ]
    regime_pills = P.Group()
    for area_r, (tex_r, head_r, desc_r, col_r, center_p) in zip(r_rows, REGIMES):
        if center_p < 0:
            active = X.minimum(X.maximum((-p.value - 0.6) / 1.2, 0.0), 1.0)
        elif center_p > 0:
            active = X.minimum(X.maximum((p.value - 0.6) / 1.2, 0.0), 1.0)
        else:
            active = X.maximum(1.0 - X.abs(p.value) / 1.2, 0.0)

        pill_bg = P.RoundedRectangle(
            width=area_r.width,
            height=area_r.height,
            corner_radius=0.13,
            fill_color=P.interpolate_color("#0e1929", col_r, 0.15 * active),
            fill_opacity=0.95,
            stroke_color=P.interpolate_color("#21354f", col_r, 0.88 * active),
            stroke_width=1.4 + 1.5 * active,
        ).move_to((area_r.x0 + area_r.width / 2, area_r.y0 + area_r.height / 2, 0.0))

        inner_r = P.Area(area_r.x0 + 0.22, area_r.y0 + 0.05, area_r.x1 - 0.20, area_r.y1 - 0.05)
        left_col, right_col = inner_r.columns((1.55, "1fr"), gap=0.18)
        r_math = left_col.place(P.MathTex(tex_r, font_size=26, color=col_r), align=P.LEFT)
        r_head = P.Text(head_r, font_size=17.5, weight=P.BOLD, color=INK)
        r_desc = P.Text(desc_r, font_size=13, color=MUTED)
        r_text = right_col.place(P.Flex(r_head, r_desc, direction="column", gap=0.08, align="start"), align=P.LEFT)
        regime_pills.add(P.Group(pill_bg, r_math, r_text))

    part1_right = P.Group(right_card, k_base_placed, p_exp, p1_sub, regime_pills)

    # ------------------------------------------------------------------ bottom hero: logarithmic K-scale
    axis_y = scale_area.y0 + 0.86
    axis_x0 = scale_area.x0 + 0.48
    axis_x1 = scale_area.x1 - 0.48
    axis_len = axis_x1 - axis_x0

    scale = P.NumberLine(
        x_range=(-6, 6, 1),
        length=axis_len,
        include_ticks=False,
        include_numbers=False,
        color=DIM,
        stroke_width=2.6,
    ).move_to(((axis_x0 + axis_x1) / 2, axis_y, 0.0))

    left_track = P.Rectangle(
        width=axis_len / 2,
        height=0.14,
        fill_color=P.LinearGradient((CYAN_A, 0.34), (CYAN_A, 0.05), direction=P.RIGHT),
        fill_opacity=1.0,
        stroke_width=0,
    ).move_to((axis_x0 + axis_len / 4, axis_y, 0.0))
    right_track = P.Rectangle(
        width=axis_len / 2,
        height=0.14,
        fill_color=P.LinearGradient((AMBER_B, 0.05), (AMBER_B, 0.34), direction=P.RIGHT),
        fill_opacity=1.0,
        stroke_width=0,
    ).move_to((axis_x0 + 3 * axis_len / 4, axis_y, 0.0))

    ticks = P.VGroup()
    tick_labels = P.VGroup()
    for exp_i in range(-6, 7):
        pt = scale.n2p(exp_i)
        is_zero = (exp_i == 0)
        is_major = (exp_i % 2 == 0)
        h = 0.24 if is_zero else (0.14 if is_major else 0.075)
        col = FULCRUM if is_zero else (INK if is_major else DIM)
        sw = 3.2 if is_zero else (2.0 if is_major else 1.2)
        ticks.add(P.Line(pt + h * P.UP, pt + h * P.DOWN, color=col, stroke_width=sw))
        if is_major:
            tex_str = "1" if is_zero else rf"10^{{{exp_i}}}"
            fs = 30 if is_zero else 24
            lbl_col = FULCRUM if is_zero else MUTED
            lbl = P.MathTex(tex_str, font_size=fs, color=lbl_col)
            lbl.move_to((pt[0], axis_y - 0.42, 0.0))
            tick_labels.add(lbl)

    fulcrum_pt = scale.n2p(0)
    fulcrum_line = P.Line(
        fulcrum_pt + 0.28 * P.DOWN,
        fulcrum_pt + 1.22 * P.UP,
        color=FULCRUM,
        stroke_width=2.0,
        stroke_opacity=0.58,
    )
    fulcrum_diamond = P.Square(
        side_length=0.14,
        fill_color=FULCRUM,
        fill_opacity=1.0,
        stroke_width=0,
        glow=P.Glow(color=FULCRUM, strength=1.25, size=0.30),
    ).rotate(P.PI / 4).move_to(fulcrum_pt)

    flank_left = P.Text("←  Reactants favored (K < 1)", font_size=17, color=CYAN_A)
    flank_left.move_to((scale.n2p(-3.5)[0], scale_area.y0 + 0.08, 0.0))
    flank_mid = P.Text("fulcrum  K = 1", font_size=16, weight=P.BOLD, color=FULCRUM)
    flank_mid.move_to((fulcrum_pt[0], scale_area.y0 + 0.08, 0.0))
    flank_right = P.Text("Products favored (K > 1)  →", font_size=17, color=AMBER_B)
    flank_right.move_to((scale.n2p(3.5)[0], scale_area.y0 + 0.08, 0.0))

    scale_group = P.VGroup(
        left_track, right_track, scale, ticks, tick_labels,
        fulcrum_line, fulcrum_diamond, flank_left, flank_mid, flank_right,
    )

    beacon_pt = scale.n2p(p.value)
    beacon_col = P.interpolate_color(CYAN_A, AMBER_B, frac_b)
    beacon_halo = P.Circle(
        radius=0.30,
        fill_color=P.RadialGradient((beacon_col, 0.78), (beacon_col, 0.0)),
        fill_opacity=1.0,
        stroke_width=0,
        blend="screen",
    ).move_to(beacon_pt)
    beacon_dot = P.Circle(
        radius=0.115,
        fill_color=INK,
        fill_opacity=1.0,
        stroke_color=beacon_col,
        stroke_width=3.2,
    ).move_to(beacon_pt)
    beacon = P.VGroup(beacon_halo, beacon_dot)

    # ------------------------------------------------------------------ Wide derivation deck (Parts 2-4a)
    wide_card_bg = panel_box(wide_card_area)
    w_inner = P.Area(wide_card_area.x0 + 0.38, wide_card_area.y0 + 0.18, wide_card_area.x1 - 0.38, wide_card_area.y1 - 0.22)
    w_left, w_right = w_inner.columns((7.6, "1fr"), gap=0.42)

    # Bridge banner shown inside wide_card_bg during the Part 1 -> Part 2 transition
    bridge_accent = P.RoundedRectangle(
        width=wide_card_area.width - 0.44,
        height=0.065,
        corner_radius=0.03,
        fill_color=FULCRUM,
        fill_opacity=1.0,
        stroke_width=0,
    ).move_to((wide_card_area.x0 + wide_card_area.width / 2, wide_card_area.y1 - 0.04, 0.0))
    bridge_kicker = P.Text("THE LOG-SCALE INSIGHT", font_size=16, weight=P.BOLD, color=FULCRUM)
    bridge_main = P.Text("Every algebraic rule for K is simple geometry around K = 1", font_size=28, weight=P.BOLD, color=INK)
    bridge_sub = P.Text("Reverse (mirror)   ·   Scale coefficients (stretch)   ·   Add steps (shift)", font_size=17, color=MUTED)
    bridge_content = w_inner.place(
        P.Flex(bridge_kicker, bridge_main, bridge_sub, direction="column", gap=0.22, align="center"),
        align=P.ORIGIN,
    )

    # Vertical hairline divider inside wide card
    w_div_x = (w_left.x1 + w_right.x0) / 2
    wide_divider = P.Line(
        (w_div_x, w_inner.y0 + 0.14, 0.0),
        (w_div_x, w_inner.y1 - 0.14, 0.0),
        color="#233a57",
        stroke_width=1.4,
    )

    def wide_accent(col):
        return P.RoundedRectangle(
            width=wide_card_area.width - 0.44,
            height=0.065,
            corner_radius=0.03,
            fill_color=col,
            fill_opacity=1.0,
            stroke_width=0,
        ).move_to((wide_card_area.x0 + wide_card_area.width / 2, wide_card_area.y1 - 0.04, 0.0))

    # ---- Property 1: Reverse (1/K)
    p2_accent = wide_accent(CORAL)
    p2_tag = P.Text("PROPERTY 1  ·  REVERSE THE REACTION", font_size=15.5, weight=P.BOLD, color=CORAL)
    p2_eq1 = P.MathTex(r"A \rightleftharpoons B", r"\quad\longrightarrow\quad", r"K = \frac{[B]}{[A]} = 10^{3}", font_size=31, color=INK)
    p2_eq1[1].set_color(DIM)
    p2_eq1[2].set_color(AMBER_B)

    p2_eq2 = P.MathTex(r"B \rightleftharpoons A", r"\quad\longrightarrow\quad", r"K_{\text{rev}} = \frac{[A]}{[B]} = \frac{1}{K} = 10^{-3}", font_size=31, color=INK)
    p2_eq2[1].set_color(CORAL)
    p2_eq2[2].set_color(CYAN_A)

    p2_left_box = w_left.place(
        P.Flex(p2_tag, p2_eq1, p2_eq2, direction="column", gap=0.22, align="start"),
        align=P.LEFT,
    )

    p2_rule = P.MathTex(r"K_{\text{rev}} = \frac{1}{K} = K^{-1}", font_size=36, color=CORAL)
    p2_explain = P.Text("Products and reactants swap roles, flipping the sign of the exponent — a mirror across 1.", font_size=16.5, color=MUTED)
    p2_right_box = w_right.place(
        P.Flex(p2_rule, p2_explain, direction="column", gap=0.20, align="start"),
        align=P.LEFT,
    )

    # Spacious mirror arc & symmetric distance ticks above the log scale
    pt_p3, pt_m3 = scale.n2p(3), scale.n2p(-3)
    ghost_p3 = P.Circle(radius=0.095, fill_color=AMBER_B, fill_opacity=0.45, stroke_color=AMBER_B, stroke_width=2.0).move_to(pt_p3)
    mirror_arc = P.CurvedArrow(
        pt_p3 + 0.20 * P.UP,
        pt_m3 + 0.20 * P.UP,
        angle=0.60,
        color=CORAL,
        stroke_width=4.5,
    )
    mirror_lbl = P.MathTex(r"K_{\text{rev}} = \frac{1}{K} \;\;(\text{mirror across } 1)", font_size=26, color=CORAL)
    mirror_lbl.move_to((fulcrum_pt[0], axis_y + 1.66, 0.0))
    mirror_d_r = P.MathTex(r"+3", font_size=22, color=AMBER_B).move_to((scale.n2p(1.5)[0], axis_y + 0.38, 0.0))
    mirror_d_l = P.MathTex(r"-3", font_size=22, color=CYAN_A).move_to((scale.n2p(-1.5)[0], axis_y + 0.38, 0.0))

    # ---- Property 2: Scale by n (K^n) — symmetric bilateral stretch on both sides of K = 1
    p3_accent = wide_accent(VIOLET)
    p3_tag = P.Text("PROPERTY 2  ·  MULTIPLY COEFFICIENTS BY n", font_size=15.5, weight=P.BOLD, color=VIOLET)
    p3_eq1 = P.MathTex(r"A \rightleftharpoons B", r"\quad\longrightarrow\quad", r"K = \frac{[B]}{[A]} = 10^{2}", font_size=28, color=INK)
    p3_eq1[1].set_color(DIM)
    p3_eq1[2].set_color(AMBER_B)

    p3_eq2 = P.MathTex(r"2A \rightleftharpoons 2B", r"\quad\longrightarrow\quad", r"K_{\text{new}} = \frac{[B]^{2}}{[A]^{2}} = K^{2} = 10^{4}", font_size=28, color=INK)
    p3_eq2[1].set_color(VIOLET)
    p3_eq2[2].set_color(VIOLET)

    p3_eq3 = P.MathTex(r"\text{If } K < 1:", r"\quad", r"(10^{-2})^{2} = 10^{-4}\;\text{ (pushes left)}", font_size=25, color=CYAN_A)
    p3_eq3[0].set_color(MUTED)

    p3_left_box = w_left.place(
        P.Flex(p3_tag, p3_eq1, p3_eq2, p3_eq3, direction="column", gap=0.14, align="start"),
        align=P.LEFT,
    )

    p3_rule = P.MathTex(r"K_{\text{new}} = K^{n}", font_size=38, color=VIOLET)
    p3_explain = P.Text("Coefficients become exponents, scaling distance from 1 by n — outward on both sides.", font_size=16.5, color=MUTED)
    p3_right_box = w_right.place(
        P.Flex(p3_rule, p3_explain, direction="column", gap=0.20, align="start"),
        align=P.LEFT,
    )

    # Bilateral stretching vectors above the log scale (+2 -> +4 right, -2 -> -4 left!)
    vec_y1 = axis_y + 0.56
    vec_y2 = axis_y + 1.14
    vec_end_x = scale.n2p(p.value)[0]
    vec_end_x_l = scale.n2p(-p.value)[0]

    scale_vec_base = P.Arrow(
        (fulcrum_pt[0], vec_y1, 0.0),
        (scale.n2p(2)[0], vec_y1, 0.0),
        buff=0,
        color=MUTED,
        stroke_width=3.2,
        max_tip_length_to_length_ratio=0.12,
    )
    scale_vec_live = P.Arrow(
        (fulcrum_pt[0], vec_y2, 0.0),
        (vec_end_x, vec_y2, 0.0),
        buff=0,
        color=VIOLET,
        stroke_width=4.8,
        max_tip_length_to_length_ratio=0.09,
    )
    scale_lbl_1 = P.MathTex(r"10^{2}\;(+2)", font_size=22, color=MUTED).move_to((scale.n2p(2)[0] + 0.88, vec_y1, 0.0))
    scale_lbl_2 = P.MathTex(r"\times 2 \;\longrightarrow\; 10^{4}\;(+4)", font_size=24, color=VIOLET).move_to((scale.n2p(2.2)[0], vec_y2 + 0.42, 0.0))
    scale_drop_4 = P.Line(
        (scale.n2p(4)[0], vec_y2 - 0.06, 0.0),
        (scale.n2p(4)[0], axis_y + 0.22, 0.0),
        color=VIOLET,
        stroke_width=1.8,
        stroke_opacity=0.55,
    )

    # Left-side K < 1 mirror vector & live cyan twin beacon
    scale_vec_base_l = P.Arrow(
        (fulcrum_pt[0], vec_y1, 0.0),
        (scale.n2p(-2)[0], vec_y1, 0.0),
        buff=0,
        color=MUTED,
        stroke_width=3.2,
        max_tip_length_to_length_ratio=0.12,
    )
    scale_vec_live_l = P.Arrow(
        (fulcrum_pt[0], vec_y2, 0.0),
        (vec_end_x_l, vec_y2, 0.0),
        buff=0,
        color=CYAN_A,
        stroke_width=4.8,
        max_tip_length_to_length_ratio=0.09,
    )
    scale_lbl_1_l = P.MathTex(r"10^{-2}\;(-2)", font_size=22, color=MUTED).move_to((scale.n2p(-2)[0] - 0.96, vec_y1, 0.0))
    scale_lbl_2_l = P.MathTex(r"\times 2 \;\longrightarrow\; 10^{-4}\;(-4)", font_size=24, color=CYAN_A).move_to((scale.n2p(-2.2)[0], vec_y2 + 0.42, 0.0))
    scale_drop_m4 = P.Line(
        (scale.n2p(-4)[0], vec_y2 - 0.06, 0.0),
        (scale.n2p(-4)[0], axis_y + 0.22, 0.0),
        color=CYAN_A,
        stroke_width=1.8,
        stroke_opacity=0.55,
    )
    beacon_l_pt = scale.n2p(-p.value)
    beacon_l = P.VGroup(
        P.Circle(
            radius=0.30,
            fill_color=P.RadialGradient((CYAN_A, 0.78), (CYAN_A, 0.0)),
            fill_opacity=1.0,
            stroke_width=0,
            blend="screen",
        ).move_to(beacon_l_pt),
        P.Circle(
            radius=0.115,
            fill_color=INK,
            fill_opacity=1.0,
            stroke_color=CYAN_A,
            stroke_width=3.2,
        ).move_to(beacon_l_pt),
    )

    # ---- Property 3: Add reaction steps (K1 * K2)
    p4_accent = wide_accent(EMERALD)
    p4_tag = P.Text("PROPERTY 3  ·  ADD REACTION STEPS", font_size=15.5, weight=P.BOLD, color=EMERALD)
    p4_s1 = P.MathTex(r"\text{Step 1:}\quad A \rightleftharpoons B", r"\qquad", r"K_1 = \frac{[B]}{[A]} = 10^{4}", font_size=27, color=INK)
    p4_s1[2].set_color(EMERALD)
    p4_s2 = P.MathTex(r"\text{Step 2:}\quad B \rightleftharpoons C", r"\qquad", r"K_2 = \frac{[C]}{[B]} = 10^{-1}", font_size=27, color=INK)
    p4_s2[2].set_color(CYAN_A)
    p4_rule_line = P.Line(P.LEFT * 3.1, P.RIGHT * 3.1, color=DIM, stroke_width=1.6)
    p4_net = P.MathTex(r"\text{Net:}\quad\;\;\; A \rightleftharpoons C", r"\qquad", r"K_{\text{net}} = K_1 \cdot K_2 = 10^{3}", font_size=28, color=INK)
    p4_net[2].set_color(AMBER_B)

    p4_left_box = w_left.place(
        P.Flex(p4_tag, p4_s1, p4_s2, p4_rule_line, p4_net, direction="column", gap=0.11, align="start"),
        align=P.LEFT,
    )

    p4_rule = P.MathTex(r"K_{\text{net}} = K_1 \cdot K_2", font_size=36, color=EMERALD)
    p4_cancel = P.MathTex(r"\frac{[B]}{[A]} \cdot \frac{[C]}{[B]} = \frac{[C]}{[A]}", font_size=28, color=INK)
    p4_cancel.select_tex("[B]").set_color(FULCRUM)
    p4_explain = P.Text("Intermediate B cancels, so multiplying K's adds their shifts along the log scale.", font_size=15.5, color=MUTED)
    p4_right_box = w_right.place(
        P.Flex(p4_rule, p4_cancel, p4_explain, direction="column", gap=0.19, align="start"),
        align=P.LEFT,
    )

    # Step arrows on the log scale: +4 right, then -1 left -> lands at +3
    step1_arrow = P.Arrow(
        (fulcrum_pt[0], axis_y + 0.54, 0.0),
        (scale.n2p(4)[0], axis_y + 0.54, 0.0),
        buff=0,
        color=EMERALD,
        stroke_width=4.4,
        max_tip_length_to_length_ratio=0.08,
    )
    step1_lbl = P.MathTex(r"K_1 = 10^{4}\;(+4)", font_size=23, color=EMERALD).move_to((scale.n2p(2)[0], axis_y + 0.88, 0.0))
    step_turn_line = P.Line(
        (scale.n2p(4)[0], axis_y + 0.58, 0.0),
        (scale.n2p(4)[0], axis_y + 1.26, 0.0),
        color=DIM,
        stroke_width=1.6,
        stroke_opacity=0.80,
    )
    step2_arrow = P.Arrow(
        (scale.n2p(4)[0], axis_y + 1.28, 0.0),
        (scale.n2p(3)[0], axis_y + 1.28, 0.0),
        buff=0,
        color=CYAN_A,
        stroke_width=4.4,
        max_tip_length_to_length_ratio=0.22,
    )
    step2_lbl = P.MathTex(r"\times\, K_2 = 10^{-1}\;(-1)", font_size=23, color=CYAN_A).move_to((scale.n2p(4.45)[0], axis_y + 1.62, 0.0))
    step_land_pin = P.Line(
        (scale.n2p(3)[0], axis_y + 1.22, 0.0),
        (scale.n2p(3)[0], axis_y + 0.24, 0.0),
        color=AMBER_B,
        stroke_width=1.8,
        stroke_opacity=0.65,
    )
    net_ring = P.Circle(
        radius=0.19,
        fill_opacity=0,
        stroke_color=AMBER_B,
        stroke_width=3.2,
        glow=P.Glow(color=AMBER_B, strength=1.2, size=0.24),
    ).move_to(scale.n2p(3))

    # ------------------------------------------------------------------ Part 4b: Three-card synthesis (grid-aligned rows!)
    SUMMARY_DATA = [
        ("card1", "REVERSE", r"K_{\text{rev}} = \frac{1}{K}", "Mirror across K = 1", "Sign of exponent flips", CORAL),
        ("card2", "SCALE BY n", r"K_{\text{new}} = K^{n}", "Stretch distance by n", "Exponent multiplies by n", VIOLET),
        ("card3", "ADD STEPS", r"K_{\text{net}} = K_1 \cdot K_2", "Add steps on log scale", "Exponents add together", EMERALD),
    ]
    summary_cards = P.Group()
    for area_name, tag_s, tex_s, geom_s, sub_s, col_s in SUMMARY_DATA:
        a = summary_grid.area(area_name)
        card_bg = panel_box(a, accent=col_s)
        inner_s = P.Area(a.x0 + 0.28, a.y0 + 0.26, a.x1 - 0.28, a.y1 - 0.30)
        r_tag, r_eq, r_geom, r_sub = inner_s.rows((0.46, 1.40, 0.56, 0.50), gap=0.06)
        t1 = r_tag.place(P.Text(tag_s, font_size=18, weight=P.BOLD, color=col_s), align=P.ORIGIN)
        t2 = r_eq.place(P.MathTex(tex_s, font_size=38, color=INK), align=P.ORIGIN)
        t3 = r_geom.place(P.Text(geom_s, font_size=20, weight=P.BOLD, color=col_s), align=P.ORIGIN)
        t4 = r_sub.place(P.Text(sub_s, font_size=15.5, color=MUTED), align=P.ORIGIN)
        summary_cards.add(P.Group(card_bg, t1, t2, t3, t4))

    # ------------------------------------------------------------------ NARRATION & TIMELINE
    # Part 1 (~18.5s)
    v1 = scene.narrate(
        "magnitude",
        "An equilibrium constant K compares products to reactants. "
        "Because K is always positive, one, not zero, is the dividing line. "
        "When K is far below one, the mixture stays mostly reactants. "
        "Near one, both appear in comparable amounts. "
        "And when K is far above one, the reaction runs nearly to completion, packed with products.",
        **VOICE,
    )
    scene.play(
        v1,
        P.FadeIn(header_stack, scale_group, run_time=0.7),
        P.FadeIn(chamber_group, part1_right, beacon, run_time=0.9).at(v1.cue("constant")),
        P.FadeIn(rxn_pill_bg, eq_top_content, run_time=0.7).at(v1.cue("compares")),
        P.Sequential(
            P.Indicate(fulcrum_diamond, scale_factor=1.55, color=FULCRUM, run_time=0.9).at(v1.cue("one, not zero")),
            p.animate(run_time=1.8).set_value(-3.0).at(v1.cue("far below")),
            p.animate(run_time=1.5).set_value(0.0).at(v1.cue("Near one")),
            p.animate(run_time=1.8).set_value(3.0).at(v1.cue("far above")),
        ),
    )

    # Part 2 (~12s): Transition to geometry around 1 -> Reverse (1/K)
    v2 = scene.narrate(
        "reverse",
        "On a log scale, every rule for K is geometry around one. "
        "Reverse a reaction, and products swap with reactants, so K inverts to one over K, "
        "mirroring across one, from ten to the third to ten to the minus three.",
        **VOICE,
    )
    scene.play(
        v2,
        P.Sequential(
            P.Parallel(
                P.FadeOut(chamber_group, part1_right, eq_top_content, run_time=0.5),
                P.FadeIn(geo_pill_text, wide_card_bg, bridge_accent, bridge_content, run_time=0.55),
                P.Indicate(fulcrum_diamond, scale_factor=1.45, color=FULCRUM, run_time=0.9),
            ),
            P.FadeOut(bridge_accent, bridge_content, run_time=0.35).at(v2.cue("Reverse") - 0.35),
            P.FadeIn(wide_divider, p2_accent, p2_tag, p2_eq1, ghost_p3, mirror_d_r, run_time=0.5),
            P.FadeIn(p2_eq2, p2_rule, run_time=0.55).at(v2.cue("inverts")),
            P.Parallel(
                P.Create(mirror_arc, run_time=1.2),
                P.FadeIn(mirror_lbl, mirror_d_l, p2_explain, run_time=0.7),
                p.animate(run_time=1.4).set_value(-3.0),
            ).at(v2.cue("mirroring")),
        ),
    )

    # Part 3 (~11.5s): Scale coefficients by n (K^n) — both K > 1 and K < 1
    v3 = scene.narrate(
        "scale",
        "Multiply coefficients by two, and K is squared. "
        "Its distance from one doubles on either side: "
        "ten squared stretches to ten to the fourth, while ten to the minus two shrinks to ten to the minus four.",
        **VOICE,
    )
    scene.play(
        v3,
        P.Sequential(
            P.Parallel(
                P.FadeOut(p2_accent, p2_left_box, p2_right_box, ghost_p3, mirror_arc, mirror_lbl, mirror_d_r, mirror_d_l, run_time=0.45),
                p.animate(run_time=0.75).set_value(2.0),
            ),
            P.FadeIn(p3_accent, p3_tag, p3_eq1, scale_vec_base, scale_lbl_1, scale_vec_base_l, scale_lbl_1_l, beacon_l, run_time=0.5),
            P.FadeIn(p3_eq2, p3_rule, scale_vec_live, scale_vec_live_l, run_time=0.5).at(v3.cue("K is squared")),
            P.Parallel(
                p.animate(run_time=1.45).set_value(4.0),
                P.FadeIn(scale_lbl_2, scale_lbl_2_l, p3_eq3, p3_explain, run_time=0.7),
            ).at(v3.cue("doubles")),
            P.FadeIn(scale_drop_4, scale_drop_m4, run_time=0.3),
        ),
    )

    # Part 4 (~11.5s): Add two steps -> Three-card closing synthesis
    v4 = scene.narrate(
        "combine",
        "Add two steps, and their constants multiply, adding their shifts along the axis. "
        "Reverse to invert, scale to raise a power, add to multiply: "
        "every property of K pivots around one.",
        **VOICE,
    )
    scene.play(
        v4,
        P.Sequential(
            P.FadeOut(
                p3_accent, p3_left_box, p3_right_box,
                scale_vec_base, scale_vec_live, scale_lbl_1, scale_lbl_2, scale_drop_4,
                scale_vec_base_l, scale_vec_live_l, scale_lbl_1_l, scale_lbl_2_l, scale_drop_m4, beacon_l,
                run_time=0.4,
            ),
            P.FadeIn(p4_accent, p4_tag, p4_s1, step1_arrow, step1_lbl, run_time=0.5),
            P.Parallel(
                P.FadeIn(p4_s2, p4_rule_line, p4_net, p4_rule, p4_cancel, p4_explain, step_turn_line, run_time=0.55),
                P.Create(step2_arrow, run_time=0.7),
                P.FadeIn(step2_lbl, run_time=0.5),
                p.animate(run_time=0.9).set_value(3.0),
            ).at(v4.cue("adding")),
            P.FadeIn(step_land_pin, net_ring, run_time=0.35),
            P.FadeOut(
                wide_card_bg, wide_divider, p4_accent, p4_left_box, p4_right_box,
                step1_arrow, step1_lbl, step_turn_line, step2_arrow, step2_lbl, step_land_pin, net_ring, beacon,
                run_time=0.45,
            ).at(v4.cue("Reverse")),
            P.FadeIn(summary_cards[0], shift=0.16 * P.UP, run_time=0.45),
            P.FadeIn(summary_cards[1], shift=0.16 * P.UP, run_time=0.45).at(v4.cue("scale")),
            P.FadeIn(summary_cards[2], shift=0.16 * P.UP, run_time=0.45).at(v4.cue("add to multiply")),
            P.Indicate(fulcrum_diamond, scale_factor=1.55, color=FULCRUM, run_time=0.85).at(v4.cue("pivots")),
        ),
    )

    scene.wait(0.8)
    return scene


if __name__ == "__main__":
    P.run(build())
