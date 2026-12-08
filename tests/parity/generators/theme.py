"""Golden: Manim CE 0.20.1's constants and colours, by value (C3 AD1: `theme/` holds them).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/theme.py

Cases: every numeric constant `palladion.theme` ports from `manim.constants` (a
direction as its three components), every colour constant of
`manim.utils.color.manim_colors` as encoded RGB, and the default frame from
`manim.config`.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402

import manim  # noqa: E402
import manim.constants as K  # noqa: E402
import manim.utils.color.manim_colors as MC  # noqa: E402
from _golden import f64, write  # noqa: E402

CONSTANTS = ["ORIGIN", "UP", "DOWN", "RIGHT", "LEFT", "IN", "OUT", "X_AXIS", "Y_AXIS", "Z_AXIS", "UL", "UR", "DL",
             "DR", "DEFAULT_DOT_RADIUS", "DEFAULT_SMALL_DOT_RADIUS", "DEFAULT_DASH_LENGTH", "DEFAULT_ARROW_TIP_LENGTH",
             "SMALL_BUFF", "MED_SMALL_BUFF", "MED_LARGE_BUFF", "LARGE_BUFF", "DEFAULT_MOBJECT_TO_EDGE_BUFFER",
             "DEFAULT_MOBJECT_TO_MOBJECT_BUFFER", "DEFAULT_POINTWISE_FUNCTION_RUN_TIME", "DEFAULT_WAIT_TIME",
             "DEFAULT_POINT_DENSITY_2D", "DEFAULT_POINT_DENSITY_1D", "DEFAULT_STROKE_WIDTH", "DEFAULT_FONT_SIZE",
             "SCALE_FACTOR_PER_FONT_POINT", "PI", "TAU", "DEGREES"]


def main() -> None:
    cases = [{"constant": n, "value": f64(np.asarray(getattr(K, n), dtype=float))} for n in CONSTANTS]
    cases += [{"color": n, "rgb": f64(getattr(MC, n).to_rgb())} for n in sorted(dir(MC))
              if isinstance(getattr(MC, n), manim.ManimColor)]
    cases += [{"config": k, "value": f64(float(manim.config[k]))}
              for k in ("frame_height", "frame_width", "frame_x_radius", "frame_y_radius")]
    print(write("theme", cases, __file__))


if __name__ == "__main__":
    main()
