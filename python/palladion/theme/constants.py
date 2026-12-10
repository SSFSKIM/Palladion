"""Manim CE 0.20.1's constants, by value (C3 AD1, AD4; owner V3).

Ported from `manim/constants.py` of Manim CE 0.20.1 (MIT: the licences of 3Blue1Brown
and of the Manim Community developers, MANIM-LICENSE.txt and MANIM-LICENSE.community.txt
beside this file): the names and values of the directions, buffers, angles and the
default sizes a scene reads, and the stroke enums `LineJointType` and `CapStyleType`,
unchanged; the module's other names are not taken. Units are Manim's: the frame is 8
units high and 1 unit is 1 metre (root I3). Directions are numpy arrays, as in Manim,
so `2 * UP + LEFT` is a point. The enums are names only: a stroke's joint and cap style
are V1's stroke fields, not drawn yet (`set_cap_style` says so).
"""

from __future__ import annotations

from enum import Enum

import numpy as np

ORIGIN = np.array((0.0, 0.0, 0.0))
UP = np.array((0.0, 1.0, 0.0))
DOWN = np.array((0.0, -1.0, 0.0))
RIGHT = np.array((1.0, 0.0, 0.0))
LEFT = np.array((-1.0, 0.0, 0.0))
IN = np.array((0.0, 0.0, -1.0))
OUT = np.array((0.0, 0.0, 1.0))
X_AXIS = np.array((1.0, 0.0, 0.0))
Y_AXIS = np.array((0.0, 1.0, 0.0))
Z_AXIS = np.array((0.0, 0.0, 1.0))
UL = UP + LEFT
UR = UP + RIGHT
DL = DOWN + LEFT
DR = DOWN + RIGHT

DEFAULT_DOT_RADIUS = 0.08
DEFAULT_SMALL_DOT_RADIUS = 0.04
DEFAULT_DASH_LENGTH = 0.05
DEFAULT_ARROW_TIP_LENGTH = 0.35

SMALL_BUFF = 0.1
MED_SMALL_BUFF = 0.25
MED_LARGE_BUFF = 0.5
LARGE_BUFF = 1
DEFAULT_MOBJECT_TO_EDGE_BUFFER = MED_LARGE_BUFF
DEFAULT_MOBJECT_TO_MOBJECT_BUFFER = MED_SMALL_BUFF

DEFAULT_POINTWISE_FUNCTION_RUN_TIME = 3.0
DEFAULT_WAIT_TIME = 1.0
DEFAULT_POINT_DENSITY_2D = 25
DEFAULT_POINT_DENSITY_1D = 10
DEFAULT_STROKE_WIDTH = 4
DEFAULT_FONT_SIZE = 48
SCALE_FACTOR_PER_FONT_POINT = 1 / 960

PI = np.pi
TAU = 2 * PI
DEGREES = TAU / 360


class LineJointType(Enum):
    """How the segments of a stroke meet (Manim's `constants.LineJointType`)."""

    AUTO = 0
    ROUND = 1
    BEVEL = 2
    MITER = 3


class CapStyleType(Enum):
    """How a stroke's open ends are drawn (Manim's `constants.CapStyleType`)."""

    AUTO = 0
    ROUND = 1
    BUTT = 2
    SQUARE = 3


__all__ = ["ORIGIN", "UP", "DOWN", "RIGHT", "LEFT", "IN", "OUT", "X_AXIS", "Y_AXIS", "Z_AXIS", "UL", "UR", "DL", "DR",
           "DEFAULT_DOT_RADIUS", "DEFAULT_SMALL_DOT_RADIUS", "DEFAULT_DASH_LENGTH", "DEFAULT_ARROW_TIP_LENGTH",
           "SMALL_BUFF", "MED_SMALL_BUFF", "MED_LARGE_BUFF", "LARGE_BUFF", "DEFAULT_MOBJECT_TO_EDGE_BUFFER",
           "DEFAULT_MOBJECT_TO_MOBJECT_BUFFER", "DEFAULT_POINTWISE_FUNCTION_RUN_TIME", "DEFAULT_WAIT_TIME",
           "DEFAULT_POINT_DENSITY_2D", "DEFAULT_POINT_DENSITY_1D", "DEFAULT_STROKE_WIDTH", "DEFAULT_FONT_SIZE",
           "SCALE_FACTOR_PER_FONT_POINT", "PI", "TAU", "DEGREES", "LineJointType", "CapStyleType"]
