"""Graphs as Matrices: how powers of an adjacency matrix count walks through a network.

Viewer-requested revision: color each factor of the dot product by its source (amber for Row 1,
cyan for Column 3) and label every term with its intermediate node (via 1..via 4) so viewers can
map each product directly onto the graph.
"""

from __future__ import annotations

import numpy as np
import palladion as P

# --------------------------------------------------------------------------- palette & theme

BG_CENTER = "#131e33"
BG_EDGE = "#080d17"
CARD_FILL = "#0f1829"
CARD_STROKE = "#253756"

TEXT_HI = "#f1f5f9"
TEXT_MID = "#94a3b8"
TEXT_DIM = "#4a5c78"

EDGE_BASE = "#3c5275"
NODE_FILL = "#162540"
NODE_RIM = "#84a9d9"

AMBER = "#ffbe55"       # source / row 1 / outgoing
AMBER_DIM = "#8a6d3b"   # muted zero from row 1
CYAN = "#56ccf2"        # target / column 3 / incoming
CYAN_DIM = "#366c80"    # muted zero from column 3
MINT = "#64f0b5"        # shared bridge / 2-step walks
GOLD = "#ffd166"        # answer / emphasis
CORAL = "#ff7b89"       # diagonal / vertex degrees
VIOLET = "#b794f4"      # 3-step / general A^k walk

VOICE = dict(provider="elevenlabs", model="eleven_multilingual_v2", voice="JBFqnCBsd6RMkjVDRZzb")

# --------------------------------------------------------------------------- graph data

# 4-node diamond with a vertical bridge (2--4): symmetric, rich 2-step and 3-step walks, degrees (2, 3, 2, 3).
NODES = (1, 2, 3, 4)
EDGES = ((1, 2), (2, 3), (3, 4), (4, 1), (2, 4))
NODE_POS = {
    1: (-0.82, 0.0),
    2: (0.0, 0.78),
    3: (0.82, 0.0),
    4: (0.0, -0.78),
}

N = len(NODES)
A_DATA = np.zeros((N, N), dtype=int)
for _u, _v in EDGES:
    A_DATA[_u - 1, _v - 1] = 1
    A_DATA[_v - 1, _u - 1] = 1
A2_DATA = A_DATA @ A_DATA
A3_DATA = A2_DATA @ A_DATA
DEGREES = {u: int(A2_DATA[u - 1, u - 1]) for u in NODES}

SRC, DST = 1, 3
BRIDGES = [m for m in NODES if A_DATA[SRC - 1, m - 1] and A_DATA[m - 1, DST - 1]]
THREE_STEP_WALK = (1, 2, 4, 3)


def edge_key(u: int, v: int) -> tuple[int, int]:
    return (u, v) if u < v else (v, u)


def trimmed_endpoints(p_u: np.ndarray, p_v: np.ndarray, pad: float) -> tuple[np.ndarray, np.ndarray]:
    d = p_v - p_u
    unit = d / float(np.linalg.norm(d))
    return p_u + unit * pad, p_v - unit * pad


# --------------------------------------------------------------------------- matrix builder

def make_matrix_block(
    data: np.ndarray,
    *,
    title_tex: str,
    title_subtitle: str | None = None,
    title_color: str = TEXT_HI,
    font_size: int = 24,
    h_buff: float = 0.40,
    v_buff: float = 0.44,
    bracket_h_buff: float = 0.14,
    dim_zeros: bool = True,
    show_headers: bool = True,
    header_color: str = TEXT_DIM,
    bracket_color: str = "#6b84a8",
    key: str,
) -> dict:
    """Build a crisp styled matrix with optional row/column indices and title above it."""
    rows = [[str(int(v)) for v in row] for row in data]
    mat = P.Matrix(
        rows,
        v_buff=v_buff,
        h_buff=h_buff,
        bracket_h_buff=bracket_h_buff,
        bracket_v_buff=0.14,
        element_alignment_corner=P.ORIGIN,
        element_to_mobject_config={"font_size": font_size},
        bracket_config={"color": bracket_color},
        key=key,
    )
    for r in range(data.shape[0]):
        for c in range(data.shape[1]):
            entry = mat.mob_matrix[r][c]
            val = int(data[r, c])
            entry.set_color(TEXT_DIM if (dim_zeros and val == 0) else TEXT_HI)

    parts = [mat]
    row_hdrs, col_hdrs = [], []
    if show_headers:
        hdr_size = max(15, int(font_size * 0.62))
        left_x = mat.get_left()[0] - 0.21
        top_y = mat.get_top()[1] + 0.19
        for i, node in enumerate(NODES):
            rh = P.Text(str(node), font_size=hdr_size, color=header_color, key=f"{key}.rh.{node}")
            rh.move_to((left_x, mat.mob_matrix[i][0].get_center()[1], 0.0))
            row_hdrs.append(rh)
            ch = P.Text(str(node), font_size=hdr_size, color=header_color, key=f"{key}.ch.{node}")
            ch.move_to((mat.mob_matrix[0][i].get_center()[0], top_y, 0.0))
            col_hdrs.append(ch)
        parts.extend(row_hdrs)
        parts.extend(col_hdrs)

    title_main = P.MathTex(title_tex, font_size=max(28, int(font_size * 1.18)), color=title_color, key=f"{key}.title")
    if title_subtitle:
        sub = P.Text(title_subtitle, font_size=21, color=TEXT_MID, key=f"{key}.sub")
        sub.next_to(title_main, P.RIGHT, buff=0.18, align="baseline")
        title = P.VGroup(title_main, sub)
    else:
        title = title_main

    top_anchor = col_hdrs[0].get_top()[1] if col_hdrs else mat.get_top()[1]
    title.move_to((mat.get_center()[0], top_anchor + 0.36, 0.0))
    parts.append(title)

    group = P.VGroup(*parts)
    return {
        "group": group,
        "matrix": mat,
        "title": title,
        "row_hdrs": row_hdrs,
        "col_hdrs": col_hdrs,
    }


def row_pill(mat: P.Matrix, r: int, color: str, *, key: str, z_index: int = 1) -> P.RoundedRectangle:
    row = mat.get_rows()[r]
    return P.RoundedRectangle(
        width=row.width + 0.26,
        height=row.height + 0.20,
        corner_radius=0.09,
        fill_color=color,
        fill_opacity=0.20,
        stroke_color=color,
        stroke_width=2.0,
        z_index=z_index,
        key=key,
    ).move_to(row.get_center())


def col_pill(mat: P.Matrix, c: int, color: str, *, key: str, z_index: int = 1) -> P.RoundedRectangle:
    col = mat.get_columns()[c]
    return P.RoundedRectangle(
        width=col.width + 0.24,
        height=col.height + 0.22,
        corner_radius=0.09,
        fill_color=color,
        fill_opacity=0.20,
        stroke_color=color,
        stroke_width=2.0,
        z_index=z_index,
        key=key,
    ).move_to(col.get_center())


def cell_box(mat: P.Matrix, r: int, c: int, color: str, *, key: str, z_index: int = 1) -> P.RoundedRectangle:
    cell = mat.mob_matrix[r][c]
    return P.RoundedRectangle(
        width=max(0.30, cell.width + 0.16),
        height=max(0.30, cell.height + 0.16),
        corner_radius=0.08,
        fill_color=color,
        fill_opacity=0.24,
        stroke_color=color,
        stroke_width=2.1,
        z_index=z_index,
        key=key,
    ).move_to(cell.get_center())


# --------------------------------------------------------------------------- scene build

def build() -> P.Scene:
    P.set_theme(font="Noto Sans", background=BG_EDGE)
    scene = P.Scene(fps=60, background=BG_EDGE)

    backdrop = P.FullScreenRectangle(
        fill_color=P.RadialGradient(BG_CENTER, BG_EDGE),
        fill_opacity=1.0,
        stroke_width=0,
        z_index=-10,
        key="backdrop",
    )

    page = P.Grid(
        width=13.2,
        height=7.3,
        columns=(4.85, "1fr"),
        rows=(0.80, "1fr", 1.12),
        column_gap=0.40,
        row_gap=0.22,
        areas=[
            "header  header",
            "graph   algebra",
            "footer  footer",
        ],
    )

    header_area = page.area("header")
    graph_area = page.area("graph")
    algebra_area = page.area("algebra")
    footer_area = page.area("footer")

    # Header: title left, chapter pill right
    header_left, header_right = header_area.columns(("1fr", 4.6), gap=0.3)
    main_title = header_left.place(
        P.Text("Graphs as Matrices", font_size=36, weight=P.BOLD, color=TEXT_HI, key="main_title"),
        align=P.LEFT,
    )
    subtitle_line = P.Line(
        (header_area.x0, header_area.y0 - 0.04, 0.0),
        (header_area.x1, header_area.y0 - 0.04, 0.0),
        color=CARD_STROKE,
        stroke_width=1.4,
        z_index=-2,
        key="header_rule",
    )

    def make_badge(text: str, accent: str, key: str) -> P.VGroup:
        lbl = P.Text(text, font_size=18, weight=P.BOLD, color=accent, key=f"{key}.txt")
        pill = P.RoundedRectangle(
            width=lbl.width + 0.44,
            height=lbl.height + 0.24,
            corner_radius=0.18,
            fill_color=accent,
            fill_opacity=0.14,
            stroke_color=accent,
            stroke_width=1.5,
            key=f"{key}.bg",
        ).move_to(lbl)
        return header_right.place(P.VGroup(pill, lbl), align=P.RIGHT)

    badge_1 = make_badge("01  ADJACENCY MATRIX", NODE_RIM, "badge1")
    badge_2 = make_badge("02  TWO-STEP WALKS", AMBER, "badge2")
    badge_3 = make_badge("03  MATRIX MULTIPLICATION", MINT, "badge3")
    badge_4 = make_badge("04  DIAGONAL = DEGREES", CORAL, "badge4")
    badge_5 = make_badge("05  HIGHER POWERS", VIOLET, "badge5")

    # Panel cards
    def make_card(area: P.Area, key: str) -> P.RoundedRectangle:
        return P.RoundedRectangle(
            width=area.width,
            height=area.height,
            corner_radius=0.22,
            fill_color=CARD_FILL,
            fill_opacity=0.92,
            stroke_color=CARD_STROKE,
            stroke_width=1.6,
            shadow=P.Shadow(blur=0.35, offset=(0, -0.14), opacity=0.45),
            z_index=-5,
            key=key,
        ).move_to((0.5 * (area.x0 + area.x1), 0.5 * (area.y0 + area.y1), 0.0))

    graph_card = make_card(graph_area, "graph_card")
    algebra_card = make_card(algebra_area, "algebra_card")
    footer_card = P.RoundedRectangle(
        width=footer_area.width,
        height=footer_area.height,
        corner_radius=0.18,
        fill_color="#101b30",
        fill_opacity=0.88,
        stroke_color=CARD_STROKE,
        stroke_width=1.4,
        z_index=-5,
        key="footer_card",
    ).move_to((0.5 * (footer_area.x0 + footer_area.x1), 0.5 * (footer_area.y0 + footer_area.y1), 0.0))

    # ----------------------------------------------------------------------- graph geometry

    gx = 0.5 * (graph_area.x0 + graph_area.x1)
    gy = 0.5 * (graph_area.y0 + graph_area.y1) - 0.06
    g_rx = graph_area.width * 0.34
    g_ry = graph_area.height * 0.33
    node_r = 0.35

    pts = {u: np.array([gx + NODE_POS[u][0] * g_rx, gy + NODE_POS[u][1] * g_ry, 0.0]) for u in NODES}

    graph_caption = P.Text("4-Node Network  G", font_size=18, color=TEXT_MID, key="graph_caption")
    graph_caption.move_to((gx, graph_area.y1 - 0.34, 0.0))

    base_edges = {}
    for u, v in EDGES:
        p0, p1 = trimmed_endpoints(pts[u], pts[v], node_r)
        base_edges[edge_key(u, v)] = P.Line(
            p0, p1, color=EDGE_BASE, stroke_width=4.0, z_index=0, key=f"edge.{u}.{v}",
        )

    halo_colors = {1: AMBER, 2: MINT, 3: CYAN, 4: MINT}
    node_circles, node_labels, node_halos = {}, {}, {}
    for u in NODES:
        circle = P.Circle(
            radius=node_r,
            fill_color=P.RadialGradient("#223a63", NODE_FILL, focus=0.35 * P.UL),
            fill_opacity=1.0,
            stroke_color=NODE_RIM,
            stroke_width=2.8,
            shadow=P.Shadow(blur=0.22, offset=(0, -0.08), opacity=0.45),
            z_index=3,
            key=f"node.{u}",
        ).move_to(pts[u])
        label = P.Text(str(u), font_size=28, weight=P.BOLD, color=TEXT_HI, z_index=4, key=f"nlabel.{u}").move_to(pts[u])
        halo = P.Circle(
            radius=node_r + 0.09,
            fill_opacity=0.0,
            stroke_color=halo_colors[u],
            stroke_width=3.2,
            glow=P.Glow(strength=1.1, size=0.22),
            z_index=2,
            key=f"halo.{u}",
        ).move_to(pts[u])
        node_circles[u] = circle
        node_labels[u] = label
        node_halos[u] = halo

    deg_offsets = {
        1: np.array([-0.14, -0.78, 0.0]),
        2: np.array([0.92, 0.22, 0.0]),
        3: np.array([0.14, -0.78, 0.0]),
        4: np.array([0.92, -0.22, 0.0]),
    }
    deg_badges = {}
    for u in NODES:
        txt = P.Text(f"deg = {DEGREES[u]}", font_size=17, weight=P.BOLD, color=CORAL, z_index=5, key=f"deg.{u}.t")
        bg = P.RoundedRectangle(
            width=txt.width + 0.26,
            height=txt.height + 0.16,
            corner_radius=0.10,
            fill_color="#2a1520",
            fill_opacity=0.92,
            stroke_color=CORAL,
            stroke_width=1.4,
            z_index=4,
            key=f"deg.{u}.bg",
        ).move_to(txt)
        deg_badges[u] = P.VGroup(bg, txt).move_to(pts[u] + deg_offsets[u])

    # ----------------------------------------------------------------------- algebra stage: Phase 1-2 (Large A)

    alg_cx = 0.5 * (algebra_area.x0 + algebra_area.x1)
    alg_cy = 0.5 * (algebra_area.y0 + algebra_area.y1)

    A_big = make_matrix_block(
        A_DATA,
        title_tex="A",
        title_subtitle="(adjacency matrix)",
        title_color=TEXT_HI,
        font_size=34,
        h_buff=0.76,
        v_buff=0.66,
        bracket_h_buff=0.18,
        dim_zeros=True,
        show_headers=True,
        header_color=TEXT_MID,
        key="Abig",
    )
    A_big["group"].move_to((alg_cx, alg_cy + 0.02, 0.0))

    sym_diag_boxes = [
        P.RoundedRectangle(
            width=0.44, height=0.44, corner_radius=0.08,
            fill_color=NODE_RIM, fill_opacity=0.10,
            stroke_color=NODE_RIM, stroke_width=1.2,
            z_index=1, key=f"sym_diag.{i}",
        ).move_to(A_big["matrix"].mob_matrix[i][i].get_center())
        for i in range(N)
    ]
    sym_box_12 = cell_box(A_big["matrix"], 0, 1, GOLD, key="sym_12")
    sym_box_21 = cell_box(A_big["matrix"], 1, 0, GOLD, key="sym_21")

    zero_box_13 = cell_box(A_big["matrix"], SRC - 1, DST - 1, CORAL, key="zero_13")
    big_row1_pill = row_pill(A_big["matrix"], SRC - 1, AMBER, key="big_row1")
    big_col3_pill = col_pill(A_big["matrix"], DST - 1, CYAN, key="big_col3")

    # ----------------------------------------------------------------------- algebra stage: Phase 3-5 (A · A = A^2, then A^2 · A = A^3)

    def layout_product(left_blk: dict, right_blk: dict, res_blk: dict, times_m: P.MathTex, eq_m: P.MathTex) -> None:
        gap_op = 0.15
        w_l = left_blk["group"].width
        w_t = times_m.width
        w_r = right_blk["group"].width
        w_e = eq_m.width
        w_s = res_blk["group"].width
        total_w = w_l + w_t + w_r + w_e + w_s + 4 * gap_op
        start_x = alg_cx - 0.5 * total_w
        mat_cy = alg_cy - 0.02

        def place_x(blk: dict, left_edge: float) -> float:
            cx = left_edge + 0.5 * blk["group"].width
            dy = mat_cy - blk["matrix"].get_center()[1]
            dx = cx - blk["group"].get_center()[0]
            blk["group"].shift((dx, dy, 0.0))
            return left_edge + blk["group"].width

        cur_x = place_x(left_blk, start_x) + gap_op
        times_m.move_to((cur_x + 0.5 * w_t, mat_cy, 0.0))
        cur_x += w_t + gap_op
        cur_x = place_x(right_blk, cur_x) + gap_op
        eq_m.move_to((cur_x + 0.5 * w_e, mat_cy, 0.0))
        cur_x += w_e + gap_op
        place_x(res_blk, cur_x)

    mat_kw = dict(font_size=22, h_buff=0.36, v_buff=0.43, bracket_h_buff=0.11, show_headers=True, header_color=TEXT_DIM)

    A_left = make_matrix_block(A_DATA, title_tex="A", title_color=AMBER, dim_zeros=True, key="Aleft", **mat_kw)
    A_right = make_matrix_block(A_DATA, title_tex="A", title_color=CYAN, dim_zeros=True, key="Aright", **mat_kw)
    A_sq = make_matrix_block(A2_DATA, title_tex="A^2", title_color=MINT, dim_zeros=False, key="Asq", **mat_kw)
    times_sym = P.MathTex(r"\cdot", font_size=36, color=TEXT_MID, key="times_sym")
    eq_sym = P.MathTex(r"=", font_size=30, color=TEXT_MID, key="eq_sym")
    layout_product(A_left, A_right, A_sq, times_sym, eq_sym)

    prod_group = P.VGroup(A_left["group"], times_sym, A_right["group"], eq_sym, A_sq["group"])
    max_prod_w = algebra_area.width - 0.70
    prod_scale = min(1.0, max_prod_w / prod_group.width)
    if prod_scale < 1.0:
        prod_group.scale(prod_scale)
    prod_group.move_to((alg_cx, alg_cy + 0.12, 0.0))

    A2_left = make_matrix_block(A2_DATA, title_tex="A^2", title_color=MINT, dim_zeros=False, key="A2left", **mat_kw)
    A3_res = make_matrix_block(A3_DATA, title_tex="A^3", title_color=VIOLET, dim_zeros=False, key="A3res", **mat_kw)
    if prod_scale < 1.0:
        A2_left["group"].scale(prod_scale)
        A3_res["group"].scale(prod_scale)
    A2_left["group"].shift(A_left["matrix"].get_center() - A2_left["matrix"].get_center())
    A3_res["group"].shift(A_sq["matrix"].get_center() - A3_res["matrix"].get_center())
    A3_res["matrix"].mob_matrix[SRC - 1][DST - 1].set_color(VIOLET)
    A3_res["row_hdrs"][SRC - 1].set_color(VIOLET)
    A3_res["col_hdrs"][DST - 1].set_color(VIOLET)
    a3_cell_13 = cell_box(A3_res["matrix"], SRC - 1, DST - 1, VIOLET, key="a3_13")

    left_row1_pill = row_pill(A_left["matrix"], SRC - 1, AMBER, key="left_row1")
    right_col3_pill = col_pill(A_right["matrix"], DST - 1, CYAN, key="right_col3")
    sq_cell_13 = cell_box(A_sq["matrix"], SRC - 1, DST - 1, MINT, key="sq_13")

    match_boxes = {}
    for m in BRIDGES:
        idx = m - 1
        match_boxes[m] = (
            cell_box(A_left["matrix"], SRC - 1, idx, MINT, key=f"ml.{m}", z_index=2),
            cell_box(A_right["matrix"], idx, DST - 1, MINT, key=f"mr.{m}", z_index=2),
        )

    diag_boxes = [cell_box(A_sq["matrix"], i, i, CORAL, key=f"diag.{i}", z_index=1) for i in range(N)]

    sub_note_area = P.Area(algebra_area.x0 + 0.35, algebra_area.y0 + 0.14, algebra_area.x1 - 0.35, algebra_area.y0 + 0.64)
    sq_sub_note = sub_note_area.place(
        P.Text("Row 1 · Column 3 counts shared bridges between 1 and 3", font_size=18, color=TEXT_MID, key="sq_sub_note"),
        align=P.ORIGIN,
    )
    diag_sub_note = sub_note_area.place(
        P.Text("Diagonal entries count 2-step round trips: out and back", font_size=18, color=CORAL, key="diag_sub_note"),
        align=P.ORIGIN,
    )
    pow_sub_note = sub_note_area.place(
        P.Text("3-step walk:  1 → 2 → 4 → 3   (counted in A³ at row 1, col 3)", font_size=18, color=VIOLET, key="pow_sub_note"),
        align=P.ORIGIN,
    )

    # ----------------------------------------------------------------------- footer formulas

    footer_inner = P.Area(footer_area.x0 + 0.35, footer_area.y0 + 0.08, footer_area.x1 - 0.35, footer_area.y1 - 0.08)
    footer_top = P.Area(footer_area.x0 + 0.35, footer_area.y0 + 0.38, footer_area.x1 - 0.35, footer_area.y1 - 0.08)

    eq_def = footer_inner.place(
        P.MathTex(r"A_{ij} = 1 \iff \text{nodes } i \text{ and } j \text{ share an edge}", r"\qquad (A = A^{\top})",
                  font_size=33, color=TEXT_HI, key="eq_def"),
        align=P.ORIGIN,
    )
    eq_def[1].set_color(GOLD)

    eq_zero = footer_inner.place(
        P.MathTex(r"A_{13} = 0", r"\quad\text{— no direct edge, yet can we reach } 3 \text{ in two steps?}",
                  font_size=33, color=TEXT_HI, key="eq_zero"),
        align=P.ORIGIN,
    )
    eq_zero[0].set_color(CORAL)

    eq_mul_intro = footer_inner.place(
        P.MathTex(r"(A^2)_{13} =", r"\text{Row } 1", r"\cdot", r"\text{Column } 3", r"= \sum\nolimits_{m=1}^{4} A_{1m}\,A_{m3}",
                  font_size=33, color=TEXT_HI, key="eq_mul_intro"),
        align=P.ORIGIN,
    )
    eq_mul_intro[1].set_color(AMBER)
    eq_mul_intro[3].set_color(CYAN)
    eq_mul_intro[4].set_color(TEXT_MID)

    # Viewer-requested change: color every factor by its source (amber = Row 1, cyan = Col 3)
    # and place crisp "via m" node tags directly beneath every term of the dot product.
    def build_dot_equation(rhs_tex: str, ans_color: str, key: str) -> P.MathTex:
        tokens = [r"(A^2)_{13} ="]
        for i, m in enumerate(NODES):
            if i > 0:
                tokens.append(r"+")
            a_val = int(A_DATA[SRC - 1, m - 1])
            b_val = int(A_DATA[m - 1, DST - 1])
            tokens.extend([str(a_val), r"\cdot", str(b_val)])
        tokens.append(rhs_tex)
        eq = footer_top.place(P.MathTex(*tokens, font_size=34, color=TEXT_HI, key=key), align=P.ORIGIN)
        for i, m in enumerate(NODES):
            base = 1 + i * 4
            if i > 0:
                eq[base - 1].set_color(TEXT_MID)
            active = m in BRIDGES
            eq[base].set_color(AMBER if active else AMBER_DIM)
            eq[base + 1].set_color(MINT if active else TEXT_DIM)
            eq[base + 2].set_color(CYAN if active else CYAN_DIM)
        eq[-1].set_color(ans_color)
        return eq

    eq_dot_pre = build_dot_equation(r"= \, ?", TEXT_MID, "eq_dot_pre")
    eq_dot_full = build_dot_equation(r"= 2", GOLD, "eq_dot_full")

    # Intermediate-node annotations ("via 1", "via 2", "via 3", "via 4") aligned under each product
    via_y = footer_area.y0 + 0.24
    via_labels = {}
    via_term_groups = {}
    for i, m in enumerate(NODES):
        base = 1 + i * 4
        dot_x = eq_dot_pre[base + 1].get_center()[0]
        active = m in BRIDGES
        lbl = P.Text(
            f"via {m}",
            font_size=16,
            weight=P.BOLD if active else P.NORMAL,
            color=MINT if active else TEXT_DIM,
            key=f"via.{m}",
        ).move_to((dot_x, via_y, 0.0))
        via_labels[m] = lbl
        via_term_groups[m] = P.VGroup(eq_dot_pre[base], eq_dot_pre[base + 1], eq_dot_pre[base + 2])

    eq_sq_all = footer_inner.place(
        P.MathTex(r"(A^2)_{ij}", r"=", r"\text{number of } 2\text{-step walks from } i \text{ to } j",
                  font_size=35, color=TEXT_HI, key="eq_sq_all"),
        align=P.ORIGIN,
    )
    eq_sq_all[0].set_color(MINT)

    eq_deg = footer_inner.place(
        P.MathTex(r"(A^2)_{ii} = \deg(i)", r"\qquad\text{diagonal: } (2,\; 3,\; 2,\; 3)",
                  font_size=35, color=TEXT_HI, key="eq_deg"),
        align=P.ORIGIN,
    )
    eq_deg[0].set_color(CORAL)
    eq_deg[1].set_color(TEXT_MID)

    eq_pow = footer_inner.place(
        P.MathTex(r"(A^k)_{ij}", r"=", r"\text{number of } k\text{-step walks from } i \text{ to } j",
                  font_size=36, color=TEXT_HI, key="eq_pow"),
        align=P.ORIGIN,
    )
    eq_pow[0].set_color(VIOLET)

    # ----------------------------------------------------------------------- animated overlays for graph walks

    def make_hop_overlay(u: int, v: int, color: str, key: str, width: float = 6.0) -> tuple[P.Line, P.Dot, P.ValueTracker]:
        p0, p1 = trimmed_endpoints(pts[u], pts[v], node_r)
        t = P.ValueTracker(0.0)
        seg = P.Line(p0, p1, color=color, stroke_width=width, glow=P.Glow(strength=0.9, size=0.16), z_index=2, key=f"{key}.seg")
        comet = P.Dot(
            P.interpolate(p0, p1, t.value),
            radius=0.09,
            color=color,
            glow=P.Glow(strength=1.5, size=0.22),
            z_index=5,
            key=f"{key}.comet",
        )
        return seg, comet, t

    out_lines, in_lines = {}, {}
    for m in BRIDGES:
        p0, p1 = trimmed_endpoints(pts[SRC], pts[m], node_r)
        out_lines[m] = P.Line(p0, p1, color=AMBER, stroke_width=6.0, glow=P.Glow(strength=0.8, size=0.14), z_index=1, key=f"out.{m}")
        q0, q1 = trimmed_endpoints(pts[m], pts[DST], node_r)
        in_lines[m] = P.Line(q0, q1, color=CYAN, stroke_width=6.0, glow=P.Glow(strength=0.8, size=0.14), z_index=1, key=f"in.{m}")

    walks_2 = {
        m: (make_hop_overlay(SRC, m, MINT, f"w2.{m}.a"), make_hop_overlay(m, DST, MINT, f"w2.{m}.b"))
        for m in BRIDGES
    }

    rt_tracker = P.ValueTracker(0.0)
    rt_dots, rt_lines = [], []
    for nb in (1, 3, 4):
        p0, p1 = trimmed_endpoints(pts[2], pts[nb], node_r)
        rt_lines.append(P.Line(p0, p1, color=CORAL, stroke_width=5.5, glow=P.Glow(strength=0.85, size=0.14), z_index=1, key=f"rt.l.{nb}"))
        rt_dots.append(P.Dot(
            P.interpolate(p0, p1, rt_tracker.value),
            radius=0.095,
            color=CORAL,
            glow=P.Glow(strength=1.4, size=0.20),
            z_index=5,
            key=f"rt.d.{nb}",
        ))

    walk_3 = [
        make_hop_overlay(a, b, VIOLET, f"w3.{i}", width=6.5)
        for i, (a, b) in enumerate(zip(THREE_STEP_WALK, THREE_STEP_WALK[1:]))
    ]

    # ======================================================================= TIMELINE

    scene.add(backdrop, main_title, subtitle_line, graph_card, algebra_card, footer_card, graph_caption)

    # --- PART 1: Graph -> Adjacency Matrix A ---
    v1 = scene.narrate(
        "intro",
        "A network of nodes and edges can be written as a matrix. "
        "Put a one whenever two nodes share an edge, and zero otherwise. "
        "Every edge appears twice, making A symmetric.",
        **VOICE,
    )

    zero_entries_big = [A_big["matrix"].mob_matrix[r][c] for r in range(N) for c in range(N) if A_DATA[r, c] == 0]
    edge_entry_pairs_big = [
        (edge_key(u, v), A_big["matrix"].mob_matrix[u - 1][v - 1], A_big["matrix"].mob_matrix[v - 1][u - 1])
        for u, v in EDGES
    ]
    edge_flashes = {
        edge_key(u, v): P.Line(
            *trimmed_endpoints(pts[u], pts[v], node_r),
            color=GOLD, stroke_width=6.0, glow=P.Glow(strength=0.9, size=0.15), z_index=2, key=f"eflash.{u}.{v}",
        )
        for u, v in EDGES
    }
    A_big_shell = P.VGroup(A_big["matrix"].get_brackets(), A_big["title"], *A_big["row_hdrs"], *A_big["col_hdrs"])

    populate_steps = []
    for k, (ek, e_uv, e_vu) in enumerate(edge_entry_pairs_big):
        fl = edge_flashes[ek]
        t_step = v1.cue("one") + k * 0.22
        populate_steps.append(P.Parallel(
            P.Sequential(P.FadeIn(fl, run_time=0.18), P.FadeOut(fl, run_time=0.22)),
            P.FadeIn(e_uv, e_vu, run_time=0.26),
        ).at(t_step))

    scene.play(
        v1,
        P.FadeIn(badge_1, run_time=0.4),
        P.LaggedStart(
            *(P.GrowFromCenter(P.VGroup(node_circles[u], node_labels[u]), run_time=0.45) for u in NODES),
            lag_ratio=0.12,
        ).at(v1.cue("network")),
        P.LaggedStart(
            *(P.Create(base_edges[edge_key(u, v)], run_time=0.45) for u, v in EDGES),
            lag_ratio=0.10,
        ).at(v1.cue("edges")),
        P.FadeIn(A_big_shell, run_time=0.55).at(v1.cue("matrix")),
        *populate_steps,
        P.FadeIn(*zero_entries_big, run_time=0.5).at(v1.cue("zero")),
        P.FadeIn(eq_def, run_time=0.55).at(v1.cue("zero") + 0.3),
        P.Parallel(
            P.LaggedStart(*(P.FadeIn(b, run_time=0.25) for b in sym_diag_boxes), lag_ratio=0.08),
            P.FadeIn(sym_box_12, sym_box_21, run_time=0.4),
            P.Indicate(A_big["matrix"].mob_matrix[0][1], color=GOLD, scale_factor=1.25),
            P.Indicate(A_big["matrix"].mob_matrix[1][0], color=GOLD, scale_factor=1.25),
        ).at(v1.cue("twice")),
    )
    scene.wait(0.35)

    # --- PART 2: Asking About Two-Step Walks (1 -> 3) ---
    v2 = scene.narrate(
        "question",
        "Now ask a deeper question. "
        "Nodes one and three have no direct edge, so entry one-three is zero. "
        "Yet how many two-step walks lead from one to three?",
        **VOICE,
    )

    scene.play(
        v2,
        P.FadeOut(badge_1, *sym_diag_boxes, sym_box_12, sym_box_21, run_time=0.35),
        P.FadeIn(badge_2, run_time=0.4),
        P.Parallel(
            node_circles[SRC].animate(run_time=0.5).set_stroke(color=AMBER, width=3.8),
            node_circles[DST].animate(run_time=0.5).set_stroke(color=CYAN, width=3.8),
            P.FadeIn(node_halos[SRC], node_halos[DST], run_time=0.5),
            A_big["row_hdrs"][SRC - 1].animate(run_time=0.45).set_color(AMBER),
            A_big["col_hdrs"][DST - 1].animate(run_time=0.45).set_color(CYAN),
        ).at(v2.cue("one and three")),
        P.Parallel(
            P.FadeIn(zero_box_13, run_time=0.4),
            P.Indicate(A_big["matrix"].mob_matrix[SRC - 1][DST - 1], color=CORAL, scale_factor=1.3),
            P.FadeOut(eq_def, run_time=0.3),
            P.FadeIn(eq_zero, run_time=0.45),
        ).at(v2.cue("zero")),
        P.Sequential(
            P.Parallel(
                P.FadeIn(big_row1_pill, run_time=0.45),
                *(P.Create(out_lines[m], run_time=0.55) for m in BRIDGES),
            ),
            P.Parallel(
                P.FadeIn(big_col3_pill, run_time=0.45),
                *(P.Create(in_lines[m], run_time=0.55) for m in BRIDGES),
            ),
        ).at(v2.cue("two-step")),
    )
    scene.wait(0.35)

    # --- PART 3: A · A = A^2 IS Path Counting ---
    v3 = scene.narrate(
        "multiply",
        "Multiply A by itself. "
        "Row one lists every neighbor of node one; column three lists every neighbor of node three. "
        "Each matching one-times-one marks a shared bridge: through node two, and through node four, two walks in all.",
        **VOICE,
    )

    A_left["row_hdrs"][SRC - 1].set_color(AMBER)
    A_right["col_hdrs"][DST - 1].set_color(CYAN)
    A_sq["row_hdrs"][SRC - 1].set_color(AMBER)
    A_sq["col_hdrs"][DST - 1].set_color(CYAN)
    A_sq["matrix"].mob_matrix[SRC - 1][DST - 1].set_color(GOLD)

    A_sq_shell = P.VGroup(A_sq["matrix"].get_brackets(), A_sq["title"], *A_sq["row_hdrs"], *A_sq["col_hdrs"])
    A_sq_entry_13 = A_sq["matrix"].mob_matrix[SRC - 1][DST - 1]
    A_sq_other_entries = [
        A_sq["matrix"].mob_matrix[r][c]
        for r in range(N) for c in range(N)
        if not (r == SRC - 1 and c == DST - 1)
    ]

    def animate_bridge_walk(m: int):
        (seg_a, comet_a, ta), (seg_b, comet_b, tb) = walks_2[m]
        box_l, box_r = match_boxes[m]
        return P.Sequential(
            P.Parallel(
                P.FadeIn(box_l, box_r, run_time=0.25),
                P.Indicate(via_term_groups[m], color=MINT, scale_factor=1.22, run_time=0.5),
                P.Indicate(via_labels[m], color=GOLD, scale_factor=1.25, run_time=0.5),
                P.FadeIn(comet_a, run_time=0.08),
                P.Create(seg_a, run_time=0.52, rate_func=P.smooth),
                ta.animate(run_time=0.52, rate_func=P.smooth).set_value(1.0),
            ),
            P.Parallel(
                P.FadeOut(comet_a, run_time=0.08),
                P.FadeIn(node_halos[m], run_time=0.2),
                node_circles[m].animate(run_time=0.25).set_stroke(color=MINT, width=3.8),
                P.FadeIn(comet_b, run_time=0.08),
                P.Create(seg_b, run_time=0.52, rate_func=P.smooth),
                tb.animate(run_time=0.52, rate_func=P.smooth).set_value(1.0),
            ),
            P.FadeOut(comet_b, run_time=0.14),
        )

    scene.play(
        v3,
        P.FadeOut(badge_2, zero_box_13, big_row1_pill, big_col3_pill, eq_zero, run_time=0.35),
        P.FadeIn(badge_3, run_time=0.4),
        P.Parallel(
            P.FadeTransform(A_big["group"], A_left["group"], run_time=0.75),
            P.FadeIn(times_sym, A_right["group"], eq_sym, A_sq_shell, sq_sub_note, eq_mul_intro, run_time=0.75),
        ).at(v3.cue("Multiply")),
        P.Parallel(
            P.FadeIn(left_row1_pill, run_time=0.4),
            *(P.Indicate(out_lines[m], color=AMBER, scale_factor=1.04, run_time=0.6) for m in BRIDGES),
        ).at(v3.cue("Row one")),
        P.Parallel(
            P.FadeIn(right_col3_pill, run_time=0.4),
            *(P.Indicate(in_lines[m], color=CYAN, scale_factor=1.04, run_time=0.6) for m in BRIDGES),
        ).at(v3.cue("column three")),
        P.Parallel(
            P.FadeOut(eq_mul_intro, *out_lines.values(), *in_lines.values(), run_time=0.35),
            P.FadeIn(eq_dot_pre, *via_labels.values(), run_time=0.55),
        ).at(v3.cue("matching")),
        animate_bridge_walk(2).at(v3.cue("node two")),
        animate_bridge_walk(4).at(v3.cue("node four")),
        P.Parallel(
            P.TransformMatchingTex(eq_dot_pre, eq_dot_full, run_time=0.45),
            P.Sequential(
                P.FadeIn(sq_cell_13, A_sq_entry_13, run_time=0.32),
                P.Indicate(A_sq_entry_13, color=GOLD, scale_factor=1.35, run_time=0.55),
            ),
        ).at(v3.cue("two walks")),
    )
    scene.wait(0.45)

    # --- PART 4: Fill A^2 & Diagonal = Degrees ---
    v4 = scene.narrate(
        "diagonal",
        "Fill the rest of A squared, and every entry counts two-step walks. "
        "Look along the diagonal: stepping out and right back counts each node's degree.",
        **VOICE,
    )

    walk2_segs = [seg for m in BRIDGES for seg, _, _ in walks_2[m]]
    match_box_list = [b for pair in match_boxes.values() for b in pair]

    scene.play(
        v4,
        P.FadeOut(
            badge_3, left_row1_pill, right_col3_pill, sq_cell_13, *match_box_list,
            *walk2_segs, node_halos[SRC], node_halos[DST], node_halos[2], node_halos[4],
            sq_sub_note, eq_dot_pre, *via_labels.values(),
            run_time=0.45,
        ),
        P.FadeIn(badge_4, run_time=0.4),
        *(node_circles[u].animate(run_time=0.45).set_stroke(color=NODE_RIM, width=2.8) for u in NODES),
        A_left["row_hdrs"][SRC - 1].animate(run_time=0.4).set_color(TEXT_DIM),
        A_right["col_hdrs"][DST - 1].animate(run_time=0.4).set_color(TEXT_DIM),
        A_sq["row_hdrs"][SRC - 1].animate(run_time=0.4).set_color(TEXT_DIM),
        A_sq["col_hdrs"][DST - 1].animate(run_time=0.4).set_color(TEXT_DIM),
        A_sq_entry_13.animate(run_time=0.4).set_color(TEXT_HI),
        P.Parallel(
            P.LaggedStart(*(P.FadeIn(e, run_time=0.35) for e in A_sq_other_entries), lag_ratio=0.05),
            P.FadeIn(eq_sq_all, run_time=0.45),
        ).at(v4.cue("rest")),
        P.Parallel(
            P.FadeOut(eq_sq_all, run_time=0.3),
            P.LaggedStart(*(P.FadeIn(b, run_time=0.3) for b in diag_boxes), lag_ratio=0.10),
            *(A_sq["matrix"].mob_matrix[i][i].animate(run_time=0.4).set_color(CORAL) for i in range(N)),
            P.FadeIn(eq_deg, diag_sub_note, run_time=0.5),
        ).at(v4.cue("diagonal")),
        P.Sequential(
            P.Parallel(
                node_circles[2].animate(run_time=0.25).set_stroke(color=CORAL, width=4.0),
                P.FadeIn(*rt_lines, *rt_dots, run_time=0.2),
                rt_tracker.animate(run_time=0.65, rate_func=P.smooth).set_value(1.0),
            ),
            rt_tracker.animate(run_time=0.65, rate_func=P.smooth).set_value(0.0),
            P.Parallel(
                P.FadeOut(*rt_dots, *rt_lines, run_time=0.25),
                P.LaggedStart(*(P.FadeIn(deg_badges[u], run_time=0.35) for u in NODES), lag_ratio=0.08),
            ),
        ).at(v4.cue("stepping out")),
    )
    scene.wait(0.45)

    # --- PART 5: General Law A^k (demonstrated concretely with A^2 · A = A^3) ---
    v5 = scene.narrate(
        "finale",
        "And this doesn't stop at two. "
        "Raise A to the k-th power, and linear algebra counts every k-step walk at once.",
        **VOICE,
    )

    w3_steps = []
    for idx, (seg, comet, trk) in enumerate(walk_3):
        v_hop = THREE_STEP_WALK[idx + 1]
        w3_steps.append(P.Sequential(
            P.Parallel(
                P.FadeIn(comet, run_time=0.08),
                P.Create(seg, run_time=0.55, rate_func=P.smooth),
                trk.animate(run_time=0.55, rate_func=P.smooth).set_value(1.0),
                node_circles[v_hop].animate(run_time=0.45).set_stroke(color=VIOLET, width=3.6),
            ),
            P.FadeOut(comet, run_time=0.10),
        ))

    scene.play(
        v5,
        P.Parallel(
            P.FadeOut(badge_4, *diag_boxes, *deg_badges.values(), diag_sub_note, eq_deg, run_time=0.4),
            P.FadeIn(badge_5, run_time=0.4),
            *(node_circles[u].animate(run_time=0.4).set_stroke(color=NODE_RIM, width=2.8) for u in NODES),
            P.FadeTransform(A_left["group"], A2_left["group"], run_time=0.65),
            P.FadeTransform(A_sq["group"], A3_res["group"], run_time=0.65),
            P.Sequential(
                P.FadeIn(eq_pow, pow_sub_note, run_time=0.45),
                P.Indicate(eq_pow[0], color=VIOLET, scale_factor=1.18, run_time=0.55),
            ),
        ).at(v5.cue("Raise A")),
        P.Sequential(
            node_circles[THREE_STEP_WALK[0]].animate(run_time=0.2).set_stroke(color=VIOLET, width=3.8),
            *w3_steps,
            P.Parallel(
                P.FadeIn(a3_cell_13, run_time=0.35),
                P.Indicate(A3_res["matrix"].mob_matrix[SRC - 1][DST - 1], color=VIOLET, scale_factor=1.4, run_time=0.55),
            ),
        ).at(v5.cue("k-step")),
    )
    scene.wait(1.2)
    return scene


if __name__ == "__main__":
    P.run(build())
