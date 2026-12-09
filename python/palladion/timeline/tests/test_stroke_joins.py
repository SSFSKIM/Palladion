"""A path the vocabulary builds is stroked as Manim's: miter joins limited at 10, butt
caps (Cairo's defaults, which Manim never changes), not the core's SVG default of 4."""

from __future__ import annotations

import json
import struct
import subprocess

import numpy as np

import palladion.theme as T
from palladion import Circle, Polygon
from palladion.ir import schema_fb as fb
from palladion.mobject import VMobject
from palladion.timeline import Scene


def corner(degrees: float) -> VMobject:
    """Two strokes meeting at `degrees`, the corner at the origin."""
    a = np.radians(degrees)
    return VMobject().set_points_as_corners([T.RIGHT * 2, T.ORIGIN, 2 * np.array([np.cos(a), np.sin(a), 0.0])])


def f32(v) -> float:
    """A snapshot float: printed exactly as `f32:<big-endian hex>`."""
    return struct.unpack(">f", bytes.fromhex(v.removeprefix("f32:")))[0] if isinstance(v, str) else float(v)


def strokes(snapshot) -> list[dict]:
    found = []

    def walk(x):
        if isinstance(x, dict):
            if "miter_limit" in x:
                found.append(x)
            for v in x.values():
                walk(v)
        elif isinstance(x, list):
            for v in x:
                walk(v)

    walk(snapshot)
    return found


def test_a_path_states_manims_join_cap_and_limit() -> None:
    for p in (corner(20.0), Polygon(T.ORIGIN, T.RIGHT, T.UP), Circle(), VMobject()):
        assert (p.node.join, p.node.cap, p.node.miter_limit) == (fb.LineJoin.Miter, fb.LineCap.Butt, 10.0)


def test_a_copy_keeps_the_limit_and_a_theme_sets_it() -> None:
    import dataclasses

    assert corner(20.0).copy().node.miter_limit == 10.0
    previous = T.set_theme(dataclasses.replace(T.current_theme(), miter_limit=4.0, line_join="round"))
    try:
        p = VMobject()
    finally:
        T.set_theme(previous)
    assert (p.node.join, p.node.miter_limit) == (fb.LineJoin.Round, 4.0)


def test_a_twenty_degree_corner_reaches_the_snapshot_mitred_at_10(pld_ir) -> None:
    """A 20-degree corner's miter ratio is 1/sin(10°) ≈ 5.8: under Manim's limit of 10
    it is mitred, under SVG's 4 it would bevel; one at 10 degrees (ratio ≈ 11.5) is past
    Cairo's limit and bevels in both (the stroker's decision; the snapshot carries the
    limit it decides by)."""
    s = Scene()
    s.add(corner(20.0), corner(10.0).shift(3 * T.RIGHT))
    built = pld_ir.build(s)
    assert built.returncode == 0, built.stderr
    out = subprocess.run([pld_ir.exe, "snapshot", str(pld_ir.tmp / "scene.pldn"), "--frame", "0"],
                         capture_output=True, text=True, check=True)
    found = strokes(json.loads(out.stdout))
    assert len(found) == 2
    assert all(f32(st["miter_limit"]) == 10.0 and st["join"] in (fb.LineJoin.Miter, "Miter") for st in found)
