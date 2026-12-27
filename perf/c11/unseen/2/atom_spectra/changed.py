"""Bohr Atom Spectra (AP Physics 2) — complete 4-line visible Balmer series (n=3..6 -> 2)."""

import math
import palladion as P
from palladion import expr as X

# ---------------------------------------------------------------------------
# Physics model: Bohr hydrogen atom (all energies and wavelengths derived)
# ---------------------------------------------------------------------------
RYDBERG_EV = 13.6
HC_EV_NM = 1239.84193
LEVELS = (1, 2, 3, 4, 5, 6)
BALMER = ((3, 2), (4, 2), (5, 2), (6, 2))
LAM_MIN, LAM_MAX = 380.0, 720.0


def energy_ev(n: int) -> float:
    return -RYDBERG_EV / (n * n)


def transition_data(ni: int, nf: int) -> dict:
    de = abs(energy_ev(ni) - energy_ev(nf))
    lam = HC_EV_NM / de
    return {"ni": ni, "nf": nf, "dE": de, "lam": lam, "color": wavelength_to_hex(lam)}


def wavelength_to_hex(nm: float) -> str:
    """Physically grounded visible-spectrum RGB hex for wavelength in nm."""
    if nm < 380 or nm > 740:
        return "#ffffff"
    if nm < 440:
        r, g, b = -(nm - 440) / (440 - 380), 0.0, 1.0
    elif nm < 490:
        r, g, b = 0.0, (nm - 440) / (490 - 440), 1.0
    elif nm < 510:
        r, g, b = 0.0, 1.0, -(nm - 510) / (510 - 490)
    elif nm < 580:
        r, g, b = (nm - 510) / (580 - 510), 1.0, 0.0
    elif nm < 645:
        r, g, b = 1.0, -(nm - 645) / (645 - 580), 0.0
    else:
        r, g, b = 1.0, 0.0, 0.0

    if nm < 420:
        f = 0.35 + 0.65 * (nm - 380) / 40.0
    elif nm > 700:
        f = 0.35 + 0.65 * (740 - nm) / 40.0
    else:
        f = 1.0

    gamma = 0.80
    cr = (r * f) ** gamma if r > 0 else 0.0
    cg = (g * f) ** gamma if g > 0 else 0.0
    cb = (b * f) ** gamma if b > 0 else 0.0
    # Lift H-delta (410 nm) violet and H-gamma (434 nm) blue so both read cleanly on dark slate
    if 400 <= nm < 425:
        cr = max(cr, 0.64)
        cg = max(cg, 0.30)
        cb = 1.0
    elif 425 <= nm <= 448:
        cr = max(cr, 0.32)
        cg = max(cg, 0.44)
        cb = 1.0
    elif 645 <= nm <= 670:
        cg = max(cg, 0.18)
        cb = max(cb, 0.28)
    return f"#{int(round(cr * 255)):02x}{int(round(cg * 255)):02x}{int(round(cb * 255)):02x}"


TRANSITIONS = [transition_data(ni, nf) for ni, nf in BALMER]

# ---------------------------------------------------------------------------
# Palette & voice
# ---------------------------------------------------------------------------
INK = "#eef4ff"
MUTED = "#8fa5cc"
SUBTLE = "#4d648f"
PANEL_FILL = "#0d1629"
PANEL_STROKE = "#24375c"
ORBIT_IDLE = "#2f4773"
ORBIT_LIT = "#7ec4ff"
ELECTRON_COL = "#74f3ff"

VOICE = dict(provider="elevenlabs", model="eleven_multilingual_v2", voice="JBFqnCBsd6RMkjVDRZzb")

# ---------------------------------------------------------------------------
# Scene & layout
# ---------------------------------------------------------------------------
P.set_theme(font="Noto Sans", number_font="Noto Sans", background="#070b15")
scene = P.Scene(fps=60, background="#070b15")

backdrop = P.FullScreenRectangle(
    fill_color=P.RadialGradient("#13203d", "#070b15", focus=(-0.22, 0.14)),
    fill_opacity=1,
    stroke_width=0,
    z_index=-20,
)

page = P.Grid(
    width=13.5,
    height=7.48,
    columns=("0.96fr", "1.20fr"),
    rows=(0.76, "1fr", 1.98),
    column_gap=0.38,
    row_gap=0.24,
    areas=[
        "title  formula",
        "atom   levels",
        "spec   spec",
    ],
)

title_area = page.area("title")
formula_area = page.area("formula")
atom_area = page.area("atom")
levels_area = page.area("levels")
spec_area = page.area("spec")


def make_card(area, z=-10):
    return P.RoundedRectangle(
        width=area.width,
        height=area.height,
        corner_radius=0.18,
        fill_color=PANEL_FILL,
        fill_opacity=0.84,
        stroke_color=PANEL_STROKE,
        stroke_width=1.4,
        shadow=P.Shadow(color="#000000", opacity=0.38, blur=0.26, offset=(0.0, -0.10)),
        z_index=z,
    ).move_to((0.5 * (area.x0 + area.x1), 0.5 * (area.y0 + area.y1), 0.0))


atom_card = make_card(atom_area)
levels_card = make_card(levels_area)
spec_card = make_card(spec_area)

# ---------------------------------------------------------------------------
# Header: title + active equation
# ---------------------------------------------------------------------------
title_main = P.Text("Bohr Atom Spectra", font_size=26, weight=P.BOLD, color=INK)
title_tag = P.Text("Hydrogen · AP Physics 2", font_size=14, color=MUTED)
header_left = title_area.place(
    P.Flex(title_main, title_tag, direction="row", gap=0.16, align="baseline"),
    align=P.LEFT,
)

eq_energy, eq_photon = (
    formula_area.place(P.MathTex(tex, font_size=30, color=INK), align=P.RIGHT)
    for tex in (
        r"E_n = -\frac{13.6}{n^2}\,\text{eV}",
        r"\Delta E = |E_f - E_i| = hf = \frac{hc}{\lambda}",
    )
)

# ---------------------------------------------------------------------------
# Left Panel: Bohr Hydrogen Atom (6 quantized orbits, nucleus, live electron)
# ---------------------------------------------------------------------------
atom_hdr = P.Text("BOHR ORBITS", font_size=18, weight=P.BOLD, color=MUTED)
atom_hdr.move_to((atom_area.x0 + 0.28 + atom_hdr.width / 2, atom_area.y1 - 0.28, 0.0))

ATOM_CX = 0.5 * (atom_area.x0 + atom_area.x1)
ATOM_CY = atom_area.y0 + atom_area.height * 0.455
ATOM_CENTER = (ATOM_CX, ATOM_CY, 0.0)

ORBIT_R = {1: 0.36, 2: 0.62, 3: 0.89, 4: 1.16, 5: 1.44, 6: 1.72}

# Glowing proton nucleus
nucleus_halo = P.Circle(
    0.24,
    fill_color=P.RadialGradient(("#ff9642", 0.45), ("#ff5436", 0.0)),
    fill_opacity=1,
    stroke_width=0,
    blend="screen",
    z_index=1,
).move_to(ATOM_CENTER)
nucleus = P.Circle(
    0.125,
    fill_color=P.RadialGradient("#fff6d4", "#ff9b3d", "#d93d2b", focus=0.35 * P.UL),
    fill_opacity=1,
    stroke_width=0,
    glow=P.Glow(color="#ff7a33", size=0.20, strength=1.25),
    z_index=2,
).move_to(ATOM_CENTER)
proton_plus = P.Text("+", font_size=17, weight=P.BOLD, color="#3a0f08", z_index=3).move_to(ATOM_CENTER)

# Quantized orbit rings — subtle bottom gap for clean orbit numerals 1..6
orbits = {}
orbit_labels = {}
for n in LEVELS:
    r = ORBIT_R[n]
    half_gap = min(0.32, 0.135 / r)
    start_a = -P.PI / 2 + half_gap
    sweep_a = P.TAU - 2 * half_gap
    orbits[n] = P.Arc(
        radius=r,
        start_angle=start_a,
        angle=sweep_a,
        arc_center=ATOM_CENTER,
        stroke_color=ORBIT_IDLE,
        stroke_width=1.9,
        z_index=0,
    )
    lbl = P.Text(f"{n}", font_size=14, color=MUTED, z_index=5)
    lbl.move_to((ATOM_CX, ATOM_CY - r, 0.0))
    lbl.add_background_rectangle(color=PANEL_FILL, opacity=1.0, buff=0.03)
    orbit_labels[n] = lbl

# Live orbiting electron driven by continuous time + tracked radius
e_radius = P.ValueTracker(ORBIT_R[3])
e_omega = 1.65  # rad/s
e_angle = 0.55 + e_omega * X.time()
e_pos = (
    ATOM_CX + e_radius.value * X.cos(e_angle),
    ATOM_CY + e_radius.value * X.sin(e_angle),
    0.0,
)


# Active orbit highlight arc (matches bottom numeral gap so it never strikes digits)
def _active_arc(u):
    r = e_radius.value
    half_gap = X.minimum(0.32, 0.145 / r)
    theta = (-P.PI / 2 + half_gap) + u * (P.TAU - 2.0 * half_gap)
    return (ATOM_CX + r * X.cos(theta), ATOM_CY + r * X.sin(theta), 0.0)


active_ring = P.ParametricFunction(
    _active_arc,
    t_range=(0.0, 1.0),
    stroke_color=ORBIT_LIT,
    stroke_width=2.7,
    glow=P.Glow(color="#49bfff", size=0.14, strength=0.95),
    z_index=1,
)

electron = P.Dot(
    e_pos,
    radius=0.082,
    color=ELECTRON_COL,
    glow=P.Glow(color="#36dcff", size=0.20, strength=1.55, white=0.72),
    z_index=6,
)
electron_trail = P.TracedPath(
    electron,
    stroke_color="#5ce4ff",
    stroke_width=2.6,
    dissipating_time=0.40,
    z_index=4,
)

# Orbit indicator in bottom-left of atom panel
state_n = P.ValueTracker(3.0)
orbit_readout = P.Readout(
    "Orbit n = ",
    P.DecimalNumber(state_n.value, num_decimal_places=0, value_range=(1, 6), font_size=19, color=ELECTRON_COL),
    font_size=19,
    color=MUTED,
)
orbit_readout.move_to((atom_area.x0 + 0.28 + orbit_readout.width / 2, atom_area.y0 + 0.28, 0.0))

# ---------------------------------------------------------------------------
# Right Panel: Energy Level Diagram (n=1..6, inf; LabelColumn separates n=5,6)
# ---------------------------------------------------------------------------
levels_hdr = P.Text("ENERGY LEVELS", font_size=18, weight=P.BOLD, color=MUTED)
levels_hdr.move_to((levels_area.x0 + 0.28 + levels_hdr.width / 2, levels_area.y1 - 0.28, 0.0))

levels_unit = P.Text("scale break below n = 2", font_size=15, color=SUBTLE)
levels_unit.move_to((levels_area.x1 - 0.28 - levels_unit.width / 2, levels_area.y1 - 0.28, 0.0))

Y_BOTTOM = levels_area.y0 + 0.34
Y_TOP = levels_area.y1 - 0.62
BREAK_H = 0.54
Y_N2 = Y_BOTTOM + BREAK_H
UPPER_H = Y_TOP - Y_N2  # exact linear scale for [-3.40, 0.00] eV


def level_y(n: int | None) -> float:
    if n == 1:
        return Y_BOTTOM
    e = 0.0 if n is None else energy_ev(n)
    return Y_N2 + UPPER_H * (e - energy_ev(2)) / (0.0 - energy_ev(2))


RUNG_X0 = levels_area.x0 + 1.12
RUNG_X1 = levels_area.x1 - 1.34

# Left vertical energy axis spine with honest break between n=1 and n=2
spine_x = RUNG_X0 - 0.10
y_mid_brk = 0.5 * (Y_BOTTOM + Y_N2)
spine_lo = P.Line((spine_x, Y_BOTTOM, 0), (spine_x, y_mid_brk - 0.09, 0), stroke_color=SUBTLE, stroke_width=1.6)
spine_hi = P.Line((spine_x, y_mid_brk + 0.09, 0), (spine_x, Y_TOP, 0), stroke_color=SUBTLE, stroke_width=1.6)
brk_slash_1 = P.Line((spine_x - 0.08, y_mid_brk - 0.07, 0), (spine_x + 0.08, y_mid_brk - 0.01, 0), stroke_color=MUTED, stroke_width=1.8)
brk_slash_2 = P.Line((spine_x - 0.08, y_mid_brk + 0.01, 0), (spine_x + 0.08, y_mid_brk + 0.07, 0), stroke_color=MUTED, stroke_width=1.8)
energy_spine = P.VGroup(spine_lo, spine_hi, brk_slash_1, brk_slash_2)

# Rungs + LabelColumns on left and right so closely spaced n=5 and n=6 never collide
rungs = {}
left_pairs = []
right_pairs = []

y_inf = level_y(None)
rungs["inf"] = P.DashedLine((RUNG_X0, y_inf, 0), (RUNG_X1, y_inf, 0), dash_length=0.14, stroke_color=SUBTLE, stroke_width=1.8)
left_pairs.append(((spine_x, y_inf, 0), P.MathTex(r"n=\infty", font_size=19, color=MUTED)))
right_pairs.append(((RUNG_X1, y_inf, 0), P.Text("0.00 eV", font_size=15, color=MUTED)))

for n in reversed(LEVELS):
    y = level_y(n)
    rungs[n] = P.Line((RUNG_X0, y, 0), (RUNG_X1, y, 0), stroke_color="#46608c", stroke_width=2.2)
    left_pairs.append(((spine_x, y, 0), P.MathTex(rf"n={n}", font_size=19, color=INK if n >= 2 else MUTED)))
    ev = energy_ev(n)
    ev_str = f"{ev:.1f} eV" if n == 1 else f"{ev:.2f} eV"
    right_pairs.append(((RUNG_X1, y, 0), P.Text(ev_str, font_size=15, color=INK if n >= 2 else MUTED)))

n_col = P.LabelColumn(
    left_pairs,
    side=P.LEFT,
    within=P.Area(levels_area.x0 + 0.12, levels_area.y0 + 0.14, spine_x - 0.06, levels_area.y1 - 0.44),
    gap=0.055,
    buff=0.22,
    leaders="moved",
    leader_style={"color": SUBTLE, "stroke_width": 1.1},
)
e_col = P.LabelColumn(
    right_pairs,
    side=P.RIGHT,
    within=P.Area(RUNG_X1 + 0.06, levels_area.y0 + 0.14, levels_area.x1 - 0.10, levels_area.y1 - 0.44),
    gap=0.055,
    buff=0.22,
    leaders="moved",
    leader_style={"color": SUBTLE, "stroke_width": 1.1},
)

ladder_base = P.VGroup(
    energy_spine,
    rungs["inf"],
    *[rungs[n] for n in LEVELS],
    n_col,
    e_col,
)

# Live energy marker dot riding along the left of the energy rungs, locked to the electron
e_level_y = P.ValueTracker(level_y(3))
energy_dot = P.Dot(
    (RUNG_X0 + 0.14, e_level_y.value, 0.0),
    radius=0.072,
    color=ELECTRON_COL,
    glow=P.Glow(color="#36dcff", size=0.18, strength=1.4, white=0.7),
    z_index=6,
)

# 5 evenly spaced transition lanes: 3->2, 4->2, 5->2, 6->2 emission + 2->3 absorption
LANE_X = [RUNG_X0 + 0.42 + i * 0.90 for i in range(5)]

trans_arrows = {}
trans_labels = {}
for idx, tr in enumerate(TRANSITIONS):
    ni, nf, col, de = tr["ni"], tr["nf"], tr["color"], tr["dE"]
    lx = LANE_X[idx]
    y_hi = level_y(ni) - 0.05
    y_lo = level_y(nf) + 0.05
    arr = P.Arrow(
        (lx, y_hi, 0.0),
        (lx, y_lo, 0.0),
        buff=0,
        stroke_width=3.8,
        max_tip_length_to_length_ratio=0.12,
        tip_length=0.16,
        color=col,
        z_index=4,
    )
    trans_arrows[(ni, nf)] = P.Layer(arr, glow=P.Glow(color=col, size=0.10, strength=1.1, white=0.45), z_index=4)

    # Stagger cleanly inside the open band between n=2 and n=3
    lbl_y = Y_N2 + 0.34 + idx * 0.32
    lbl = P.Text(f"{de:.2f} eV", font_size=14, weight=P.BOLD, color=col, z_index=5)
    lbl.move_to((lx + 0.10 + lbl.width / 2, lbl_y, 0.0))
    trans_labels[(ni, nf)] = lbl

# Upward absorption arrow (2 -> 3) in rightmost lane
abs_tr = TRANSITIONS[0]  # 656 nm, 1.89 eV
abs_lx = LANE_X[4]
abs_arr_raw = P.Arrow(
    (abs_lx, level_y(2) + 0.05, 0.0),
    (abs_lx, level_y(3) - 0.05, 0.0),
    buff=0,
    stroke_width=3.8,
    max_tip_length_to_length_ratio=0.14,
    tip_length=0.16,
    color=abs_tr["color"],
    z_index=4,
)
abs_arrow = P.Layer(abs_arr_raw, glow=P.Glow(color=abs_tr["color"], size=0.10, strength=1.15, white=0.45), z_index=4)
abs_lbl = P.Text(f"+{abs_tr['dE']:.2f} eV", font_size=14, weight=P.BOLD, color=abs_tr["color"], z_index=5)
abs_lbl.move_to((abs_lx + 0.09 + abs_lbl.width / 2, Y_N2 + 0.90, 0.0))
abs_sub = P.Text("absorb", font_size=12, color=MUTED, z_index=5)
abs_sub.move_to((abs_lx + 0.09 + abs_sub.width / 2, Y_N2 + 0.66, 0.0))

# ---------------------------------------------------------------------------
# Bottom Panel: Spectroscope (Emission + aligned Absorption + wavelength ruler)
# ---------------------------------------------------------------------------
SPEC_X0 = spec_area.x0 + 2.05
SPEC_X1 = spec_area.x1 - 0.45
SPEC_W = SPEC_X1 - SPEC_X0
SPEC_CX = 0.5 * (SPEC_X0 + SPEC_X1)

BAR_H = 0.42
EMIT_Y = spec_area.y1 - 0.62
ABS_Y = EMIT_Y - 0.60
RULER_Y = ABS_Y - 0.34


def lam_to_x(nm: float) -> float:
    return SPEC_X0 + SPEC_W * (nm - LAM_MIN) / (LAM_MAX - LAM_MIN)


spec_hdr = P.Text("BALMER SERIES", font_size=13, weight=P.BOLD, color=SUBTLE)
spec_hdr.move_to((SPEC_X0 - 0.28 - spec_hdr.width / 2, EMIT_Y + BAR_H / 2 + 0.20, 0.0))

emit_row_lbl = P.Text("EMISSION", font_size=18, weight=P.BOLD, color=INK)
emit_row_lbl.move_to((SPEC_X0 - 0.28 - emit_row_lbl.width / 2, EMIT_Y, 0.0))

abs_row_lbl = P.Text("ABSORPTION", font_size=18, weight=P.BOLD, color=INK)
abs_row_lbl.move_to((SPEC_X0 - 0.28 - abs_row_lbl.width / 2, ABS_Y, 0.0))

emit_bar = P.Rectangle(
    width=SPEC_W,
    height=BAR_H,
    fill_color="#040710",
    fill_opacity=1,
    stroke_color="#2a3e66",
    stroke_width=1.4,
    z_index=0,
).move_to((SPEC_CX, EMIT_Y, 0.0))

SPECTRUM_STOPS = {
    (nm - LAM_MIN) / (LAM_MAX - LAM_MIN): col
    for nm, col in (
        (380, "#19002e"),
        (410, "#8f3bff"),
        (434, "#4b5bff"),
        (465, "#0088ff"),
        (486, "#00dcff"),
        (515, "#00e68a"),
        (545, "#42e62e"),
        (580, "#f5e824"),
        (615, "#ff881a"),
        (656, "#ff2a40"),
        (695, "#a80818"),
        (720, "#240006"),
    )
}
abs_bar = P.Rectangle(
    width=SPEC_W,
    height=BAR_H,
    fill_color=P.LinearGradient(SPECTRUM_STOPS, direction=P.RIGHT, mix="srgb"),
    fill_opacity=1,
    stroke_color="#2a3e66",
    stroke_width=1.4,
    z_index=0,
).move_to((SPEC_CX, ABS_Y, 0.0))

ruler_line = P.Line((SPEC_X0, RULER_Y, 0), (SPEC_X1, RULER_Y, 0), stroke_color=SUBTLE, stroke_width=1.4)
ruler_ticks = [ruler_line]
for nm in range(400, 701, 50):
    tx = lam_to_x(nm)
    ruler_ticks.append(P.Line((tx, RULER_Y, 0), (tx, RULER_Y - 0.08, 0), stroke_color=MUTED, stroke_width=1.4))
    tl = P.Text(f"{nm}", font_size=15, color=MUTED)
    tl.move_to((tx, RULER_Y - 0.22, 0))
    ruler_ticks.append(tl)
unit_nm = P.MathTex(r"\lambda\text{ (nm)}", font_size=19, color=MUTED)
unit_nm.move_to((SPEC_X0 - 0.28 - unit_nm.width / 2, RULER_Y - 0.14, 0.0))
ruler_group = P.VGroup(*ruler_ticks, unit_nm)

emit_lines = {}
emit_tag_pairs = []
abs_notches = {}
align_guides = {}

for tr in TRANSITIONS:
    key = (tr["ni"], tr["nf"])
    x = lam_to_x(tr["lam"])
    col = tr["color"]
    emit_lines[key] = P.Line(
        (x, EMIT_Y - BAR_H / 2 + 0.02, 0.0),
        (x, EMIT_Y + BAR_H / 2 - 0.02, 0.0),
        stroke_color=col,
        stroke_width=4.4,
        glow=P.Glow(color=col, size=0.14, strength=1.8, white=0.72),
        z_index=3,
    )
    tag = P.Text(f"{tr['lam']:.0f} nm", font_size=15, weight=P.BOLD, color=col, z_index=4)
    emit_tag_pairs.append(((x, EMIT_Y + BAR_H / 2, 0.0), tag, key))

    abs_notches[key] = P.Rectangle(
        width=0.055,
        height=BAR_H - 0.02,
        fill_color="#040710",
        fill_opacity=0.96,
        stroke_width=0,
        z_index=3,
    ).move_to((x, ABS_Y, 0.0))

    align_guides[key] = P.Line(
        (x, EMIT_Y - BAR_H / 2 - 0.02, 0.0),
        (x, ABS_Y + BAR_H / 2 + 0.02, 0.0),
        stroke_color=col,
        stroke_width=1.6,
        stroke_opacity=0.75,
        z_index=2,
    )

emit_tag_col = P.LabelColumn(
    [(pt, tag) for pt, tag, _ in emit_tag_pairs],
    side=P.UP,
    within=P.Area(SPEC_X0 - 0.15, EMIT_Y + BAR_H / 2 + 0.04, SPEC_X1 + 0.15, spec_area.y1 - 0.04),
    gap=0.18,
    buff=0.10,
    leaders="moved",
    leader_style={"stroke_width": 1.2},
)
emit_tags = {key: emit_tag_col[tag] for _, tag, key in emit_tag_pairs}


# ---------------------------------------------------------------------------
# Traveling sinusoidal photon wave packets (frequency ~ 1 / wavelength)
# ---------------------------------------------------------------------------
def make_photon(start_xy, end_xy, lam_nm, color, progress_tracker):
    x0, y0 = start_xy
    x1, y1 = end_xy
    dx, dy = x1 - x0, y1 - y0
    dist = math.hypot(dx, dy)
    tx, ty = dx / dist, dy / dist
    nx, ny = -ty, tx

    half_w = 0.72
    amp = 0.135
    cycles = 2.6 * (656.0 / lam_nm)
    p = progress_tracker.value

    def wave(u):
        s = p * dist + u * half_w
        env = X.exp(-3.2 * u * u) * (1.0 - u * u)
        w = amp * env * X.sin(P.TAU * cycles * u - 14.0 * p)
        return (x0 + tx * s + nx * w, y0 + ty * s + ny * w, 0.0)

    vis = X.smoothstep(p, over=(0.0, 0.14)) * (1.0 - X.smoothstep(p, over=(0.86, 1.0)))
    return P.ParametricFunction(
        wave,
        t_range=(-1.0, 1.0),
        stroke_color=color,
        stroke_width=2.8,
        stroke_opacity=vis,
        glow=P.Glow(color=color, size=0.085, strength=1.25, white=0.55),
        z_index=8,
    )


photon_trackers = {}
photons = {}
for tr in TRANSITIONS:
    key = (tr["ni"], tr["nf"])
    pt = P.ValueTracker(0.0)
    photon_trackers[key] = pt
    start = (ATOM_CX + ORBIT_R[tr["ni"]] * 0.76, ATOM_CY - ORBIT_R[tr["ni"]] * 0.65)
    end = (lam_to_x(tr["lam"]), EMIT_Y + BAR_H / 2)
    photons[key] = make_photon(start, end, tr["lam"], tr["color"], pt)

abs_photon_t = P.ValueTracker(0.0)
abs_photon = make_photon(
    (lam_to_x(abs_tr["lam"]), ABS_Y + BAR_H / 2),
    (ATOM_CX + ORBIT_R[2] * 0.72, ATOM_CY - ORBIT_R[2] * 0.69),
    abs_tr["lam"],
    abs_tr["color"],
    abs_photon_t,
)

# ---------------------------------------------------------------------------
# Narration & Choreography (4 sections, ~52 seconds total)
# ---------------------------------------------------------------------------
scene.add(backdrop, header_left, atom_card, atom_hdr)

# Section 1: Quantized Orbits & Energy Levels (~11 s)
v1 = scene.narrate(
    "orbits",
    "In Bohr's model of hydrogen, an electron can only occupy discrete orbits. "
    "Each orbit fixes an exact energy level, given by minus thirteen point six over n squared electron-volts.",
    **VOICE,
)

scene.play(
    v1,
    P.Sequential(
        P.FadeIn(nucleus_halo, nucleus, proton_plus, run_time=0.55),
        P.LaggedStart(*(P.Create(orbits[n], run_time=0.38) for n in LEVELS), lag_ratio=0.14),
        P.FadeIn(*(orbit_labels[n] for n in LEVELS), run_time=0.35),
    ),
    P.FadeIn(active_ring, electron, electron_trail, orbit_readout, run_time=0.7).at(v1.cue("discrete orbits")),
    P.Sequential(
        P.FadeIn(levels_card, levels_hdr, levels_unit, ladder_base, energy_dot, run_time=1.0).at(v1.cue("exact energy level")),
        P.Write(eq_energy, run_time=1.4).at(v1.cue("minus thirteen")),
    ),
)

# Section 2: First Emission (3 -> 2, 1.89 eV, 656 nm crimson) (~12.5 s)
v2 = scene.narrate(
    "emit_red",
    "When the electron drops from n equals three to n equals two, the atom releases the energy difference "
    "as a single photon. One point eight nine electron-volts produces a crimson line at six hundred fifty-six nanometers.",
    **VOICE,
)

k32 = (3, 2)
scene.add(photons[k32])

fly_32 = photon_trackers[k32].animate(run_time=1.45, rate_func=P.linear).set_value(1.0).at(v2.cue("single photon"))
scene.play(
    v2,
    P.FadeIn(spec_card, spec_hdr, emit_row_lbl, emit_bar, ruler_group, run_time=0.8),
    P.Parallel(
        e_radius.animate(run_time=1.0).set_value(ORBIT_R[2]),
        e_level_y.animate(run_time=1.0).set_value(level_y(2)),
        state_n.animate(run_time=0.6).set_value(2.0),
        P.FadeIn(trans_arrows[k32], trans_labels[k32], run_time=0.9),
    ).at(v2.cue("drops from")),
    P.TransformMatchingTex(eq_energy, eq_photon, run_time=1.1).at(v2.cue("energy difference")),
    fly_32,
    P.FadeIn(emit_lines[k32], emit_tags[k32], run_time=0.45).at(fly_32.end - 0.14),
    P.Indicate(emit_tags[k32], scale_factor=1.18, color=INK, run_time=0.75).at(v2.cue("crimson line")),
)

# Section 3: Complete Balmer Series (4 -> 2 cyan, 5 -> 2 blue, 6 -> 2 violet) (~15.5 s)
v3 = scene.narrate(
    "balmer_full",
    "Larger drops carry more energy and shorter wavelengths. "
    "Four to two emits cyan at four eighty-six nanometers, "
    "five to two emits blue at four thirty-four, "
    "and six to two emits violet at four ten, completing hydrogen's visible Balmer spectrum.",
    **VOICE,
)

k42, k52, k62 = (4, 2), (5, 2), (6, 2)
scene.add(photons[k42], photons[k52], photons[k62])

fly_42 = photon_trackers[k42].animate(run_time=1.15, rate_func=P.linear).set_value(1.0).at(v3.cue("Four to two"))
fly_52 = photon_trackers[k52].animate(run_time=1.15, rate_func=P.linear).set_value(1.0).at(v3.cue("five to two"))
fly_62 = photon_trackers[k62].animate(run_time=1.15, rate_func=P.linear).set_value(1.0).at(v3.cue("six to two"))

scene.play(
    v3,
    P.Sequential(
        # Step to n = 4
        P.Parallel(
            e_radius.animate(run_time=0.60).set_value(ORBIT_R[4]),
            e_level_y.animate(run_time=0.60).set_value(level_y(4)),
            state_n.animate(run_time=0.35).set_value(4.0),
        ).at(v3.cue("Larger drops")),
        # Drop 4 -> 2 (486 nm cyan)
        P.Parallel(
            e_radius.animate(run_time=0.80).set_value(ORBIT_R[2]),
            e_level_y.animate(run_time=0.80).set_value(level_y(2)),
            state_n.animate(run_time=0.40).set_value(2.0),
            P.FadeIn(trans_arrows[k42], trans_labels[k42], run_time=0.70),
        ).at(v3.cue("Four to two")),
        # Step to n = 5
        P.Parallel(
            e_radius.animate(run_time=0.50).set_value(ORBIT_R[5]),
            e_level_y.animate(run_time=0.50).set_value(level_y(5)),
            state_n.animate(run_time=0.30).set_value(5.0),
        ).at(fly_42.end + 0.12),
        # Drop 5 -> 2 (434 nm blue)
        P.Parallel(
            e_radius.animate(run_time=0.80).set_value(ORBIT_R[2]),
            e_level_y.animate(run_time=0.80).set_value(level_y(2)),
            state_n.animate(run_time=0.40).set_value(2.0),
            P.FadeIn(trans_arrows[k52], trans_labels[k52], run_time=0.70),
        ).at(v3.cue("five to two")),
        # Step to n = 6
        P.Parallel(
            e_radius.animate(run_time=0.50).set_value(ORBIT_R[6]),
            e_level_y.animate(run_time=0.50).set_value(level_y(6)),
            state_n.animate(run_time=0.30).set_value(6.0),
        ).at(fly_52.end + 0.12),
        # Drop 6 -> 2 (410 nm violet)
        P.Parallel(
            e_radius.animate(run_time=0.80).set_value(ORBIT_R[2]),
            e_level_y.animate(run_time=0.80).set_value(level_y(2)),
            state_n.animate(run_time=0.40).set_value(2.0),
            P.FadeIn(trans_arrows[k62], trans_labels[k62], run_time=0.70),
        ).at(v3.cue("six to two")),
    ),
    fly_42,
    P.FadeIn(emit_lines[k42], emit_tags[k42], run_time=0.40).at(fly_42.end - 0.12),
    fly_52,
    P.FadeIn(emit_lines[k52], emit_tags[k52], run_time=0.40).at(fly_52.end - 0.12),
    fly_62,
    P.FadeIn(emit_lines[k62], emit_tags[k62], run_time=0.40).at(fly_62.end - 0.12),
)

# Section 4: Absorption Spectrum & Atomic Fingerprint (~11.5 s)
v4 = scene.narrate(
    "absorb",
    "Shine white light through cool hydrogen, and the atom absorbs those exact same energies to jump upward, "
    "carving dark gaps at the identical wavelengths, an unmistakable fingerprint for every element.",
    **VOICE,
)

scene.add(abs_photon)

fly_abs = abs_photon_t.animate(run_time=(0.8, 2.5), rate_func=P.linear).set_value(1.0).at(v4.cue("absorbs")).until(v4.cue("jump upward"))
scene.play(
    v4,
    P.FadeIn(abs_row_lbl, abs_bar, run_time=0.9).at(v4.cue("white light")),
    fly_abs,
    P.Parallel(
        e_radius.animate(run_time=0.85).set_value(ORBIT_R[3]),
        e_level_y.animate(run_time=0.85).set_value(level_y(3)),
        state_n.animate(run_time=0.45).set_value(3.0),
        P.FadeIn(abs_arrow, abs_lbl, abs_sub, run_time=0.75),
    ).at(v4.cue("jump upward")),
    P.FadeIn(
        *(abs_notches[k] for k in (k32, k42, k52, k62)),
        *(align_guides[k] for k in (k32, k42, k52, k62)),
        run_time=0.8,
    ).at(v4.cue("dark gaps")),
)

scene.wait(1.5)
P.run(scene)
