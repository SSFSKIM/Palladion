"""Asymptotes (AP Calculus AB): vertical asymptotes, removable holes, and horizontal asymptotes as limits."""

import palladion as P

# --------------------------------------------------------------------------- palette & voice
BG = "#0b111e"
PANEL_BG = "#111a2c"
PANEL_BORDER = "#243552"
CARD_BG = "#162238"
INK = "#eef3f9"
MUTED = "#8fa3be"
AXIS_COLOR = "#516684"
GRID_ZERO = "#1d2b44"

CURVE_COLOR = "#4fd1c5"   # luminous teal: f(x)
HOLE_COLOR = "#ffd166"    # warm gold: canceling factor (x + 1) & hole (-1, 1)
VA_COLOR = "#ff6b6b"      # warm coral: vertical asymptote x = 2
HA_COLOR = "#c084fc"      # luminous lavender: horizontal asymptote y = 2

VOICE = dict(provider="elevenlabs", model="eleven_multilingual_v2", voice="JBFqnCBsd6RMkjVDRZzb")

X_CLOSE = (-5.0, 9.0)
X_WIDE = (-38.0, 42.0)
Y_BOUNDS = (-6.0, 10.0)


def f(x):
    """Simplified form of (2x^2 + x - 1) / (x^2 - x - 2) = 2 + 3 / (x - 2), for x != -1."""
    return 2.0 + 3.0 / (x - 2.0)


# --------------------------------------------------------------------------- scene & layout
P.set_theme(background=BG, font="sans-serif")
scene = P.Scene(fps=60, background=BG)

backdrop = P.FullScreenRectangle(
    fill_color=P.RadialGradient("#15233d", "#080d18", focus=0.35 * P.UL),
    fill_opacity=1.0,
    stroke_width=0,
    z_index=-20,
    key="backdrop",
)

page = P.Grid(
    width=13.2,
    height=7.2,
    columns=("1fr", 4.95),
    rows=(0.72, "1fr"),
    column_gap=0.50,
    row_gap=0.32,
    areas=[
        "header header",
        "plot   panel",
    ],
)

# Header bar
hdr_left, hdr_right = page.area("header").columns(("1fr", 2.8), gap=0.3)
title = hdr_left.place(
    P.Text("Asymptotes as Limits", font_size=40, weight=P.BOLD, color=INK, key="title"),
    align=P.LEFT,
)
tag_bg = P.RoundedRectangle(
    width=2.35, height=0.44, corner_radius=0.22,
    fill_color="#17253e", fill_opacity=1.0,
    stroke_color="#2e4469", stroke_width=1.4,
    key="tag_bg",
)
tag_txt = P.Text("AP Calculus AB", font_size=20, weight=P.BOLD, color=MUTED, key="tag_txt")
tag_group = hdr_right.place(P.VGroup(tag_bg, tag_txt), align=P.RIGHT)
hdr_rule = P.Line(
    (page.area("header").x0, page.area("header").y0 - 0.08, 0.0),
    (page.area("header").x1, page.area("header").y0 - 0.08, 0.0),
    color="#21314d",
    stroke_width=1.6,
    key="hdr_rule",
)

# Right-hand glass panel
panel = page.area("panel")
panel_center = ((panel.x0 + panel.x1) / 2.0, (panel.y0 + panel.y1) / 2.0, 0.0)
panel_card = P.RoundedRectangle(
    width=panel.width,
    height=panel.height,
    corner_radius=0.2,
    fill_color=PANEL_BG,
    fill_opacity=0.94,
    stroke_color=PANEL_BORDER,
    stroke_width=1.5,
    shadow=P.Shadow(opacity=0.45, blur=0.35, offset=(0.0, -0.1)),
    z_index=-5,
    key="panel_card",
).move_to(panel_center)

panel_inner = P.Area(panel.x0 + 0.24, panel.y0 + 0.18, panel.x1 - 0.24, panel.y1 - 0.18)
eq_area, facts_area, live_area = panel_inner.rows((1.16, "1fr", 0.66), gap=0.16)

# Subtle divider under equation area
eq_rule = P.Line(
    (panel_inner.x0, eq_area.y0 - 0.08, 0.0),
    (panel_inner.x1, eq_area.y0 - 0.08, 0.0),
    color="#223350",
    stroke_width=1.3,
    key="eq_rule",
)

# Equations placed in eq_area so they share one scale
eq_raw = eq_area.place(
    P.MathTex(
        r"f(x)", "=", r"\frac{2x^2 + x - 1}{x^2 - x - 2}",
        font_size=34, color=INK, key="eq_raw",
    ),
    align=P.ORIGIN,
)
eq_fact = eq_area.place(
    P.MathTex(
        r"f(x)", "=", r"\frac{(2x - 1)(x + 1)}{(x - 2)(x+1)}",
        font_size=34, color=INK, key="eq_fact",
    ),
    align=P.ORIGIN,
)
eq_fact_num_h = eq_fact.select_tex("(x + 1)")
eq_fact_den_h = eq_fact.select_tex("(x+1)")
eq_fact_den_v = eq_fact.select_tex("(x - 2)")
eq_fact_num_h.set_color(HOLE_COLOR)
eq_fact_den_h.set_color(HOLE_COLOR)
eq_fact_den_v.set_color(VA_COLOR)

# Clean glowing underlines well below the denominator factors (no letter collision)
ul_hole = P.Line(
    eq_fact_den_h.get_corner(P.DL) + (0.04, -0.09, 0.0),
    eq_fact_den_h.get_corner(P.DR) + (-0.04, -0.09, 0.0),
    color=HOLE_COLOR, stroke_width=3.6,
    glow=P.Glow(color=HOLE_COLOR, strength=0.45, size=0.10),
    key="ul_hole",
)
ul_va = P.Line(
    eq_fact_den_v.get_corner(P.DL) + (0.04, -0.09, 0.0),
    eq_fact_den_v.get_corner(P.DR) + (-0.04, -0.09, 0.0),
    color=VA_COLOR, stroke_width=3.6,
    glow=P.Glow(color=VA_COLOR, strength=0.45, size=0.10),
    key="ul_va",
)

# Crisp diagonal cancellation slashes across numerator and denominator (x + 1)
slash_num = P.Line(
    eq_fact_num_h.get_corner(P.DL) + (-0.02, -0.02, 0.0),
    eq_fact_num_h.get_corner(P.UR) + (0.02, 0.02, 0.0),
    color=HOLE_COLOR, stroke_width=3.2, z_index=4, key="slash_num",
)
slash_den = P.Line(
    eq_fact_den_h.get_corner(P.DL) + (-0.02, -0.02, 0.0),
    eq_fact_den_h.get_corner(P.UR) + (0.02, 0.02, 0.0),
    color=HOLE_COLOR, stroke_width=3.2, z_index=4, key="slash_den",
)

eq_simp = eq_area.place(
    P.MathTex(
        r"f(x)", "=", r"\frac{2x - 1}{x - 2}", r",\;\; x \neq -1",
        font_size=34, color=INK, key="eq_simp",
    ),
    align=P.ORIGIN,
)
eq_simp.select_tex("x - 2").set_color(VA_COLOR)
eq_simp.select_tex(r"x \neq -1").set_color(HOLE_COLOR)

eq_end = eq_area.place(
    P.MathTex(
        r"f(x)", "=", r"\frac{2x - 1}{x - 2}", r"\;\to\;", r"\frac{2x}{x}", "=", "2",
        font_size=34, color=INK, key="eq_end",
    ),
    align=P.ORIGIN,
)
eq_end.select_tex("x - 2").set_color(VA_COLOR)
eq_end[3].set_color(MUTED)
eq_end[4].set_color(HA_COLOR)
eq_end[5].set_color(MUTED)
eq_end[6].set_color(HA_COLOR)

# Summary fact cards inside facts_area: extra room in the middle row for both one-sided VA limits
fact_slots = facts_area.rows((0.92, "1fr", 0.92), gap=0.14)


def make_fact_card(slot, accent_color, heading_text, math_tex, key_prefix, math_size=28):
    cx = (slot.x0 + slot.x1) / 2.0
    cy = (slot.y0 + slot.y1) / 2.0
    bg = P.RoundedRectangle(
        width=slot.width, height=slot.height, corner_radius=0.12,
        fill_color=CARD_BG, fill_opacity=0.95,
        stroke_color="#243757", stroke_width=1.1,
        key=f"{key_prefix}_bg",
    ).move_to((cx, cy, 0.0))
    bar = P.RoundedRectangle(
        width=0.075, height=slot.height - 0.22, corner_radius=0.035,
        fill_color=accent_color, fill_opacity=1.0, stroke_width=0,
        key=f"{key_prefix}_bar",
    ).move_to((slot.x0 + 0.14, cy, 0.0))
    content = P.Area(slot.x0 + 0.30, slot.y0 + 0.08, slot.x1 - 0.14, slot.y1 - 0.08)
    top_r, bot_r = content.rows((0.26, "1fr"), gap=0.04)
    head = top_r.place(
        P.Text(heading_text, font_size=19, weight=P.BOLD, color=accent_color, key=f"{key_prefix}_head"),
        align=P.LEFT,
    )
    if isinstance(math_tex, (tuple, list)):
        lines = P.Flex(
            *(P.MathTex(t, font_size=math_size, color=INK, key=f"{key_prefix}_math_{i}") for i, t in enumerate(math_tex)),
            direction="column", align="start", gap=0.06,
        )
        formula = bot_r.place(lines, align=P.LEFT)
    else:
        formula = bot_r.place(
            P.MathTex(math_tex, font_size=math_size, color=INK, key=f"{key_prefix}_math"),
            align=P.LEFT,
        )
    return P.Layer(bg, bar, head, formula, key=f"{key_prefix}_card")


card_hole = make_fact_card(
    fact_slots[0], HOLE_COLOR,
    "Removable hole  ·  x = \u22121",
    r"\lim_{x \to -1} f(x) = 1",
    "hole",
)
card_va = make_fact_card(
    fact_slots[1], VA_COLOR,
    "Vertical asymptote  ·  x = 2",
    (
        r"\lim_{x \to 2^{-}} f(x) = -\infty",
        r"\lim_{x \to 2^{+}} f(x) = +\infty",
    ),
    "va",
    math_size=26,
)
card_ha = make_fact_card(
    fact_slots[2], HA_COLOR,
    "Horizontal asymptote  ·  y = 2",
    r"\lim_{x \to \pm\infty} f(x) = 2",
    "ha",
)

# --------------------------------------------------------------------------- plot & live axes
x_view = P.LiveRange(X_CLOSE, X_WIDE)
ax = P.Axes(
    x_range=x_view,
    y_range=Y_BOUNDS,
    within=page.area("plot"),
    names=("$x$", "$y$"),
    numbers=True,
    cross_at=("low", "low"),
    tips=False,
    axis_config={"color": AXIS_COLOR, "stroke_width": 2.2},
    key="axes",
)

# Subtle x = 0 and y = 0 reference hairlines that track the LiveRange
zero_x_line = P.Line(
    ax.c2p(0.0, Y_BOUNDS[0]), ax.c2p(0.0, Y_BOUNDS[1]),
    color=GRID_ZERO, stroke_width=1.4, z_index=-4, key="zero_x",
)
zero_y_line = P.Line(
    ax.c2p(x_view.low, 0.0), ax.c2p(x_view.high, 0.0),
    color=GRID_ZERO, stroke_width=1.4, z_index=-4, key="zero_y",
)

# Two continuous branches clipped cleanly at y in [-6, 10] (f(1.625) = -6, f(2.375) = 10)
left_branch = ax.plot(
    f, x_range=(-50.0, 1.624),
    color=CURVE_COLOR, stroke_width=4.6,
    glow=P.Glow(color=CURVE_COLOR, strength=0.32, size=0.14),
    z_index=1, key="left_branch",
)
right_branch = ax.plot(
    f, x_range=(2.376, 50.0),
    color=CURVE_COLOR, stroke_width=4.6,
    glow=P.Glow(color=CURVE_COLOR, strength=0.32, size=0.14),
    z_index=1, key="right_branch",
)

# Hole at (-1, 1) and approaching trackers
hx_l = P.ValueTracker(-3.2, key="hx_l")
hx_r = P.ValueTracker(0.5, key="hx_r")
hole_dot_l = P.Dot(
    ax.c2p(hx_l.value, f(hx_l.value)), radius=0.085, color=HOLE_COLOR,
    glow=P.Glow(color=HOLE_COLOR, strength=0.6, size=0.15), z_index=4, key="hole_dot_l",
)
hole_dot_r = P.Dot(
    ax.c2p(hx_r.value, f(hx_r.value)), radius=0.085, color=HOLE_COLOR,
    glow=P.Glow(color=HOLE_COLOR, strength=0.6, size=0.15), z_index=4, key="hole_dot_r",
)
hole_ring = P.Circle(
    radius=0.115,
    stroke_color=HOLE_COLOR, stroke_width=3.6,
    fill_color=BG, fill_opacity=1.0,
    z_index=5, key="hole_ring",
).move_to(ax.c2p(-1.0, 1.0))

hole_tag_txt = P.MathTex(r"(-1,\, 1)", font_size=26, color=HOLE_COLOR, key="hole_tag_txt")
hole_tag_bg = P.RoundedRectangle(
    width=1.22, height=0.42, corner_radius=0.08,
    fill_color=BG, fill_opacity=0.88, stroke_color=HOLE_COLOR, stroke_width=1.2,
    key="hole_tag_bg",
)
hole_tag = P.VGroup(hole_tag_bg, hole_tag_txt).move_to(ax.c2p(-2.55, -0.55))
hole_leader = P.Line(
    hole_tag.live.get_top() + 0.04 * P.RIGHT,
    ax.c2p(-1.12, 0.86),
    color=HOLE_COLOR, stroke_width=1.8, z_index=3, key="hole_leader",
)

# Vertical asymptote x = 2
va_line = P.DashedLine(
    ax.c2p(2.0, Y_BOUNDS[0]), ax.c2p(2.0, Y_BOUNDS[1]),
    dash_length=0.18, color=VA_COLOR, stroke_width=3.2,
    glow=P.Glow(color=VA_COLOR, strength=0.35, size=0.14),
    z_index=2, key="va_line",
)
va_tag_txt = P.MathTex("x = 2", font_size=28, color=VA_COLOR, key="va_tag_txt")
va_tag_bg = P.RoundedRectangle(
    width=1.18, height=0.44, corner_radius=0.08,
    fill_color=BG, fill_opacity=0.88, stroke_color=VA_COLOR, stroke_width=1.3,
    key="va_tag_bg",
)
va_tag = P.VGroup(va_tag_bg, va_tag_txt).move_to(ax.c2p(2.0, 8.6) + (-0.82, 0.0, 0.0))

# Explicit one-sided branch end labels on the plot (clear of curve & badges)
va_neg_lbl = P.MathTex(
    r"f(x) \to -\infty", font_size=24, color=VA_COLOR, z_index=4, key="va_neg_lbl",
).move_to(ax.c2p(2.0, -4.4) + (-1.82, 0.0, 0.0))
va_pos_lbl = P.MathTex(
    r"f(x) \to +\infty", font_size=24, color=VA_COLOR, z_index=4, key="va_pos_lbl",
).move_to(ax.c2p(2.0, 8.6) + (1.28, 0.0, 0.0))

# VA approach probes (left plunges to -5.5, right shoots to +9.5)
va_lx = P.ValueTracker(0.5, key="va_lx")
va_rx = P.ValueTracker(5.2, key="va_rx")
va_dot_l = P.Dot(
    ax.c2p(va_lx.value, f(va_lx.value)), radius=0.095, color=VA_COLOR,
    glow=P.Glow(color=VA_COLOR, strength=0.7, size=0.18), z_index=6, key="va_dot_l",
)
va_dot_r = P.Dot(
    ax.c2p(va_rx.value, f(va_rx.value)), radius=0.095, color=VA_COLOR,
    glow=P.Glow(color=VA_COLOR, strength=0.7, size=0.18), z_index=6, key="va_dot_r",
)

# Horizontal asymptote y = 2
ha_line = P.DashedLine(
    ax.c2p(x_view.low, 2.0), ax.c2p(x_view.high, 2.0),
    dash_length=0.18, color=HA_COLOR, stroke_width=3.2,
    glow=P.Glow(color=HA_COLOR, strength=0.35, size=0.14),
    z_index=2, key="ha_line",
)
ha_tag_txt = P.MathTex("y = 2", font_size=28, color=HA_COLOR, key="ha_tag_txt")
ha_tag_bg = P.RoundedRectangle(
    width=1.18, height=0.44, corner_radius=0.08,
    fill_color=BG, fill_opacity=0.88, stroke_color=HA_COLOR, stroke_width=1.3,
    key="ha_tag_bg",
)
plot_area = page.area("plot")
ha_tag = P.VGroup(ha_tag_bg, ha_tag_txt).move_to(
    (plot_area.x1 - 0.78, ax.c2p(2.0, 0.55)[1], 0.0)
)

# HA end-behavior probes (both tails lock onto y = 2)
ha_rx = P.ValueTracker(4.5, key="ha_rx")
ha_lx = P.ValueTracker(-3.0, key="ha_lx")
ha_dot_r = P.Dot(
    ax.c2p(ha_rx.value, f(ha_rx.value)), radius=0.095, color=HA_COLOR,
    glow=P.Glow(color=HA_COLOR, strength=0.7, size=0.18), z_index=6, key="ha_dot_r",
)
ha_dot_l = P.Dot(
    ax.c2p(ha_lx.value, f(ha_lx.value)), radius=0.09, color=HA_COLOR,
    glow=P.Glow(color=HA_COLOR, strength=0.55, size=0.15), z_index=6, key="ha_dot_l",
)
ha_gap_r = P.Line(
    ax.c2p(ha_rx.value, 2.0), ax.c2p(ha_rx.value, f(ha_rx.value)),
    color=HA_COLOR, stroke_width=3.2, z_index=5, key="ha_gap_r",
)

# Live readout footer inside panel_card
live_bg = P.RoundedRectangle(
    width=live_area.width, height=live_area.height, corner_radius=0.12,
    fill_color="#0e1728", fill_opacity=1.0,
    stroke_color="#263a5c", stroke_width=1.2,
    key="live_bg",
).move_to(((live_area.x0 + live_area.x1) / 2.0, (live_area.y0 + live_area.y1) / 2.0, 0.0))

live_inner = P.Area(live_area.x0 + 0.14, live_area.y0 + 0.06, live_area.x1 - 0.14, live_area.y1 - 0.06)


def make_readout_pair(x_expr, y_expr, x_range_val, y_range_val, color, key_prefix):
    x_lbl = P.MathTex("x =", font_size=26, color=MUTED, key=f"{key_prefix}_xlbl")
    x_num = P.DecimalNumber(
        x_expr, num_decimal_places=2, value_range=x_range_val,
        font_size=26, color=color, key=f"{key_prefix}_x",
    )
    sep = P.MathTex(r"\cdot", font_size=26, color="#526a92", key=f"{key_prefix}_sep")
    y_lbl = P.MathTex("f(x) =", font_size=26, color=MUTED, key=f"{key_prefix}_ylbl")
    y_num = P.DecimalNumber(
        y_expr, num_decimal_places=2, value_range=y_range_val,
        include_sign=True, font_size=26, color=color, key=f"{key_prefix}_y",
    )
    ro = P.Readout(x_lbl, " ", x_num, "  ", sep, "  ", y_lbl, " ", y_num, font_size=26, color=INK, key=f"{key_prefix}_ro")
    return live_inner.place(ro, align=P.ORIGIN)


ro_hole = make_readout_pair(hx_l.value, f(hx_l.value), (-5, 5), (-5, 5), HOLE_COLOR, "ro_hole")
ro_va_l = make_readout_pair(va_lx.value, f(va_lx.value), (-5, 5), (-10, 10), VA_COLOR, "ro_val")
ro_va_r = make_readout_pair(va_rx.value, f(va_rx.value), (-5, 10), (-10, 12), VA_COLOR, "ro_var")
ro_ha_r = make_readout_pair(ha_rx.value, f(ha_rx.value), (0, 50), (0, 10), HA_COLOR, "ro_har")

# --------------------------------------------------------------------------- narration & timeline
scene.add(backdrop)

# Part 1: Intro & Factoring (~0s - 11.5s)
v_intro = scene.narrate(
    "intro",
    "An asymptote isn't just a line a curve avoids — it is a limit. "
    "Take this rational function. Factor numerator and denominator, "
    "and two zeros appear below: negative one and two.",
    **VOICE,
)
scene.play(
    v_intro,
    P.FadeIn(title, tag_group, hdr_rule, panel_card, eq_rule, ax, zero_x_line, zero_y_line, run_time=0.8),
    P.Sequential(
        P.Parallel(
            P.Create(left_branch, run_time=1.4),
            P.Create(right_branch, run_time=1.4),
        ).at(v_intro.cue("curve avoids")),
        P.FadeIn(eq_raw, run_time=0.65).at(v_intro.cue("rational function")),
        P.TransformMatchingTex(eq_raw, eq_fact, run_time=1.1).at(v_intro.cue("Factor")),
        P.Create(ul_hole, run_time=0.38).at(v_intro.cue("negative one")),
        P.Create(ul_va, run_time=0.38).at(v_intro.cue("and two", 2)),
    ),
)

# Part 2: Removable Hole at x = -1 (~11.5s - 21.5s)
v_hole = scene.narrate(
    "hole",
    "Not every denominator zero is an asymptote. Because x plus one cancels, "
    "the limit at negative one stays finite, equal to one. "
    "That leaves a hole, not a wall.",
    **VOICE,
)
scene.play(
    v_hole,
    P.Sequential(
        P.FadeOut(ul_hole, ul_va, run_time=0.35),
        P.Parallel(
            P.Create(slash_num, run_time=0.32),
            P.Create(slash_den, run_time=0.32),
        ).at(v_hole.cue("x plus one")),
        P.Parallel(
            P.FadeOut(slash_num, slash_den, run_time=0.22),
            P.TransformMatchingTex(eq_raw, eq_simp, run_time=0.75),
        ).at(v_hole.cue("cancels"), late=1.0),
        P.FadeIn(hole_dot_l, hole_dot_r, live_bg, ro_hole, run_time=0.35).at(v_hole.cue("limit"), late=1.0),
        P.Parallel(
            hx_l.animate(run_time=1.9, rate_func=P.rate_functions.ease_in_out_cubic).set_value(-1.02),
            hx_r.animate(run_time=1.9, rate_func=P.rate_functions.ease_in_out_cubic).set_value(-0.98),
        ),
        P.Parallel(
            P.FadeOut(hole_dot_l, hole_dot_r, ro_hole, live_bg, run_time=0.35),
            P.GrowFromCenter(hole_ring, run_time=0.5),
            P.FadeIn(hole_leader, hole_tag, card_hole, run_time=0.6),
        ).at(v_hole.cue("leaves a hole"), late=1.0),
    ),
)

# Part 3: Vertical Asymptote at x = 2 (~21.5s - 34.5s)
v_va = scene.narrate(
    "va",
    "At x equals two, the factor stays. Approach from the left and the curve "
    "plunges toward negative infinity; from the right, it shoots toward positive infinity. "
    "That unbounded limit defines the vertical asymptote.",
    **VOICE,
)
scene.play(
    v_va,
    P.Sequential(
        P.Parallel(
            P.Create(va_line, run_time=0.9),
            P.FadeIn(va_tag, run_time=0.6),
        ).at(v_va.cue("x equals two")),
        P.FadeIn(va_dot_l, live_bg, ro_va_l, run_time=0.35).at(v_va.cue("from the left")),
        P.Parallel(
            va_lx.animate(run_time=2.1, rate_func=P.rate_functions.ease_in_out_cubic).set_value(1.60),
            P.FadeIn(va_neg_lbl, run_time=0.45).at(v_va.cue("negative infinity")),
        ),
        P.Parallel(
            P.FadeOut(va_dot_l, ro_va_l, run_time=0.3),
            P.FadeIn(va_dot_r, ro_va_r, run_time=0.35),
        ).at(v_va.cue("from the right"), late=1.0),
        P.Parallel(
            va_rx.animate(run_time=2.1, rate_func=P.rate_functions.ease_in_out_cubic).set_value(2.40),
            P.FadeIn(va_pos_lbl, run_time=0.45).at(v_va.cue("positive infinity")),
        ),
        P.Parallel(
            P.FadeOut(va_dot_r, ro_va_r, live_bg, run_time=0.4),
            P.FadeIn(card_va, run_time=0.65),
        ).at(v_va.cue("vertical asymptote"), late=1.0),
    ),
)

# Part 4: Horizontal Asymptote y = 2 & LiveRange zoom-out (~34.5s - 49s)
v_ha = scene.narrate(
    "ha",
    "Now let x grow without bound. The leading terms dominate, so the ratio settles to two. "
    "Zoom out, and every local twist shrinks away — both tails lock onto y equals two, "
    "the horizontal asymptote.",
    **VOICE,
)
scene.play(
    v_ha,
    P.Sequential(
        P.TransformMatchingTex(eq_raw, eq_end, run_time=0.95).at(v_ha.cue("leading terms")),
        P.Parallel(
            P.Create(ha_line, run_time=0.95),
            P.FadeIn(ha_tag, ha_dot_r, ha_dot_l, ha_gap_r, live_bg, ro_ha_r, run_time=0.55),
        ).at(v_ha.cue("settles to two"), late=1.0),
        P.Parallel(
            P.FadeOut(hole_leader, hole_tag, va_neg_lbl, va_pos_lbl, run_time=0.45),
            hole_ring.animate(run_time=1.0).scale(0.58),
            x_view.to(X_WIDE, run_time=3.2),
            ha_rx.animate(run_time=3.6, rate_func=P.rate_functions.ease_in_out_cubic).set_value(38.0),
            ha_lx.animate(run_time=3.6, rate_func=P.rate_functions.ease_in_out_cubic).set_value(-34.0),
        ).at(v_ha.cue("Zoom out"), late=1.0),
        P.FadeIn(card_ha, run_time=0.7).at(v_ha.cue("horizontal asymptote"), late=1.0),
    ),
)

scene.wait(1.5)
P.run(scene)
