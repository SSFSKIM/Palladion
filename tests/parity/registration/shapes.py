"""Shapes whose position and size are exactly defined by their arguments (no typesetting,
no import): the classes of the release a parity quantity can be read from. Names of the
release only, in a fixed order: `features.py` looks for the ones a script constructs,
`instrument.py` records paths of any of them."""

CONSTRUCTED = ["Dot", "Circle", "Square", "Rectangle", "RoundedRectangle", "Ellipse", "Triangle", "Polygon",
               "RegularPolygon", "Line", "DashedLine", "Arrow", "Vector", "DoubleArrow", "Annulus", "Arc", "Sector",
               "AnnularSector", "Star", "Polygram", "RegularPolygram", "ArcBetweenPoints", "CubicBezier",
               "SurroundingRectangle", "BackgroundRectangle", "Cross", "Elbow", "TangentLine"]
# the tips an arrow adds to itself: exactly defined by the arrow, drawn in its colour
TIPS = ["ArrowTriangleFilledTip", "ArrowTriangleTip", "StealthTip", "ArrowCircleFilledTip", "ArrowCircleTip",
        "ArrowSquareFilledTip", "ArrowSquareTip"]
SHAPES = CONSTRUCTED + TIPS
