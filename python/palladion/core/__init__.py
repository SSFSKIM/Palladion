"""palladion.core — the Python core of the SDK (C1 K1): scenes, nodes, properties,
timing, and the wire form `pld-ir` builds. Vocabulary (MathTex, Axes, ...) is K9's
and C3's, built on these.
"""

from .nodes import (FROM_CURRENT, Avoid, Camera, ClearBody, ColorBy, Dash, Density, Edge, EdgePlace, Equation, ExprPath, Flex, Form, FormCaster, FormLamp, FormLight,
                    FormPaint, FormPiece, Glyph, GradientStop, Grid,
                    GridTrack, Group, ImagePaint, LatticeLines, LayoutPose, Light, LinearGradient, LinearPath, MappedPath, Node,
                    PaintUse, ParametricCurve, Path, PathSwitch, RadialGradient, RestMesh, SampledCurve, SoftPicture, StepTrail, StopList,
                    Surface, SurfaceKeywordWarning, SurfaceLines, Text, TextStyle, Tracker, Updater, WholePicture, WideGiver, WideLight, WideStopper,
                    object_of)
from .properties import LINEAR, PLACING, UNPLACED
from .rigs import Bent, BentSurface, Rig
from .scene import Blob, Scene
from .shaders import Inside, Shader, ShaderValue
from .scales import ColorScale
from .fields import SampledField
from .footage import Footage
from .tables import Copies, Lines, Table
from .timing import SCENE_START, Flicks, to_flicks

__all__ = ["Scene", "Blob", "Node", "Group", "Path", "ParametricCurve", "SampledCurve", "Text", "Equation", "TextStyle",
           "Flex", "Grid", "Surface", "SurfaceLines", "SurfaceKeywordWarning", "Camera", "Light", "Density", "FROM_CURRENT", "Flicks", "to_flicks",
           "SCENE_START",
           "ExprPath", "LinearPath", "MappedPath", "PathSwitch", "LatticeLines", "Dash", "Glyph", "Tracker", "GridTrack", "LayoutPose", "Avoid", "Updater",
           "StepTrail", "ColorBy", "PaintUse", "GradientStop", "StopList", "LinearGradient", "RadialGradient", "SoftPicture",
           "WholePicture", "object_of", "ImagePaint", "LINEAR", "PLACING", "UNPLACED",
           "Edge", "EdgePlace", "Form", "FormPiece", "FormCaster", "FormLamp", "FormPaint", "FormLight", "WideLight", "WideGiver", "WideStopper", "RestMesh",
           "SampledField", "Footage", "Shader", "ShaderValue", "Inside", "Table", "Copies", "Lines", "Rig", "Bent", "BentSurface", "ColorScale",
           "ClearBody"]
