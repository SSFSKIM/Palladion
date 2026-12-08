"""Golden: Manim CE 0.20.1's placement, reads, path building and style on composed shapes
(C3 V3's acceptance: the `place` and `read` families within 1e-9, the bowed cubic of
AD4 among the shapes; with them the `path`, `style`, `group` and `copy` families).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/placement.py

Each case is a small program both sides interpret with `tests/parity/programs.py`
(whose docstring defines the steps): `results` holds the value of every `get` step in
order, and `points` each named path's control points at the end. A recorded result is
an array of numbers (a point, an array of points, a number), `{"rgb": ...}` (a
colour's encoded RGB), `{"list": [...]}` (a list of results), `{"none": true}`, a dict
of results, a string or a boolean.
"""

from __future__ import annotations

import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from _golden import f64, write  # noqa: E402
from programs import run as run_program  # noqa: E402

PI = math.pi
UP, DOWN, LEFT, RIGHT, OUT = [0, 1, 0], [0, -1, 0], [-1, 0, 0], [1, 0, 0], [0, 0, 1]
UL, UR, DL, DR, ORIGIN = [-1, 1, 0], [1, 1, 0], [-1, -1, 0], [1, -1, 0], [0, 0, 0]

# Shapes, from points composed here.
PENTA = [[0.0, 0.0, 0.0], [1.5, -0.2, 0.0], [2.1, 1.0, 0.0], [0.9, 1.9, 0.0], [-0.4, 1.1, 0.0], [0.0, 0.0, 0.0]]
BOWED = [[0.0, 0.0, 0.0], [0.4, 2.2, 0.0], [1.7, -1.6, 0.0], [2.0, 0.3, 0.0]]  # handles outside the anchors
WAVE = [[-2.0, 0.0, 0.0], [-1.0, 0.8, 0.0], [0.0, -0.3, 0.0], [1.2, 0.6, 0.0], [2.2, -0.5, 0.0]]
RING = [[math.cos(t) * 1.3 + 0.2, math.sin(t) * 0.8 - 0.1, 0.0] for t in np.linspace(0, 2 * PI, 9)]
RING[-1] = RING[0]


def penta(n="p"):
    return [["new", n, "VMobject"], ["do", n, "set_points_as_corners", [PENTA]]]


def bowed(n="b"):
    return [["new", n, "VMobject"], ["do", n, "start_new_path", [BOWED[0]]],
            ["do", n, "add_cubic_bezier_curve_to", BOWED[1:]]]


def wave(n="w"):
    return [["new", n, "VMobject"], ["do", n, "set_points_smoothly", [WAVE]]]


def ring(n="r"):
    return [["new", n, "VMobject"], ["do", n, "set_points_smoothly", [RING]]]


READS = [
    ["get_center"], ["width"], ["height"], ["depth"], ["get_left"], ["get_right"], ["get_top"], ["get_bottom"],
    ["get_corner", [UR]], ["get_corner", [DL]], ["get_critical_point", [[1, 0, 0]]], ["get_edge_center", [DOWN]],
    ["get_x"], ["get_y"], ["get_z"], ["get_x", [LEFT]], ["get_y", [UP]], ["get_zenith"], ["get_nadir"],
    ["length_over_dim", [0]], ["get_center_of_mass"], ["get_boundary_point", [UR]], ["get_all_points"],
    ["get_points_defining_boundary"], ["get_num_points"], ["has_points"], ["get_width"], ["get_height"],
    ["get_depth"], ["get_coord", [1, UP]], ["get_extremum_along_dim", [], {"dim": 0, "key": -1}],
    ["has_no_points"], ["get_boundary_point", [DL]],
]
PATH_READS = READS + [
    ["get_start"], ["get_end"], ["get_midpoint"], ["point_from_proportion", [0.3]], ["point_from_proportion", [1.0]],
    ["get_arc_length"], ["get_anchors"], ["get_start_anchors"], ["get_end_anchors"], ["get_num_curves"],
    ["get_cubic_bezier_tuples"], ["get_subpaths"], ["is_closed"], ["get_direction"], ["get_last_point"],
    ["has_new_path_started"], ["get_anchors_and_handles"], ["get_start_and_end"], ["get_nth_curve_points", [0]],
    ["get_points_defining_boundary"],
]


def reads(name, which=READS):
    return [["get", name, *r] for r in which]


CASES = [
    ("reads of a polygon", penta() + reads("p", PATH_READS)),
    ("reads of the bowed cubic", bowed() + reads("b", PATH_READS)),
    ("reads of a smooth open path", wave() + reads("w", PATH_READS)),
    ("reads of a smooth closed path", ring() + reads("r", PATH_READS)),
    ("a VGroup reduces anchors, a Group every point", penta() + bowed() + [
        ["new", "vg", "VGroup", "$p", "$b"], ["new", "g", "Group", "$p", "$b"]] + reads("vg") + reads("g")),
    ("the bowed cubic alone, in a VGroup and in a Group", bowed() + [
        ["new", "vg", "VGroup", "$b"], ["new", "g", "Group", "$b"]] + reads("b") + reads("vg") + reads("g")),
    ("nested groups", penta() + bowed() + wave() + [
        ["new", "inner", "VGroup", "$b", "$w"], ["new", "outer", "VGroup", "$p", "$inner"],
        ["new", "mixed", "Group", "$inner", "$p"]] + reads("outer") + reads("mixed")),
    ("move_to and shift", penta() + bowed() + [
        ["do", "p", "move_to", [[1.5, -2.0, 0.0]]], ["do", "b", "move_to", ["$p"], {"aligned_edge": UL}],
        ["do", "b", "shift", [[0.3, 0.0, 0.0], [0.0, -0.7, 0.25]]], ["do", "p", "move_to", ["$b"]],
        ["do", "b", "move_to", [[4.0, 4.0, 4.0]], {"coor_mask": [1, 0, 1]}], ["do", "p", "center"]]
        + reads("p") + reads("b")),
    ("next_to", penta() + bowed() + wave() + [
        ["do", "b", "next_to", ["$p"]], ["get", "b", "get_left"],
        ["do", "b", "next_to", ["$p", UP], {"buff": 0.1}], ["get", "b", "get_bottom"],
        ["do", "b", "next_to", ["$p", DOWN], {"aligned_edge": LEFT}], ["get", "b", "get_corner", [UL]],
        ["do", "b", "next_to", ["$p", UR], {"buff": 0.4}], ["get", "b", "get_center"],
        ["do", "w", "next_to", [[1.0, 1.0, 0.0], LEFT], {"buff": 0}], ["get", "w", "get_right"],
        ["do", "w", "next_to", ["$b", DOWN], {"coor_mask": [0, 1, 0]}], ["get", "w", "get_center"],
        ["new", "vg", "VGroup", "$p", "$b"],
        ["do", "vg", "next_to", [[0.0, -3.0, 0.0], UP], {"index_of_submobject_to_align": 1}],
        ["get", "b", "get_bottom"], ["do", "w", "next_to", ["$vg", LEFT], {"submobject_to_align": "$w"}],
        ["get", "w", "get_center"]]),
    ("align_to, edges and corners", penta() + bowed() + [
        ["do", "b", "align_to", ["$p", UP]], ["get", "b", "get_top"],
        ["do", "b", "align_to", ["$p", DL]], ["get", "b", "get_corner", [DL]],
        ["do", "b", "align_to", [[0.0, -3.0, 0.0], DOWN]], ["get", "b", "get_bottom"],
        ["do", "p", "to_edge", [UP]], ["get", "p", "get_top"], ["do", "p", "to_edge", [LEFT], {"buff": 0.1}],
        ["get", "p", "get_left"], ["do", "b", "to_corner", [UR]], ["get", "b", "get_corner", [UR]],
        ["do", "b", "to_corner", [], {"buff": 0.2}], ["get", "b", "get_corner", [DL]],
        ["do", "p", "align_on_border", [DR], {"buff": 0.3}], ["get", "p", "get_center"]]),
    ("set coordinates and match", penta() + bowed() + [
        ["do", "p", "set_x", [1.2]], ["do", "p", "set_y", [-0.4], {"direction": UP}], ["do", "p", "set_z", [0.5]],
        ["do", "b", "match_x", ["$p"]], ["do", "b", "match_y", ["$p"], {"direction": DOWN}],
        ["do", "b", "match_width", ["$p"]], ["get", "b", "width"], ["do", "b", "match_height", ["$p"]],
        ["get", "b", "height"], ["do", "b", "set_coord", [0.7, 2], {"direction": OUT}], ["do", "p", "match_z", ["$b"]],
        ["do", "p", "match_coord", ["$b", 0, LEFT]], ["do", "b", "match_depth", ["$p"]],
        ["do", "p", "stretch_about_point", [1.3, 1, [0.5, 0.5, 0.0]]]] + reads("p") + reads("b")),
    ("scale", penta() + bowed() + [
        ["do", "p", "scale", [1.7]], ["get", "p", "get_center"], ["do", "p", "scale", [0.6], {"about_edge": UL}],
        ["get", "p", "get_corner", [UL]], ["do", "b", "scale", [-1.3], {"about_point": [1.0, 2.0, 0.0]}],
        ["do", "b", "scale", [2.0], {"scale_stroke": True}], ["get", "b", "get_stroke_width"]]
        + reads("p") + reads("b")),
    ("fit to sizes", penta() + bowed() + [
        ["do", "p", "scale_to_fit_width", [3.0]], ["get", "p", "width"], ["do", "b", "scale_to_fit_height", [1.0]],
        ["get", "b", "height"], ["do", "p", "stretch_to_fit_height", [0.5]], ["get", "p", "height"],
        ["do", "b", "stretch_to_fit_width", [4.5], {"about_edge": RIGHT}], ["do", "p", "set_width", [2.5]],
        ["do", "b", "set_height", [2.0]], ["do", "p", "scale_to_fit_depth", [2.0]]] + reads("p") + reads("b")),
    ("stretch, rotate and flip", penta() + bowed() + [
        ["do", "p", "stretch", [1.5, 0], {"about_edge": LEFT}], ["do", "p", "rotate", [PI / 5]],
        ["do", "p", "rotate", [-0.4], {"about_edge": DL}], ["do", "b", "rotate", [2.0], {"about_point": [-1, 0.5, 0]}],
        ["do", "b", "flip", []], ["do", "p", "flip", [RIGHT]], ["do", "b", "rotate_about_origin", [0.3]],
        ["do", "b", "stretch", [0.7, 1]]] + reads("p") + reads("b")),
    ("turns about tilted axes leave the plane", penta() + bowed() + [
        ["do", "p", "rotate", [0.7], {"axis": [1.0, 1.0, 0.5]}], ["do", "b", "rotate", [PI / 3], {"axis": RIGHT}],
        ["do", "p", "set_depth", [0.8]], ["do", "b", "stretch_to_fit_depth", [1.2]],
        ["do", "p", "apply_matrix", [[[1.0, 0.4], [0.0, 1.0]]]],
        ["do", "b", "apply_matrix", [[[0.8, -0.3, 0.1], [0.2, 1.1, 0.0], [0.0, 0.5, 1.0]]], {"about_edge": UR}]]
        + reads("p") + reads("b")),
    ("replace, surround and put_start_and_end_on", penta() + bowed() + wave() + [
        ["do", "b", "replace", ["$p"]], ["do", "w", "surround", ["$p"]], ["get", "w", "width"],
        ["do", "p", "replace", ["$w"], {"stretch": True}], ["do", "w", "replace", ["$b", 1]],
        ["do", "b", "put_start_and_end_on", [[-1.0, -1.0, 0.0], [2.0, 1.5, 0.0]]],
        ["get", "b", "get_start"], ["get", "b", "get_end"],
        ["do", "w", "put_start_and_end_on", [[0.0, 0.0, 0.0], [0.0, 0.0, 2.0]]]]
        + reads("p") + reads("b") + reads("w")),
    ("a VGroup does what a VMobject does to its family", penta() + bowed() + wave() + [
        ["do", "b", "set_stroke", [], {"width": 7}], ["new", "vg", "VGroup", "$p", "$b"], ["new", "outer", "VGroup", "$vg", "$w"],
        ["do", "vg", "scale", [2.0], {"scale_stroke": True}], ["get", "p", "get_stroke_width"],
        ["get", "b", "get_stroke_width"], ["get", "vg", "get_stroke_width"],
        ["do", "outer", "scale", [-0.5], {"scale_stroke": True, "about_edge": UR}], ["get", "w", "get_stroke_width"],
        ["do", "vg", "make_smooth", []], ["do", "outer", "rotate", [0.4]], ["get", "w", "get_sheen_direction"],
        ["do", "outer", "scale_handle_to_anchor_distances", [0.5]], ["do", "vg", "make_jagged", []],
        ["do", "outer", "apply_function", [{"function": "bend"}]], ["do", "p", "apply_complex_function", [{"complex": "square"}]],
        ["do", "w", "apply_function", [{"function": "bend"}], {"about_point": [1.0, 1.0, 0.0]}]]
        + reads("outer") + reads("p", PATH_READS)),
    ("arrange", penta() + bowed() + wave() + ring() + [
        ["new", "row", "VGroup", "$p", "$b", "$w"], ["do", "row", "arrange", []], ["get", "row", "get_center"],
        ["do", "row", "arrange", [DOWN], {"aligned_edge": LEFT, "buff": 0.4}],
        ["new", "g", "Group", "$row", "$r"], ["do", "g", "arrange", [UR], {"center": False}],
        ["do", "row", "arrange_submobjects", [LEFT]]] + reads("row") + reads("g")),
    ("arrange_in_grid", penta() + bowed() + wave() + ring() + penta("p2") + [
        ["new", "grid", "VGroup", "$p", "$b", "$w", "$r", "$p2"], ["do", "grid", "arrange_in_grid", []],
        ["get", "grid", "get_center"],
        ["do", "grid", "arrange_in_grid", [], {"rows": 2, "buff": [0.5, 0.2], "cell_alignment": UL}],
        ["do", "grid", "arrange_in_grid", [], {"cols": 2, "col_alignments": "lr", "row_heights": [1.0, None, 2.5],
                                               "flow_order": "dr"}],
        ["do", "grid", "arrange_in_grid", [3, 2], {"row_alignments": "ucd", "col_widths": [3.0, None]}]]
        + reads("grid")),
    ("space out and sort", penta() + bowed() + wave() + [
        ["new", "row", "VGroup", "$w", "$p", "$b"], ["do", "row", "arrange", [], {"buff": 0.3}],
        ["do", "row", "space_out_submobjects", [1.4]], ["do", "row", "sort", []],
        ["do", "row", "invert", []]] + reads("row")),
    ("paths: corners, lines and curves", [
        ["new", "a", "VMobject"], ["do", "a", "start_new_path", [[0.0, 0.0, 0.0]]],
        ["do", "a", "add_line_to", [[1.0, 0.5, 0.0]]],
        ["do", "a", "add_quadratic_bezier_curve_to", [[1.5, 1.5, 0.0], [2.5, 0.5, 0.0]]],
        ["do", "a", "add_smooth_curve_to", [[3.5, -0.5, 0.0]]],
        ["do", "a", "add_smooth_curve_to", [[4.0, 0.2, 0.0], [4.5, 1.0, 0.0]]],
        ["do", "a", "add_points_as_corners", [[[5.0, 1.0, 0.0], [5.0, 0.0, 0.0]]]],
        ["do", "a", "start_new_path", [[0.0, -1.0, 0.0]]], ["do", "a", "add_line_to", [[1.0, -2.0, 0.0]]],
        ["do", "a", "add_line_to", [[-0.5, -1.8, 0.0]]], ["do", "a", "close_path", []],
        ["new", "c", "VMobject"], ["do", "c", "start_new_path", [[2.0, 2.0, 0.0]]],
        ["do", "c", "add_cubic_bezier_curve_to", [[3.0, 3.0, 0.0], [4.0, 1.0, 0.0], [5.0, 2.0, 0.0]]],
        ["do", "c", "start_new_path", [[2.0, 3.0, 0.0]]]] + reads("a", PATH_READS) + [
        ["get", "c", "get_num_points"], ["get", "c", "has_new_path_started"], ["get", "c", "get_subpaths"]]),
    ("paths: smoothing, reversing and subdividing", penta() + ring() + wave() + [
        ["do", "p", "make_smooth", []], ["get", "p", "get_anchors_and_handles"], ["do", "p", "make_jagged", []],
        ["do", "r", "insert_n_curves", [5]], ["get", "r", "get_num_curves"], ["do", "w", "reverse_direction", []],
        ["do", "w", "reverse_points", []], ["do", "p", "insert_n_curves", [2]],
        ["do", "p", "scale_handle_to_anchor_distances", [0.5]], ["do", "r", "force_direction", ["CW"]],
        ["get", "r", "get_direction"], ["do", "w", "repeat", [2]], ["get", "w", "get_num_points"]]
        + reads("p", PATH_READS) + reads("r", PATH_READS)),
    ("paths: subcurves and appending", ring() + wave() + bowed() + [
        ["let", "s1", "r", "get_subcurve", [0.2, 0.7]], ["let", "s2", "r", "get_subcurve", [0.8, 0.3]],
        ["let", "s3", "w", "get_subcurve", [0.0, 0.45]], ["do", "s3", "append_vectorized_mobject", ["$b"]],
        ["get", "r", "proportion_from_point", [RING[3]]], ["get", "w", "proportion_from_point", [WAVE[2]]]]
        + reads("s1", PATH_READS) + reads("s2", PATH_READS) + reads("s3", PATH_READS)),
    ("copies are independent", penta() + bowed() + [
        ["new", "vg", "VGroup", "$p", "$b"], ["let", "vg2", "vg", "copy", []],
        ["do", "vg2", "shift", [[3.0, 1.0, 0.0]]],
        ["do", "vg2", "scale", [0.5]], ["let", "b2", "b", "copy", []], ["do", "b2", "rotate", [1.0]]]
        + reads("vg") + reads("vg2") + reads("b2")),
    ("family", penta() + bowed() + wave() + ring() + [
        ["new", "vg", "VGroup", "$p", "$b"], ["do", "vg", "add", ["$w"]], ["do", "vg", "add_to_back", ["$r", "$w"]],
        ["get", "vg", "get_center"], ["do", "vg", "remove", ["$p"]], ["get", "vg", "get_center"],
        ["do", "vg", "insert", [1, "$p"]], ["get", "vg", "get_center"], ["do", "p", "add", ["$b"]],
        ["get", "p", "get_center"], ["get", "p", "width"], ["do", "vg", "shift", [[1.0, 0.0, 0.0]]]]
        + reads("vg") + reads("p")),
    ("a member reads where its groups put it", penta() + bowed() + [
        ["new", "vg", "VGroup", "$p", "$b"], ["new", "outer", "VGroup", "$vg"],
        ["do", "vg", "shift", [[1.0, -0.5, 0.0]]], ["do", "vg", "rotate", [0.6]], ["do", "outer", "scale", [1.7]],
        ["do", "b", "next_to", ["$p", RIGHT]], ["do", "p", "shift", [[0.0, 0.25, 0.0]]]]
        + reads("p") + reads("b") + reads("vg")),
    ("VDict: members by key", penta() + bowed() + wave() + [
        ["new", "d", "VDict", {"list": [{"list": ["a", "$p"]}, {"list": ["b", "$b"]}]}, {}],
        ["get", "d", "__len__"], ["get", "d", "__contains__", ["a"]], ["get", "d", "__contains__", ["c"]],
        ["do", "d", "__setitem__", ["c", "$w"]], ["do", "d", "shift", [[0.5, -1.0, 0.0]]],
        ["get", "d", "get_center"], ["do", "d", "remove", ["b"]], ["get", "d", "__len__"],
        ["let", "pa", "d", "__getitem__", ["a"]], ["do", "pa", "rotate", [0.3]],
        ["do", "d", "add", [{"list": [{"list": ["b", "$b"]}]}]], ["do", "d", "arrange", [RIGHT]]]
        + reads("d") + reads("pa")),
    ("Point: one point", penta() + [["new", "pt", "Point", {"point": [1.0, 2.0, 0.0]}, {}]] + reads("pt") + [
        ["do", "pt", "shift", [[0.5, 0.5, 0.0]]], ["get", "pt", "location"], ["new", "g", "Group", "$pt", "$p"],
        ["do", "g", "arrange", [RIGHT]], ["do", "g", "scale", [2.0]]] + reads("pt") + reads("g")),
    ("CurvesAsSubmobjects: a part per curve", wave() + bowed() + [
        ["do", "w", "set_stroke", [{"color": "#83C167"}, 7, 0.5]],
        ["new", "c", "CurvesAsSubmobjects", "$w"], ["get", "c", "__len__"],
        ["let", "c0", "c", "__getitem__", [0]], ["let", "c2", "c", "__getitem__", [2]], ["get", "c0", "get_style"],
        ["get", "c", "point_from_proportion", [0.0]], ["get", "c", "point_from_proportion", [0.3]],
        ["get", "c", "point_from_proportion", [1.0]],
        ["do", "c", "set_color_by_gradient", [{"color": "#FC6255"}, {"color": "#58C4DD"}]], ["get", "c2", "get_color"],
        ["new", "cb", "CurvesAsSubmobjects", "$b"], ["do", "cb", "shift", [[1.0, 1.0, 0.0]]]]
        + reads("c") + reads("cb")),
    ("style", penta() + bowed() + wave() + ring() + [
        ["get", "p", "get_color"], ["get", "p", "get_fill_color"], ["get", "p", "get_fill_opacity"],
        ["get", "p", "get_stroke_color"], ["get", "p", "get_stroke_width"], ["get", "p", "get_stroke_opacity"],
        ["do", "p", "set_color", [{"color": "#FC6255"}]], ["get", "p", "get_color"],
        ["do", "p", "set_fill", [{"color": "#58C4DD"}, 0.6]], ["get", "p", "get_color"],
        ["get", "p", "get_fill_opacity"], ["do", "b", "set_stroke", [{"color": "#83C167"}, 7, 0.5]],
        ["get", "b", "get_stroke_color"], ["get", "b", "get_stroke_width"], ["get", "b", "get_stroke_opacity"],
        ["do", "b", "set_opacity", [0.4]], ["get", "b", "get_fill_opacity"], ["get", "b", "get_stroke_opacity"],
        ["do", "b", "fade", [0.25]], ["get", "b", "get_fill_opacity"], ["get", "b", "get_stroke_opacity"],
        ["do", "p", "fade_to", [{"color": "#FFFF00"}, 0.3]], ["get", "p", "get_fill_color"],
        ["new", "vg", "VGroup", "$p", "$b", "$w", "$r"],
        ["do", "vg", "set_color_by_gradient", [{"color": "#FC6255"}, {"color": "#58C4DD"}, {"color": "#83C167"}]],
        ["get", "p", "get_color"], ["get", "b", "get_color"], ["get", "w", "get_color"], ["get", "r", "get_color"],
        ["do", "w", "match_style", ["$p"]], ["get", "w", "get_fill_color"], ["get", "w", "get_fill_opacity"],
        ["get", "w", "get_stroke_width"], ["do", "vg", "set_z_index", [3]], ["get", "r", "z_index"],
        ["do", "vg", "set_opacity", [0.8]], ["get", "r", "get_fill_opacity"], ["get", "vg", "get_color"],
        ["do", "r", "set_color_by_gradient", [{"color": "#FC6255"}, {"color": "#58C4DD"}]], ["get", "r", "get_color"],
        ["do", "vg", "set_style", [], {"fill_opacity": 0.25, "stroke_width": 2}], ["get", "w", "get_style", [True]],
        ["get", "w", "get_style"], ["do", "b", "rotate", [0.7]], ["get", "b", "get_style"],
        ["do", "r", "set_stroke", [{"color": "#000000"}], {"opacity": 0}], ["get", "r", "get_style"],
        ["do", "p", "match_style", ["$b"]], ["get", "p", "get_style"], ["get", "p", "color"], ["get", "p", "fill_color"],
        ["get", "p", "stroke_color"], ["get", "p", "fill_opacity"], ["get", "p", "stroke_opacity"],
        ["get", "p", "stroke_width"], ["get", "p", "get_fill_colors"], ["get", "p", "get_stroke_colors"],
        ["get", "p", "get_fill_opacities"], ["get", "p", "get_stroke_opacities"],
        ["do", "w", "set", [], {"stroke_width": 3.5}], ["get", "w", "get_stroke_width"],
        ["do", "vg", "set_sheen_direction", [[1.0, 0.5, 0.0]]], ["get", "r", "get_sheen_direction"],
        ["get", "w", "get_gradient_start_and_end_points"],
        ["do", "vg", "set_submobject_colors_by_gradient", [{"color": "#FFFF00"}, {"color": "#9A72AC"}]],
        ["get", "b", "get_color"], ["do", "vg", "set_background_stroke", [], {"color": {"color": "#FC6255"}, "width": 0}],
        ["get", "b", "get_style"]]),
]


def record(v):
    if v is None:
        return {"none": True}
    if isinstance(v, (bool, np.bool_)):
        return bool(v)
    if isinstance(v, str):
        return v
    if isinstance(v, manim.ManimColor):
        return {"rgb": f64(v.to_rgb())}
    if isinstance(v, dict):
        return {k: record(x) for k, x in sorted(v.items())}
    if isinstance(v, (list, tuple)) and v and isinstance(v[0], manim.ManimColor):
        return {"rgb": f64([c.to_rgb() for c in v])}
    if isinstance(v, (list, tuple)):
        return {"list": [record(x) for x in v]}
    return f64(np.asarray(v, dtype=float))


def run(steps):
    results = []
    objs = run_program(steps, manim, manim.ManimColor, lambda step, v: results.append(record(v)))
    points = {n: f64(o.points) for n, o in objs.items() if type(o) is manim.VMobject}
    return results, points


def main() -> None:
    cases = []
    for name, steps in CASES:
        results, points = run(steps)
        cases.append({"name": name, "steps": steps, "results": results, "points": points})
    print(write("placement", cases, __file__))


if __name__ == "__main__":
    main()
