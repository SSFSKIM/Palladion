"""The Life of a Star — an illustrated 4-shot explainer film (60 fps, 16:9).

Shots:
1. nursery   — Molecular cloud collapse, swirling gas ribbons, core heating, and nuclear ignition.
2. balance   — Main-sequence cutaway star showing gravity vs. fusion in hydrostatic equilibrium.
3. giant     — Hand-lit planetary system as the star bloats into a red giant and sheds a white dwarf.
4. supernova — Blue supergiant fusing heavy shells to iron, split-second collapse, supernova, and remnant nebula.
"""

from __future__ import annotations

import math
import numpy as np
import palladion as P
from palladion import expr as X

FPS = 60
VOICE = dict(provider="elevenlabs", model="eleven_multilingual_v2", voice="JBFqnCBsd6RMkjVDRZzb")

# Cohesive cosmic editorial palette
INK_TEXT = "#f3eee5"
MUTED_TEXT = "#a8b6d1"
DIM_LINE = "#304066"
GOLD_BRIGHT = "#fff8df"
GOLD_WARM = "#ffc966"
GOLD_DEEP = "#e87822"
EMBER_RED = "#9e1c20"
BLUE_FORCE = "#6bc5ff"
BLUE_ICE = "#b8e6ff"
CRIMSON_HOT = "#ff6230"
CRIMSON_DEEP = "#991922"
TEAL_NEBULA = "#4be3d4"
VIOLET_NEBULA = "#9b72f2"
ROSE_NEBULA = "#eb638b"
SAPPHIRE_CORE = "#ebf7ff"
SAPPHIRE_MID = "#529eff"
SAPPHIRE_DEEP = "#1a3fa3"
IRON_LIGHT = "#c2ccde"
IRON_MID = "#6f7a91"
IRON_DARK = "#2d3445"

P.set_theme(font="Noto Sans", background="#050711")


# --------------------------------------------------------------------------- shared drawing helpers

def make_soft_halo(
    radius: float,
    color_core: str,
    color_mid: str,
    color_edge: str,
    op_core: float = 0.50,
    op_mid: float = 0.22,
    blend: str = "plus",
) -> P.Circle:
    """Seamless radial atmospheric glow with exponential 5-stop falloff and zero visible cutoff."""
    return P.Circle(
        radius,
        fill_color=P.RadialGradient(
            {
                0.00: (color_core, op_core),
                0.22: (color_mid, op_mid),
                0.48: (color_edge, op_mid * 0.28),
                0.76: (color_edge, op_mid * 0.05),
                1.00: (color_edge, 0.0),
            }
        ),
        fill_opacity=1,
        stroke_width=0,
        blend=blend,
    )


def make_flare(size: float, color: str = GOLD_BRIGHT, opacity: float = 0.85) -> P.VGroup:
    """Delicate razor-thin 8-point celestial diffraction flare."""
    h = P.Ellipse(
        width=size * 3.1,
        height=size * 0.048,
        fill_color=P.RadialGradient({0.0: ("#ffffff", opacity), 0.35: (color, opacity * 0.55), 1.0: (color, 0.0)}),
        fill_opacity=1,
        stroke_width=0,
        blend="plus",
    )
    v = P.Ellipse(
        width=size * 0.048,
        height=size * 3.1,
        fill_color=P.RadialGradient({0.0: ("#ffffff", opacity), 0.35: (color, opacity * 0.55), 1.0: (color, 0.0)}),
        fill_opacity=1,
        stroke_width=0,
        blend="plus",
    )
    d1 = P.Ellipse(
        width=size * 1.45,
        height=size * 0.032,
        fill_color=P.RadialGradient({0.0: (color, opacity * 0.55), 0.5: (color, opacity * 0.18), 1.0: (color, 0.0)}),
        fill_opacity=1,
        stroke_width=0,
        blend="plus",
    ).rotate(45 * P.DEGREES)
    d2 = d1.copy().rotate(90 * P.DEGREES)
    core = P.Circle(
        size * 0.15,
        fill_color=P.RadialGradient({0.0: ("#ffffff", opacity), 0.5: (color, opacity * 0.45), 1.0: (color, 0.0)}),
        fill_opacity=1,
        stroke_width=0,
        blend="plus",
    )
    return P.VGroup(d1, d2, h, v, core)


def make_starfield(
    seed: int,
    count: int,
    spread_x: float,
    spread_y: float,
    distance: float,
    r_range: tuple[float, float] = (0.016, 0.050),
    palette: tuple[str, ...] = ("#fff8e8", "#cfe3ff", "#ffe0b8", "#b9d0ff", "#f6d8ff"),
    opacity_range: tuple[float, float] = (0.30, 0.90),
    flare_count: int = 0,
    avoid_radius: float = 0.0,
) -> P.VGroup:
    """Deterministic field of stars placed at a world depth plane."""
    rng = np.random.default_rng(seed)
    stars = []
    attempts = 0
    while len(stars) < count and attempts < count * 6:
        attempts += 1
        x = float(rng.uniform(-spread_x, spread_x))
        y = float(rng.uniform(-spread_y, spread_y))
        if avoid_radius > 0 and x * x + y * y < avoid_radius * avoid_radius:
            continue
        r = float(rng.uniform(*r_range))
        op = float(rng.uniform(*opacity_range))
        col = palette[int(rng.integers(0, len(palette)))]
        stars.append(P.Circle(r, fill_color=col, fill_opacity=op, stroke_width=0).move_to((x, y, 0)))

    for _ in range(flare_count):
        x = float(rng.uniform(-spread_x * 0.85, spread_x * 0.85))
        y = float(rng.uniform(-spread_y * 0.85, spread_y * 0.85))
        if avoid_radius > 0 and x * x + y * y < avoid_radius * avoid_radius:
            continue
        col = palette[int(rng.integers(0, len(palette)))]
        s = float(rng.uniform(0.22, 0.38))
        stars.append(make_flare(s, col, opacity=0.60).move_to((x, y, 0)))

    return P.VGroup(*stars).at_distance(distance)


def make_nebula_patch(
    width: float,
    height: float,
    inner_color: str,
    outer_color: str,
    opacity: float = 0.35,
    angle: float = 0.0,
    grain: float = 0.55,
    soft: float = 0.9,
    blend: str = "normal",
) -> P.Ellipse:
    """Soft painterly nebula cloud wisp with grainy edges."""
    patch = P.Ellipse(
        width=width,
        height=height,
        fill_color=P.RadialGradient(
            {
                0.00: (inner_color, opacity),
                0.42: (outer_color, opacity * 0.52),
                0.78: (outer_color, opacity * 0.12),
                1.00: (outer_color, 0.0),
            },
            grain=grain,
        ),
        fill_opacity=1,
        stroke_width=0,
        blend=blend,
    )
    if angle:
        patch.rotate(angle)
    patch.set_edge(soft, grain=grain)
    return patch


def make_force_arrow(
    start: tuple[float, float, float],
    end: tuple[float, float, float],
    color: str,
    stroke_width: float = 8.0,
    tip_length: float = 0.28,
) -> P.Arrow:
    """Clean luminous physics arrow for hydrostatic balance."""
    return P.Arrow(
        start,
        end,
        buff=0,
        color=color,
        stroke_width=stroke_width,
        max_tip_length_to_length_ratio=0.45,
        tip_length=tip_length,
    )


# --------------------------------------------------------------------------- SHOT 1: NURSERY & IGNITION

def nursery():
    scene = P.Scene(fps=FPS)
    cam = scene.camera

    # Deep velvet cosmos backdrop
    sky = P.FullScreenRectangle(
        fill_color=P.RadialGradient("#1b1d42", "#0c1026", "#04060e", center=0.18 * P.UL, radius=1.4),
        fill_opacity=1,
        stroke_width=0,
    ).scale(2.3).at_distance(200)

    stars_far = make_starfield(11, 90, 11.5, 6.5, distance=180, r_range=(0.014, 0.038), opacity_range=(0.25, 0.75))
    stars_mid = make_starfield(12, 44, 9.5, 5.5, distance=95, r_range=(0.02, 0.052), opacity_range=(0.35, 0.9),
                               flare_count=5, avoid_radius=2.5)

    # Distant painterly molecular cloud backdrop (d=120)
    neb_far = P.VGroup(
        make_nebula_patch(14.5, 6.8, "#45226b", "#1e123b", opacity=0.48, angle=0.22, grain=0.58, soft=1.3).move_to((-1.8, 0.9, 0)),
        make_nebula_patch(13.0, 6.0, "#1f566e", "#0e2236", opacity=0.42, angle=-0.26, grain=0.55, soft=1.2).move_to((2.8, -0.9, 0)),
        make_nebula_patch(10.0, 5.2, "#87325c", "#2e1233", opacity=0.35, angle=0.10, grain=0.62, soft=1.1).move_to((0.2, 0.2, 0)),
    ).at_distance(120)

    # Mid-plane framing dust pillars (d=52)
    neb_mid_left = make_nebula_patch(8.2, 6.8, "#291842", "#0f0b21", opacity=0.72, angle=0.32, grain=0.68, soft=1.1).move_to((-5.4, -0.4, 0)).at_distance(52)
    neb_mid_right = make_nebula_patch(7.8, 6.5, "#1b304a", "#0b1121", opacity=0.66, angle=-0.28, grain=0.68, soft=1.1).move_to((5.5, 0.5, 0)).at_distance(52)

    # Trackers driving collapse, heating, and ignition
    collapse = P.ValueTracker(0.0)   # 0 -> 1: cloud spirals and gathers inward
    heat = P.ValueTracker(0.0)       # 0 -> 1: core heats through ember red -> molten orange -> gold
    ignite = P.ValueTracker(0.0)     # 0 -> 1: nuclear ignition burst & newborn star

    # Organic swirling gas ribbons (elongated spiral wisps, NOT round polka dots!) at d=26.5
    rng = np.random.default_rng(107)
    ribbon_mobs = []
    for k in range(18):
        arm = k % 3
        arm_offset = arm * (P.TAU / 3)
        t_arm = (k // 3) / 5.0
        angle0 = arm_offset + t_arm * 1.45 + float(rng.uniform(-0.22, 0.22))
        r0 = 1.65 + t_arm * 3.1 + float(rng.uniform(-0.25, 0.25))
        w0 = float(rng.uniform(1.8, 3.2))
        h0 = float(rng.uniform(0.45, 0.85))
        spin = 1.15 + 0.35 * (1.0 - t_arm)

        r_live = r0 * (1.0 - 0.84 * collapse.value) + 0.2 * ignite.value
        th_live = angle0 + spin * collapse.value
        px = r_live * X.cos(th_live)
        py = r_live * X.sin(th_live) * 0.74
        rot_angle = angle0 + P.PI / 2.4

        c_cold = ("#6b3c8a", "#326e8a", "#a8446c")[arm]
        c_live = P.interpolate_color(c_cold, "#e87830", heat.value * 0.85)
        op_live = (0.30 + 0.14 * (1.0 - t_arm)) * (1.0 - 0.45 * collapse.value) * (1.0 - 0.92 * ignite.value)

        wisp = P.Ellipse(
            width=w0,
            height=h0,
            fill_color=P.RadialGradient({0.0: (c_live, op_live), 0.55: (c_live, op_live * 0.35), 1.0: (c_live, 0.0)}, grain=0.58),
            fill_opacity=1,
            stroke_width=0,
            blend="plus",
        ).rotate(rot_angle)
        wisp.set_edge(h0 * 0.65, grain=0.6)
        wisp.scale(1.0 - 0.42 * collapse.value).move_to((px, py, 0))
        ribbon_mobs.append(wisp)

    # Fine sparkling infalling dust motes (tiny luminous specks tracing gravity's inward spiral)
    for k in range(28):
        angle0 = float(rng.uniform(0, P.TAU))
        r0 = float(rng.uniform(1.8, 4.9))
        spin = float(rng.uniform(1.1, 1.8))
        rad = float(rng.uniform(0.025, 0.058))
        r_live = r0 * (1.0 - 0.88 * collapse.value)
        th_live = angle0 + spin * collapse.value
        px = r_live * X.cos(th_live)
        py = r_live * X.sin(th_live) * 0.76
        col_mote = P.interpolate_color("#d5c4f0", GOLD_BRIGHT, heat.value * 0.85)
        op_mote = (0.75 - 0.3 * collapse.value) * (1.0 - 0.95 * ignite.value)
        ribbon_mobs.append(P.Circle(rad, fill_color=col_mote, fill_opacity=op_mote, stroke_width=0, blend="plus").move_to((px, py, 0)))

    dust_stream = P.VGroup(*ribbon_mobs).at_distance(26.2)

    # Soft diffuse central gas cloud (NO hard dark ball at start!) -> fades as hot protostar condenses
    soft_embryo = make_nebula_patch(4.6, 3.6, "#542352", "#26133d", opacity=0.58, angle=0.18, grain=0.62, soft=1.15)
    soft_embryo.scale(1.15 - 0.55 * collapse.value).set_opacity(1.0 - 0.85 * heat.value).at_distance(25.8)

    # Seamless multi-stop glowing corona around the heating / igniting star (ZERO visible cutoff!)
    ember_halo = make_soft_halo(
        4.8,
        color_core=P.interpolate_color("#ff6a2b", GOLD_BRIGHT, ignite.value),
        color_mid=P.interpolate_color("#d93d1e", GOLD_WARM, ignite.value),
        color_edge=P.interpolate_color("#6e181d", GOLD_DEEP, ignite.value),
        op_core=0.18 + 0.52 * ignite.value,
        op_mid=0.08 + 0.24 * ignite.value,
        blend="plus",
    ).scale(0.55 + 0.75 * ignite.value + 0.18 * heat.value).set_opacity(X.maximum(0.0, heat.value * 0.75 + ignite.value * 0.35)).at_distance(25.5)

    # Protostar core: starts softly translucent, heats ember-red -> molten orange -> bright cream-gold (NO muddy brown!)
    hot_t = X.minimum(1.0, heat.value * 0.72 + ignite.value * 0.65)
    core_c0 = P.interpolate_color(EMBER_RED, GOLD_BRIGHT, X.minimum(1.0, heat.value * 0.6 + ignite.value * 0.8))
    core_c1 = P.interpolate_color("#b82924", GOLD_WARM, hot_t)
    core_c2 = P.interpolate_color("#591220", GOLD_DEEP, hot_t)
    core_vis = X.minimum(1.0, 0.22 + 0.78 * collapse.value + 0.5 * heat.value)

    core_body = P.Circle(
        1.10,
        fill_color=P.RadialGradient(
            {0.0: core_c0, 0.52: core_c1, 0.92: core_c2, 1.0: core_c2},
            focus=0.22 * P.UL,
            grain=0.32,
        ),
        fill_opacity=core_vis,
        stroke_width=0,
        glow=P.Glow(color=GOLD_WARM, size=0.52, strength=0.1 + 0.55 * heat.value + 0.75 * ignite.value, white=0.15 * ignite.value),
    )
    core_body.set_edge(0.28, grain=0.45)
    core_body.scale(1.10 - 0.38 * collapse.value + 0.26 * ignite.value).at_distance(25.0)

    # Dual ignition shockwaves + delicate 8-point diffraction flare (d=24.5)
    shock1 = P.Circle(
        0.5 + 6.2 * ignite.value,
        fill_opacity=0,
        stroke_color=GOLD_BRIGHT,
        stroke_width=9.0 * (1.0 - 0.75 * ignite.value),
        stroke_opacity=X.maximum(0.0, X.sin(ignite.value * P.PI) * 0.88),
        blend="plus",
    ).at_distance(24.5)

    shock2 = P.Circle(
        0.35 + 4.4 * ignite.value,
        fill_opacity=0,
        stroke_color=GOLD_WARM,
        stroke_width=5.0 * (1.0 - 0.65 * ignite.value),
        stroke_opacity=X.maximum(0.0, X.sin(X.minimum(1.0, ignite.value * 1.15) * P.PI) * 0.55),
        blend="plus",
    ).at_distance(24.6)

    ignition_flare = make_flare(2.4, GOLD_BRIGHT, opacity=0.85).scale(0.15 + 1.05 * ignite.value).set_opacity(ignite.value).at_distance(24.0)

    # Foreground bokeh silhouettes passing at corners (d=13)
    fg_left = make_nebula_patch(6.2, 4.6, "#0b0c1c", "#05060f", opacity=0.82, angle=0.38, grain=0.65, soft=0.95).move_to((-6.3, -2.8, 0)).at_distance(13)
    fg_right = make_nebula_patch(5.8, 4.3, "#0d0f22", "#05060f", opacity=0.78, angle=-0.35, grain=0.65, soft=0.95).move_to((6.2, 2.8, 0)).at_distance(13)

    # Flat editorial typography (crisp, properly centered in top and bottom strips)
    page = P.Grid(width=12.6, height=7.0, rows=(1.15, "1fr", 1.05), areas=["top", "center", "bottom"])
    title_text = P.Text("THE LIFE OF A STAR", font_size=36, color=INK_TEXT, weight=P.BOLD)
    title_rule = P.Line(1.9 * P.LEFT, 1.9 * P.RIGHT, stroke_color=GOLD_WARM, stroke_width=2.0, stroke_opacity=0.8)
    title_group = page.area("top").place(
        P.Flex(title_text, title_rule, direction="column", gap=0.14, align="center"),
        align=P.ORIGIN,
    )

    temp_lbl = P.Text("10,000,000 K", font_size=28, color=GOLD_BRIGHT, weight=P.BOLD)
    sep_lbl = P.Text("·", font_size=28, color=MUTED_TEXT)
    fuse_lbl = P.MathTex(r"\mathrm{H} \longrightarrow \mathrm{He}", font_size=34, color=GOLD_WARM)
    page.area("bottom").place(
        P.Flex(temp_lbl, sep_lbl, fuse_lbl, direction="row", gap=0.28, align="center"),
        align=P.ORIGIN,
    )

    scene.add(sky, stars_far, neb_far, stars_mid, neb_mid_left, neb_mid_right,
              dust_stream, soft_embryo, ember_halo, core_body, shock2, shock1, ignition_flare, fg_left, fg_right)

    cam.aperture = 0.22
    cam.focus = 25

    v1 = scene.narrate(
        "nursery/cloud",
        "Every star begins in the dark, inside a vast cloud of cold hydrogen and dust. "
        "Slowly, gravity gathers the mist inward.",
        **VOICE,
    )
    scene.play(
        v1,
        cam.animate(run_time=7.6, rate_func=P.smooth).travel(6.0),
        P.FadeIn(title_group, run_time=0.9).at(v1.cue("Every star")),
        collapse.animate(run_time=3.2, rate_func=P.smooth).set_value(0.72).at(v1.cue("Slowly")),
        P.FadeOut(title_group, run_time=0.8).at(v1.cue("gravity")),
    )

    v2 = scene.narrate(
        "nursery/ignite",
        "As the core shrinks, pressure climbs past ten million degrees. "
        "Then hydrogen fuses into helium, and a star ignites.",
        **VOICE,
    )
    scene.play(
        v2,
        cam.animate(run_time=7.0, rate_func=P.smooth).travel(3.2),
        collapse.animate(run_time=2.8, rate_func=P.smooth).set_value(1.0).at(v2.cue("shrinks")),
        heat.animate(run_time=2.8, rate_func=P.smooth).set_value(1.0).at(v2.cue("pressure")),
        P.FadeIn(temp_lbl, run_time=0.65).at(v2.cue("ten million")),
        P.FadeIn(sep_lbl, fuse_lbl, run_time=0.65).at(v2.cue("hydrogen")),
        ignite.animate(run_time=2.2, rate_func=P.rush_from).set_value(1.0).at(v2.cue("ignites") - 0.35),
        neb_mid_left.animate(run_time=2.2).shift(1.3 * P.LEFT).set_opacity(0.24).at(v2.cue("ignites") - 0.2),
        neb_mid_right.animate(run_time=2.2).shift(1.3 * P.RIGHT).set_opacity(0.24).at(v2.cue("ignites") - 0.2),
    )
    scene.wait(1.0)
    return scene


# --------------------------------------------------------------------------- SHOT 2: HYDROSTATIC BALANCE

def balance():
    scene = P.Scene(fps=FPS)
    cam = scene.camera

    sky = P.FullScreenRectangle(
        fill_color=P.RadialGradient("#111936", "#080d1e", "#04060d", center=0.3 * P.LEFT, radius=1.45),
        fill_opacity=1,
        stroke_width=0,
    ).scale(2.1).at_distance(200)

    stars_far = make_starfield(21, 80, 11.0, 6.2, distance=175, r_range=(0.015, 0.04))
    stars_mid = make_starfield(22, 34, 9.0, 5.2, distance=85, r_range=(0.02, 0.05), flare_count=3)

    # Trackers for breathing equilibrium and hydrogen fuel depletion
    squeeze = P.ValueTracker(0.0)   # >0 gravity squeezes in; <0 fusion pushes back
    burn = P.ValueTracker(0.0)      # 0 -> 0.58 fuel burned over billions of years
    star_center = np.array([-2.05, -0.05, 0.0])

    # Seamless wide golden corona (ZERO circular edge!)
    halo = make_soft_halo(
        4.6,
        color_core=GOLD_WARM,
        color_mid=GOLD_DEEP,
        color_edge="#7a2c14",
        op_core=0.42,
        op_mid=0.18,
        blend="plus",
    ).scale(1.0 - 0.04 * squeeze.value).move_to(star_center).at_distance(22.4)

    # Textured warm-gold photosphere (softer atmospheric glow, no harsh white outline!)
    photosphere = P.Circle(
        2.05,
        fill_color=P.RadialGradient(
            {0.0: "#fff6cc", 0.45: "#ffb947", 0.85: "#e66420", 1.0: "#c44418"},
            focus=0.28 * P.UL,
            grain=0.34,
        ),
        fill_opacity=1,
        stroke_width=0,
        glow=P.Glow(color=GOLD_DEEP, size=0.55, strength=0.72),
    ).scale(1.0 - 0.06 * squeeze.value).move_to(star_center).at_distance(22.0)

    # Rich 3-layer cutaway cross-section wedge (upper-right quadrant, 8° to 92°)
    cut_angle0 = 8 * P.DEGREES
    cut_span = 84 * P.DEGREES
    cut_conv = P.Sector(
        radius=2.03,
        start_angle=cut_angle0,
        angle=cut_span,
        fill_color=P.RadialGradient("#d9571e", "#9c2d14", grain=0.35),
        fill_opacity=1,
        stroke_color="#5c1a0e",
        stroke_width=2.2,
    ).scale(1.0 - 0.06 * squeeze.value, about_point=P.ORIGIN).shift(star_center)

    # Subtle convection loops inside the outer convective layer
    conv_arcs = []
    for k in range(4):
        a_mid = cut_angle0 + (k + 0.5) * (cut_span / 4)
        arc = P.Arc(
            radius=0.22,
            start_angle=a_mid - 1.1,
            angle=2.2,
            stroke_color="#ff9947",
            stroke_width=2.2,
            stroke_opacity=0.45,
        ).move_to((1.72 * math.cos(a_mid), 1.72 * math.sin(a_mid), 0))
        arc.scale(1.0 - 0.06 * squeeze.value, about_point=P.ORIGIN).shift(star_center)
        conv_arcs.append(arc)

    cut_rad = P.Sector(
        radius=1.42,
        start_angle=cut_angle0,
        angle=cut_span,
        fill_color=P.RadialGradient("#ffe085", "#f28e2b", grain=0.24),
        fill_opacity=1,
        stroke_color="#ffe6a3",
        stroke_width=1.4,
    ).scale(1.0 - 0.07 * squeeze.value, about_point=P.ORIGIN).shift(star_center)

    cut_core = P.Sector(
        radius=0.70,
        start_angle=cut_angle0,
        angle=cut_span,
        fill_color=P.RadialGradient("#ffffff", "#bceaff", GOLD_BRIGHT),
        fill_opacity=1,
        stroke_color="#e8f8ff",
        stroke_width=1.5,
        glow=P.Glow(color="#a8e2ff", size=0.28, strength=0.95 + 0.45 * squeeze.value, white=0.25),
    ).scale(1.0 - 0.09 * squeeze.value, about_point=P.ORIGIN).shift(star_center)

    # Subtle glowing heart at the cutaway apex (restrained so wedge stays crisp!)
    core_gleam = make_soft_halo(
        0.72,
        color_core="#ffffff",
        color_mid="#a8e2ff",
        color_edge=GOLD_WARM,
        op_core=0.58,
        op_mid=0.22,
        blend="plus",
    ).scale(1.0 - 0.08 * squeeze.value).move_to(star_center).at_distance(21.7)

    cutaway = P.VGroup(cut_conv, *conv_arcs, cut_rad, cut_core).at_distance(21.8)

    # Gravity arrows (inward, cool cerulean) around the perimeter
    grav_angles = [k * P.TAU / 8 + 22.5 * P.DEGREES for k in range(8)]
    grav_arrows = []
    for a in grav_angles:
        d_vec = np.array([math.cos(a), math.sin(a), 0.0])
        r_start = 3.28 - 0.24 * squeeze.value
        r_end = 2.30 - 0.16 * squeeze.value
        arr = make_force_arrow(
            tuple(star_center + d_vec * r_start),
            tuple(star_center + d_vec * r_end),
            color=BLUE_FORCE,
            stroke_width=8.0,
            tip_length=0.28,
        )
        grav_arrows.append(arr)
    gravity_group = P.Layer(*grav_arrows, glow=P.Glow(color=BLUE_FORCE, size=0.18, strength=0.8)).at_distance(21.5)

    # Fusion pressure arrows (outward, luminous cream-gold) radiating from core boundary
    fus_angles = [k * P.TAU / 8 for k in range(8)]
    fus_arrows = []
    for a in fus_angles:
        d_vec = np.array([math.cos(a), math.sin(a), 0.0])
        r_start = 0.86
        r_end = 1.82 - 0.28 * squeeze.value
        arr = make_force_arrow(
            tuple(star_center + d_vec * r_start),
            tuple(star_center + d_vec * r_end),
            color=GOLD_BRIGHT,
            stroke_width=7.5,
            tip_length=0.25,
        )
        fus_arrows.append(arr)
    fusion_group = P.Layer(*fus_arrows, glow=P.Glow(color=GOLD_WARM, size=0.18, strength=0.85)).at_distance(21.4)

    # Foreground bokeh dust specks (d=12)
    fg_dust = make_starfield(23, 8, 7.5, 4.2, distance=12, r_range=(0.06, 0.12), opacity_range=(0.14, 0.28))

    # Flat right-hand editorial HUD panel (P.Grid — crisp, zero overlap)
    page = P.Grid(
        width=12.6,
        height=6.8,
        columns=(7.2, "1fr"),
        rows=("1fr", 1.85, 1.85, 0.3, 1.75, "1fr"),
        column_gap=0.5,
        areas=[
            ".     .",
            "star  grav",
            "star  fus",
            "star  rule",
            "star  fuel",
            ".     .",
        ],
    )

    grav_icon = make_force_arrow((0.36, 0, 0), (0.0, 0, 0), color=BLUE_FORCE, stroke_width=6.0, tip_length=0.18)
    grav_card = page.area("grav").place(
        P.Flex(
            P.Flex(grav_icon, P.Text("GRAVITY", font_size=30, color=BLUE_FORCE, weight=P.BOLD), direction="row", gap=0.22, align="center"),
            P.Text("pulls every layer inward", font_size=21, color=MUTED_TEXT),
            direction="column",
            gap=0.14,
            align="start",
        ),
        align=P.LEFT,
    )

    fus_icon = make_force_arrow((0.0, 0, 0), (0.36, 0, 0), color=GOLD_WARM, stroke_width=6.0, tip_length=0.18)
    fus_card = page.area("fus").place(
        P.Flex(
            P.Flex(fus_icon, P.Text("FUSION", font_size=30, color=GOLD_WARM, weight=P.BOLD), direction="row", gap=0.22, align="center"),
            P.Text("pushes outward from the core", font_size=21, color=MUTED_TEXT),
            direction="column",
            gap=0.14,
            align="start",
        ),
        align=P.LEFT,
    )

    rule_area = page.area("rule")
    divider = rule_area.place(
        P.Line(P.ORIGIN, (min(4.1, rule_area.width - 0.1), 0, 0), stroke_color=DIM_LINE, stroke_width=1.8),
        align=P.LEFT,
    )

    # Hydrogen -> Helium core fuel gauge
    fuel_area = page.area("fuel")
    gauge_w = min(4.1, fuel_area.width - 0.1)
    gauge_h = 0.25
    fuel_title = P.Text("HYDROGEN CORE", font_size=20, color=INK_TEXT, weight=P.BOLD)
    fuel_sub = P.Text("billions of years", font_size=18, color=MUTED_TEXT)
    gauge_track = P.RoundedRectangle(
        width=gauge_w,
        height=gauge_h,
        corner_radius=0.11,
        fill_color="#1c2747",
        fill_opacity=1,
        stroke_color="#415585",
        stroke_width=1.8,
    )
    fuel_stack = fuel_area.place(
        P.Flex(fuel_title, gauge_track, fuel_sub, direction="column", gap=0.18, align="start"),
        align=P.LEFT,
    )
    bar_left = gauge_track.get_left()
    bar_right = gauge_track.get_right()
    bar_fill_w = X.maximum(0.10, gauge_w * (1.0 - burn.value))
    ash_w = X.maximum(0.06, gauge_w * burn.value)
    # Helium ash subtly filling from the right as Hydrogen burns down
    gauge_ash = P.RoundedRectangle(
        width=ash_w,
        height=gauge_h - 0.05,
        corner_radius=0.09,
        fill_color=P.LinearGradient("#4c64a8", "#6f58b8", direction=P.RIGHT),
        fill_opacity=0.65,
        stroke_width=0,
    ).move_to((bar_right[0] - ash_w * 0.5, bar_right[1], 0))
    gauge_fill = P.RoundedRectangle(
        width=bar_fill_w,
        height=gauge_h - 0.04,
        corner_radius=0.09,
        fill_color=P.LinearGradient(GOLD_BRIGHT, GOLD_WARM, GOLD_DEEP, direction=P.RIGHT),
        fill_opacity=1,
        stroke_width=0,
    ).move_to((bar_left[0] + bar_fill_w * 0.5, bar_left[1], 0))

    scene.add(sky, stars_far, stars_mid, halo, photosphere, cutaway, core_gleam, fg_dust)
    cam.aperture = 0.16
    cam.focus = 22

    v1 = scene.narrate(
        "balance/truce",
        "For billions of years, the star lives in a quiet truce. "
        "Gravity pulls every layer inward, trying to crush it.",
        **VOICE,
    )
    scene.play(
        v1,
        cam.animate(run_time=6.8, rate_func=P.smooth).travel(2.0, 0.3, 0.0),
        P.FadeIn(divider, fuel_stack, gauge_ash, gauge_fill, run_time=0.7).at(v1.cue("billions")),
        burn.animate(run_time=6.4, rate_func=P.linear).set_value(0.28).at(v1.cue("billions")),
        P.FadeIn(gravity_group, grav_card, run_time=0.8).at(v1.cue("Gravity") - 0.15),
        squeeze.animate(run_time=2.2, rate_func=P.smooth).set_value(0.95).at(v1.cue("pulls")),
    )

    v2 = scene.narrate(
        "balance/equilibrium",
        "Deep in the core, nuclear fusion pushes back out. "
        "As long as hydrogen lasts, those two forces stay locked in balance.",
        **VOICE,
    )
    scene.play(
        v2,
        cam.animate(run_time=7.6, rate_func=P.smooth).travel(1.6, -0.2, 0.0),
        burn.animate(run_time=7.4, rate_func=P.linear).set_value(0.58),
        P.FadeIn(fusion_group, fus_card, run_time=0.8).at(v2.cue("nuclear fusion") - 0.15),
        P.Sequential(
            squeeze.animate(run_time=1.7, rate_func=P.smooth).set_value(-0.55).at(v2.cue("pushes")),
            squeeze.animate(run_time=1.5, rate_func=P.smooth).set_value(0.20),
            squeeze.animate(run_time=1.6, rate_func=P.smooth).set_value(0.0),
        ),
    )
    scene.wait(0.8)
    return scene


# --------------------------------------------------------------------------- SHOT 3: RED GIANT & WHITE DWARF

def giant():
    scene = P.Scene(fps=FPS)
    cam = scene.camera

    # Deep obsidian-plum cosmos, extra wide because camera pulls BACK to reveal the giant
    sky = P.FullScreenRectangle(
        fill_color=P.RadialGradient("#1a1026", "#0b0817", "#04040a", center=0.35 * P.LEFT, radius=1.45),
        fill_opacity=1,
        stroke_width=0,
    ).scale(3.1).at_distance(200)

    stars_far = make_starfield(31, 95, 16.0, 9.5, distance=180, r_range=(0.018, 0.046))
    stars_mid = make_starfield(32, 44, 13.0, 7.5, distance=90, r_range=(0.022, 0.056), flare_count=4)

    # Trackers
    swell = P.ValueTracker(0.0)    # 0 = Sun-like star; 1 = colossal Red Giant
    shed = P.ValueTracker(0.0)     # 0 = Red Giant; 1 = outer shells drift away -> White Dwarf
    orbit_t = P.ValueTracker(0.0)  # continuous orbital motion
    star_pos = np.array([-2.25, -0.15, 0.0])

    # Tilted orbital tracks around the star (at d=24.5)
    tilt = 0.34
    orbits = []
    for a in (2.55, 4.9, 7.2):
        orb = P.Ellipse(
            width=2 * a,
            height=2 * a * tilt,
            fill_opacity=0,
            stroke_color="#536185",
            stroke_width=1.6,
            stroke_opacity=0.45 * (1.0 - 0.55 * shed.value),
        ).move_to(star_pos)
        orbits.append(orb)
    orbit_tracks = P.VGroup(*orbits).at_distance(24.5)

    # Star lamp illuminating the planets with directional warm -> crimson -> ice-blue light!
    star_lamp = P.Lamp(star_pos, front=1.6, color=GOLD_WARM, strength=1.25, reach=8.5)

    # Planet 1 (inner rocky ochre world — clearly visible on the right, then engulfed by the Red Giant!)
    p1_ang = -0.25 + 2.2 * orbit_t.value
    p1_pos = (star_pos[0] + 2.55 * X.cos(p1_ang), star_pos[1] + 2.55 * tilt * X.sin(p1_ang), 0.0)
    planet1 = P.Circle(
        0.24,
        fill_color="#cc8d5a",
        fill_opacity=X.maximum(0.0, 1.0 - X.maximum(0.0, (swell.value - 0.52) / 0.32)),
        stroke_width=0,
    )
    planet1.set_light(star_lamp, shade="#17111e")
    planet1.move_to(p1_pos).at_distance(23.5)

    # Planet 2 (mid cerulean ringed world — framed cleanly on the right/lower-right flank!)
    p2_ang = 0.25 - 0.55 * orbit_t.value
    p2_pos = (star_pos[0] + 4.9 * X.cos(p2_ang), star_pos[1] + 4.9 * tilt * X.sin(p2_ang), 0.0)
    p2_body = P.Circle(0.42, fill_color="#5a9bc4", fill_opacity=1, stroke_width=0)
    p2_body.set_light(star_lamp, shade="#12182b")
    p2_ring = P.Ellipse(width=1.42, height=0.34, fill_opacity=0, stroke_color="#d1c4a8", stroke_width=5.0,
                        stroke_opacity=0.72).rotate(-14 * P.DEGREES)
    planet2 = P.VGroup(p2_ring, p2_body).move_to(p2_pos).at_distance(23.0)

    # Planet 3 (outer dusty violet-ice world — stays majestically visible on the far right!)
    p3_ang = -0.32 + 0.38 * orbit_t.value
    p3_pos = (star_pos[0] + 7.2 * X.cos(p3_ang), star_pos[1] + 7.2 * tilt * X.sin(p3_ang), 0.0)
    planet3 = P.Circle(0.52, fill_color="#7d84b8", fill_opacity=1, stroke_width=0)
    planet3.set_light(star_lamp, shade="#121326")
    planet3.move_to(p3_pos).at_distance(22.5)

    # The Star: swells from Sun-like golden sphere (r=0.92) to colossal Red Giant (r=3.28), then contracts & fades cleanly
    giant_op = X.maximum(0.0, 1.0 - shed.value * 2.4)
    giant_scale = (1.0 + 2.55 * swell.value) * X.maximum(0.25, 1.0 - 0.55 * shed.value)

    star_halo = make_soft_halo(
        2.6,
        color_core=P.interpolate_color(GOLD_WARM, CRIMSON_HOT, swell.value),
        color_mid=P.interpolate_color(GOLD_DEEP, CRIMSON_DEEP, swell.value),
        color_edge=P.interpolate_color("#6e2914", "#4a0a14", swell.value),
        op_core=0.45,
        op_mid=0.20,
        blend="plus",
    ).scale(giant_scale).set_opacity(giant_op).move_to(star_pos).at_distance(24.2)

    star_body = P.Circle(
        0.92,
        fill_color=P.RadialGradient(
            {
                0.0: P.interpolate_color(GOLD_BRIGHT, "#ffae5c", swell.value),
                0.48: P.interpolate_color(GOLD_WARM, "#f05024", swell.value),
                0.86: P.interpolate_color(GOLD_DEEP, "#9e1c20", swell.value),
                1.0: P.interpolate_color("#c44d18", "#5c0e18", swell.value),
            },
            focus=0.25 * P.UL,
            grain=0.42,
        ),
        fill_opacity=giant_op,
        stroke_width=0,
        glow=P.Glow(color=CRIMSON_DEEP, size=0.62, strength=0.65 + 0.35 * swell.value),
    ).scale(giant_scale).move_to(star_pos).at_distance(24.0)

    # Ethereal multi-layered asymmetric planetary nebula shells (Helix/Ring-inspired) drifting off cleanly!
    shell_ramp = X.minimum(1.0, X.maximum(0.0, shed.value * 2.2))
    shell_outer = P.Annulus(
        inner_radius=2.0,
        outer_radius=3.55,
        fill_color=P.RadialGradient(
            {0.0: (TEAL_NEBULA, 0.0), 0.35: (TEAL_NEBULA, 0.34), 0.70: (VIOLET_NEBULA, 0.28), 1.0: (VIOLET_NEBULA, 0.0)},
            grain=0.58,
        ),
        fill_opacity=shell_ramp * 0.85,
        stroke_width=0,
        blend="plus",
    )
    shell_outer.stretch(1.08, 0).stretch(0.94, 1).rotate(0.28)
    shell_outer.set_edge(0.85, grain=0.65)
    shell_outer.scale(0.72 + 0.78 * shed.value).move_to(star_pos).at_distance(23.8)

    shell_inner = P.Annulus(
        inner_radius=1.05,
        outer_radius=2.25,
        fill_color=P.RadialGradient(
            {0.0: (ROSE_NEBULA, 0.0), 0.42: (TEAL_NEBULA, 0.38), 0.76: (ROSE_NEBULA, 0.26), 1.0: (ROSE_NEBULA, 0.0)},
            grain=0.52,
        ),
        fill_opacity=shell_ramp * 0.88,
        stroke_width=0,
        blend="plus",
    )
    shell_inner.stretch(0.94, 0).stretch(1.08, 1).rotate(-0.35)
    shell_inner.set_edge(0.65, grain=0.58)
    shell_inner.scale(0.68 + 0.82 * shed.value).move_to(star_pos).at_distance(23.7)

    # Faint translucent gossamer ring filament inside the planetary nebula
    shell_ring = P.Ellipse(
        width=4.1,
        height=3.6,
        fill_opacity=0,
        stroke_color=TEAL_NEBULA,
        stroke_width=3.5,
        stroke_opacity=shell_ramp * 0.35,
        blend="plus",
    ).rotate(0.22).scale(0.65 + 0.75 * shed.value).move_to(star_pos).at_distance(23.65)

    # Tiny blazing White Dwarf revealed in the tranquil cavity at the center!
    wd_op = X.minimum(1.0, X.maximum(0.0, (shed.value - 0.14) / 0.35))
    white_dwarf_halo = make_soft_halo(
        1.45,
        color_core="#ffffff",
        color_mid=BLUE_ICE,
        color_edge="#3578d4",
        op_core=0.58,
        op_mid=0.22,
        blend="plus",
    ).set_opacity(wd_op).move_to(star_pos).at_distance(23.6)

    white_dwarf = P.Circle(
        0.18,
        fill_color=P.RadialGradient("#ffffff", BLUE_ICE),
        fill_opacity=wd_op,
        stroke_width=0,
        glow=P.Glow(color=BLUE_ICE, size=0.32, strength=1.5, white=0.55),
    ).move_to(star_pos).at_distance(23.5)

    wd_flare = make_flare(0.95, "#e6f5ff", opacity=0.90).set_opacity(wd_op).move_to(star_pos).at_distance(23.4)

    # Clean minimal editorial labels in top-right corner (flat, sharp)
    page = P.Grid(
        width=12.6,
        height=7.0,
        columns=("1fr", 4.5),
        rows=(1.3, "1fr"),
        areas=[
            ". label",
            ". .",
        ],
    )
    rg_label = page.area("label").place(
        P.Flex(
            P.Text("RED GIANT", font_size=32, color=CRIMSON_HOT, weight=P.BOLD),
            P.Text("outer envelope expands", font_size=20, color=MUTED_TEXT),
            direction="column",
            gap=0.1,
            align="end",
        ),
        align=P.RIGHT,
    )
    wd_label = page.area("label").place(
        P.Flex(
            P.Text("WHITE DWARF", font_size=32, color=BLUE_ICE, weight=P.BOLD),
            P.Text("dense glowing ember", font_size=20, color=MUTED_TEXT),
            direction="column",
            gap=0.1,
            align="end",
        ),
        align=P.RIGHT,
    )

    scene.add(sky, stars_far, stars_mid, orbit_tracks,
              star_halo, star_body, shell_outer, shell_inner, shell_ring,
              white_dwarf_halo, white_dwarf, wd_flare,
              planet1, planet2, planet3)

    cam.aperture = 0.14
    cam.focus = 24

    v1 = scene.narrate(
        "giant/swell",
        "But hydrogen is finite. When the core runs dry, gravity crushes the center tighter, "
        "while the outer layers bloat into a colossal red giant.",
        **VOICE,
    )
    scene.play(
        v1,
        orbit_t.animate(run_time=8.5, rate_func=P.linear).set_value(1.2),
        swell.animate(run_time=4.4, rate_func=P.smooth).set_value(1.0).at(v1.cue("crushes")),
        star_lamp.animate(run_time=4.2).set_color(CRIMSON_HOT).at(v1.cue("crushes")),
        cam.animate(run_time=5.0, rate_func=P.smooth).travel(-9.0, 0.7, 0.0).at(v1.cue("crushes")),
        P.FadeIn(rg_label, run_time=0.8).at(v1.cue("red giant") - 0.3),
    )

    v2 = scene.narrate(
        "giant/dwarf",
        "For a star like our Sun, those loose outer shells drift into space, "
        "leaving behind a tiny white dwarf.",
        **VOICE,
    )
    scene.play(
        v2,
        orbit_t.animate(run_time=7.5, rate_func=P.linear).set_value(2.1),
        shed.animate(run_time=4.6, rate_func=P.smooth).set_value(1.0).at(v2.cue("outer shells") - 0.2),
        star_lamp.animate(run_time=2.8).set_color(BLUE_ICE).at(v2.cue("white dwarf") - 0.6),
        cam.animate(run_time=5.0, rate_func=P.smooth).travel(4.0, -0.4, 0.0).at(v2.cue("drift")),
        P.FadeOut(rg_label, run_time=0.7).at(v2.cue("drift")),
        P.FadeIn(wd_label, run_time=0.9).at(v2.cue("white dwarf") - 0.2),
    )
    scene.wait(1.0)
    return scene


# --------------------------------------------------------------------------- SHOT 4: SUPERNOVA & LEGACY

def supernova():
    scene = P.Scene(fps=FPS)
    cam = scene.camera

    sky = P.FullScreenRectangle(
        fill_color=P.RadialGradient("#12234f", "#080f24", "#03050c", radius=1.45),
        fill_opacity=1,
        stroke_width=0,
    ).scale(2.4).at_distance(200)

    stars_far = make_starfield(41, 90, 12.0, 6.8, distance=180, r_range=(0.015, 0.042))
    stars_mid = make_starfield(42, 38, 10.0, 5.8, distance=90, r_range=(0.02, 0.052), flare_count=4, avoid_radius=2.8)

    # Trackers
    implode = P.ValueTracker(0.0)   # 0 -> 1: split-second core collapse
    blast = P.ValueTracker(0.0)     # 0 -> 1: supernova detonation & remnant nebula expansion
    sg_pos = np.array([-0.9, 0.0, 0.0])

    # Towering Blue Supergiant (d=24) — seamless electric sapphire corona + textured photosphere
    giant_scale = X.maximum(0.05, 1.0 - 0.88 * implode.value)
    giant_op = X.maximum(0.0, 1.0 - blast.value * 7.0)

    sg_halo = make_soft_halo(
        5.1,
        color_core=SAPPHIRE_MID,
        color_mid=SAPPHIRE_DEEP,
        color_edge="#0d1e5c",
        op_core=0.46,
        op_mid=0.20,
        blend="plus",
    ).scale(giant_scale).set_opacity(giant_op).move_to(sg_pos).at_distance(24.3)

    sg_body = P.Circle(
        2.42,
        fill_color=P.RadialGradient(
            {0.0: SAPPHIRE_CORE, 0.45: "#66b2ff", 0.85: "#2557cc", 1.0: "#143080"},
            focus=0.28 * P.UL,
            grain=0.35,
        ),
        fill_opacity=giant_op,
        stroke_width=0,
        glow=P.Glow(color=SAPPHIRE_MID, size=0.60, strength=0.85),
    ).scale(giant_scale).move_to(sg_pos).at_distance(24.0)

    # Recessed cutaway chamber showing luminous onion-skin fusion shells (C, O, Si -> cold metallic Iron core)
    shell_well = P.Circle(
        1.78,
        fill_color="#0a1638",
        fill_opacity=0.82 * giant_op,
        stroke_color="#7dc2ff",
        stroke_width=2.0,
        stroke_opacity=0.65 * giant_op,
    ).scale(giant_scale).move_to(sg_pos).at_distance(23.85)

    shell_c = P.Circle(
        1.72,
        fill_color=P.RadialGradient(
            {0.0: ("#ffd478", 0.55), 0.78: ("#e88a32", 0.65), 1.0: ("#9c4318", 0.78)},
            grain=0.3,
        ),
        fill_opacity=giant_op,
        stroke_color="#ffd68a",
        stroke_width=2.2,
        stroke_opacity=0.8 * giant_op,
    ).scale(giant_scale).move_to(sg_pos).at_distance(23.8)

    shell_o = P.Circle(
        1.28,
        fill_color=P.RadialGradient(
            {0.0: ("#82f5ea", 0.62), 0.76: ("#34b8b8", 0.75), 1.0: ("#18697a", 0.88)},
            grain=0.28,
        ),
        fill_opacity=giant_op,
        stroke_color="#9ef7ee",
        stroke_width=2.2,
        stroke_opacity=0.85 * giant_op,
    ).scale(giant_scale).move_to(sg_pos).at_distance(23.7)

    shell_si = P.Circle(
        0.86,
        fill_color=P.RadialGradient(
            {0.0: ("#dfcfff", 0.75), 0.75: ("#956df2", 0.85), 1.0: ("#4d2d9e", 0.92)},
            grain=0.25,
        ),
        fill_opacity=giant_op,
        stroke_color="#e0d1ff",
        stroke_width=2.0,
        stroke_opacity=0.9 * giant_op,
    ).scale(giant_scale).move_to(sg_pos).at_distance(23.6)

    iron_core = P.Circle(
        0.48,
        fill_color=P.RadialGradient(
            {0.0: IRON_LIGHT, 0.45: IRON_MID, 0.88: IRON_DARK, 1.0: "#171c26"},
            focus=0.32 * P.UL,
            grain=0.35,
        ),
        fill_opacity=giant_op,
        stroke_color="#171b24",
        stroke_width=3.2,
        stroke_opacity=giant_op,
    ).scale(X.maximum(0.10, 1.0 - 0.76 * implode.value)).move_to(sg_pos).at_distance(23.5)

    # Supernova detonation: blinding flash + dual shockwaves + organic asymmetric Crab/Veil remnant!
    flash_op = X.maximum(0.0, X.sin(X.minimum(1.0, blast.value * 4.2) * P.PI)) * 0.90
    flash = P.FullScreenRectangle(
        fill_color=P.RadialGradient("#ffffff", BLUE_ICE, (SAPPHIRE_MID, 0.35), radius=1.3),
        fill_opacity=flash_op,
        stroke_width=0,
        blend="plus",
    ).scale(1.9).at_distance(22.8)

    shock_lead = P.Circle(
        0.35 + 8.8 * blast.value,
        fill_opacity=0,
        stroke_color=BLUE_ICE,
        stroke_width=13.0 * (1.0 - 0.75 * blast.value),
        stroke_opacity=X.maximum(0.0, X.sin(X.minimum(1.0, blast.value * 1.25) * P.PI) * 0.92),
        blend="plus",
    ).move_to(sg_pos).at_distance(23.1)

    shock_trail = P.Circle(
        0.2 + 6.5 * blast.value,
        fill_opacity=0,
        stroke_color=GOLD_WARM,
        stroke_width=8.5 * (1.0 - 0.65 * blast.value),
        stroke_opacity=X.maximum(0.0, X.sin(X.minimum(1.0, blast.value * 1.1) * P.PI) * 0.78),
        blend="plus",
    ).move_to(sg_pos).at_distance(23.2)

    # Organic, asymmetric, multi-depth supernova remnant clouds (replacing the uniform 10-blob ring!)
    rem_vis = X.maximum(0.0, X.minimum(1.0, (blast.value - 0.03) * 3.8))
    blast_root = X.sqrt(X.maximum(0.0, blast.value))

    # Deep sweeping outer plumes at d=24.2 (varied angles, radii, elongations, and soft veils)
    outer_plumes_spec = [
        # (angle, reach, w, h, tilt, c_in, c_out, op, soft)
        (0.18, 2.85, 5.2, 2.3, 0.42, GOLD_WARM, "#b84e16", 0.44, 1.35),
        (0.88, 2.15, 4.4, 2.5, -0.30, ROSE_NEBULA, "#871b48", 0.48, 1.25),
        (1.62, 3.10, 5.4, 2.1, 0.68, TEAL_NEBULA, "#126378", 0.46, 1.35),
        (2.38, 1.75, 4.0, 2.6, -0.55, VIOLET_NEBULA, "#47208c", 0.46, 1.20),
        (2.96, 3.35, 5.1, 2.0, 0.15, CRIMSON_HOT, "#8f1b24", 0.42, 1.30),
        (3.75, 2.30, 4.6, 2.4, -0.45, TEAL_NEBULA, "#165c78", 0.48, 1.25),
        (4.55, 2.95, 5.3, 2.2, 0.52, VIOLET_NEBULA, "#3a1b7a", 0.44, 1.35),
        (5.42, 2.05, 4.3, 2.5, -0.22, "#ff8b4a", "#9c2d1b", 0.46, 1.20),
    ]
    remnant_far_parts = []
    for ang, reach, w, h, tilt_a, c_in, c_out, op, soft in outer_plumes_spec:
        r_dist = 0.18 + reach * blast_root
        plume = make_nebula_patch(w, h, c_in, c_out, opacity=op, angle=tilt_a, grain=0.60, soft=soft, blend="plus")
        plume.scale(0.30 + 1.05 * blast.value).move_to(
            (sg_pos[0] + r_dist * math.cos(ang), sg_pos[1] + r_dist * math.sin(ang) * 0.80, 0)
        )
        plume.set_opacity(rem_vis)
        remnant_far_parts.append(plume)
    remnant_far = P.VGroup(*remnant_far_parts).at_distance(24.2)

    # Brighter, irregular inner knots & billowing filaments at d=23.5 (giving real 3D parallax inside the cloud!)
    inner_knots_spec = [
        (0.42, 1.15, 2.6, 1.3, 0.78, GOLD_BRIGHT, GOLD_DEEP, 0.50, 0.85),
        (1.25, 1.48, 2.9, 1.5, -0.48, TEAL_NEBULA, "#1a7a8a", 0.52, 0.90),
        (2.12, 0.95, 2.3, 1.4, 0.35, ROSE_NEBULA, "#9e2458", 0.48, 0.80),
        (3.28, 1.62, 3.1, 1.3, -0.72, GOLD_WARM, "#b84e18", 0.48, 0.90),
        (4.18, 1.22, 2.7, 1.5, 0.25, VIOLET_NEBULA, "#562ca8", 0.46, 0.85),
        (5.05, 1.55, 2.8, 1.2, -0.58, ROSE_NEBULA, "#a8244f", 0.50, 0.85),
        (5.88, 0.82, 2.2, 1.3, 0.48, TEAL_NEBULA, "#186b82", 0.46, 0.80),
    ]
    remnant_near_parts = []
    for ang, reach, w, h, tilt_a, c_in, c_out, op, soft in inner_knots_spec:
        r_dist = 0.12 + reach * blast_root
        knot = make_nebula_patch(w, h, c_in, c_out, opacity=op, angle=tilt_a, grain=0.52, soft=soft, blend="plus")
        knot.scale(0.28 + 0.96 * blast.value).move_to(
            (sg_pos[0] + r_dist * math.cos(ang), sg_pos[1] + r_dist * math.sin(ang) * 0.84, 0)
        )
        knot.set_opacity(rem_vis)
        remnant_near_parts.append(knot)

    # Tangled, asymmetric filamentary shock-ribbons (varied radii, slight offsets, and stroke weights!)
    fil_rng = np.random.default_rng(777)
    fil_colors = (TEAL_NEBULA, GOLD_WARM, ROSE_NEBULA, BLUE_ICE, VIOLET_NEBULA, "#ff9957")
    for k in range(20):
        ang = float(fil_rng.uniform(0, P.TAU))
        span = float(fil_rng.uniform(0.32, 0.85))
        col = fil_colors[k % len(fil_colors)]
        reach = float(fil_rng.uniform(1.15, 3.75))
        sx = float(fil_rng.uniform(0.88, 1.24))
        sy = float(fil_rng.uniform(0.72, 1.05))
        ox = float(fil_rng.uniform(-0.55, 0.55))
        oy = float(fil_rng.uniform(-0.40, 0.40))
        sw = float(fil_rng.uniform(2.2, 4.8))
        r_fil = 0.25 + reach * blast_root
        arc = P.Arc(
            radius=1.0,
            start_angle=ang - span * 0.5,
            angle=span,
            stroke_color=col,
            stroke_width=sw * (1.0 - 0.30 * blast.value),
            stroke_opacity=rem_vis * float(fil_rng.uniform(0.40, 0.72)),
            blend="plus",
        ).stretch(sx, 0).stretch(sy, 1).scale(r_fil, about_point=P.ORIGIN).shift(
            (sg_pos[0] + ox * blast_root, sg_pos[1] + oy * blast_root, 0)
        )
        remnant_near_parts.append(arc)

    remnant_near = P.VGroup(*remnant_near_parts).at_distance(23.5)

    # Inner sapphire-cyan pulsar wind nebula glow right around the remnant core
    pwn = make_soft_halo(
        2.3,
        color_core=BLUE_ICE,
        color_mid=TEAL_NEBULA,
        color_edge=VIOLET_NEBULA,
        op_core=0.34,
        op_mid=0.14,
        blend="plus",
    ).scale(0.35 + 0.82 * blast.value).set_opacity(rem_vis).move_to(sg_pos).at_distance(23.45)

    # Multi-depth glowing ejecta embers streaming outward in organic clusters across 3 depth planes!
    rng = np.random.default_rng(409)
    jet_angles = (0.25, 1.45, 2.85, 4.10, 5.30)
    spark_colors = (GOLD_BRIGHT, GOLD_WARM, TEAL_NEBULA, ROSE_NEBULA, BLUE_ICE, "#ff9b6a")
    spark_layers = []
    for dist, n_sparks, r_scale, speed_scale in ((24.0, 34, 0.052, 5.5), (16.5, 18, 0.082, 6.6), (10.8, 9, 0.125, 7.8)):
        sparks = []
        for k in range(n_sparks):
            if k % 3 != 0:
                base_ang = jet_angles[k % len(jet_angles)]
                ang = base_ang + float(rng.normal(0.0, 0.32))
            else:
                ang = float(rng.uniform(0, P.TAU))
            speed = float(rng.uniform(0.36, 1.05)) * speed_scale
            rad = float(rng.uniform(0.50, 1.25)) * r_scale
            col = spark_colors[int(rng.integers(0, len(spark_colors)))]
            dist_live = 0.15 + speed * blast_root
            sp = P.Circle(rad, fill_color=col, fill_opacity=rem_vis * 0.92, stroke_width=0, blend="plus")
            sp.move_to((sg_pos[0] + dist_live * math.cos(ang), sg_pos[1] + dist_live * math.sin(ang) * 0.84, 0))
            sparks.append(sp)
        spark_layers.append(P.VGroup(*sparks).at_distance(dist))

    # Jewel-like pulsing neutron star left at the tranquil center of the remnant
    ns_op = X.maximum(0.0, X.minimum(1.0, (blast.value - 0.16) * 2.8))
    neutron_star = P.VGroup(
        P.Circle(0.13, fill_color="#ffffff", fill_opacity=ns_op, stroke_width=0,
                 glow=P.Glow(color=BLUE_ICE, size=0.30, strength=1.4, white=0.55)),
        make_flare(1.25, BLUE_ICE, opacity=0.88).set_opacity(ns_op),
    ).move_to(sg_pos).at_distance(23.4)

    # Minimal, crisp right-side shell legend (illuminates as narrator names C, O, Si, Fe; vanishes cleanly before collapse!)
    page = P.Grid(
        width=12.6,
        height=7.0,
        columns=(8.6, "1fr"),
        rows=("1fr", 0.75, 0.75, 0.75, 1.05, "1fr"),
        column_gap=0.4,
        areas=[
            ". .",
            ". leg_c",
            ". leg_o",
            ". leg_si",
            ". leg_fe",
            ". .",
        ],
    )

    def shell_row(area_name: str, sym: str, name: str, col: str, sub: str | None = None):
        dot = P.Circle(0.10, fill_color=col, fill_opacity=1, stroke_width=0)
        head = P.Flex(
            dot,
            P.Text(sym, font_size=26, color=col, weight=P.BOLD),
            P.Text(name, font_size=22, color=INK_TEXT),
            direction="row",
            gap=0.18,
            align="center",
        )
        if sub is None:
            return page.area(area_name).place(head, align=P.LEFT)
        return page.area(area_name).place(
            P.Flex(head, P.Text(sub, font_size=18, color=MUTED_TEXT), direction="column", gap=0.06, align="start"),
            align=P.LEFT,
        )

    leg_c = shell_row("leg_c", "C", "Carbon", "#ffd080")
    leg_o = shell_row("leg_o", "O", "Oxygen", "#82f5ea")
    leg_si = shell_row("leg_si", "Si", "Silicon", "#d4bdff")
    leg_fe = shell_row("leg_fe", "Fe", "Iron Core", IRON_LIGHT, sub="fusion stops")

    scene.add(sky, stars_far, stars_mid, sg_halo, sg_body,
              remnant_far, remnant_near, pwn, *spark_layers, neutron_star, shock_trail, shock_lead, flash)
    cam.aperture = 0.20
    cam.focus = 24

    v1 = scene.narrate(
        "supernova/shells",
        "A giant star meets a fiercer end. It fuses carbon, oxygen, and silicon, "
        "until its heart turns to iron.",
        **VOICE,
    )
    scene.play(
        v1,
        cam.animate(run_time=7.4, rate_func=P.smooth).travel(2.6),
        P.FadeIn(shell_well, shell_c, leg_c, run_time=0.6).at(v1.cue("carbon") - 0.1),
        P.FadeIn(shell_o, leg_o, run_time=0.6).at(v1.cue("oxygen") - 0.1),
        P.FadeIn(shell_si, leg_si, run_time=0.6).at(v1.cue("silicon") - 0.1),
        P.FadeIn(iron_core, leg_fe, run_time=0.75).at(v1.cue("iron") - 0.15),
    )

    v2 = scene.narrate(
        "supernova/blast",
        "Iron cannot fuel the fire. In less than a second, the core collapses, "
        "and the star detonates in a supernova—scattering the atoms of future worlds across the dark.",
        **VOICE,
    )
    collapse_anim = implode.animate(run_time=0.65, rate_func=P.rush_into).set_value(1.0).at(v2.cue("collapses") - 0.05)
    scene.play(
        v2,
        P.FadeOut(leg_c, leg_o, leg_si, leg_fe, run_time=0.45).at(v2.cue("second")),
        collapse_anim,
        blast.animate(run_time=6.4, rate_func=P.rush_from).set_value(1.0).at(collapse_anim.end),
        cam.animate(run_time=7.0, rate_func=P.smooth).travel(6.2).at(collapse_anim.end),
    )
    scene.wait(1.2)
    return scene


film = P.Film(nursery, balance, giant, supernova)

if __name__ == "__main__":
    P.run(film)
