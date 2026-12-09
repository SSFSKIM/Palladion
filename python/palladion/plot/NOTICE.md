# What this package ports from Manim

The modules here are ports of Manim Community Edition 0.20.1 (MIT). Its two licence
texts are beside this file: `MANIM-LICENSE.txt` (3Blue1Brown LLC) and
`MANIM-LICENSE.community.txt` (the Manim Community developers).

| Here | Ported from (Manim CE 0.20.1) | What changed |
|---|---|---|
| `number_line.py` | `manim/mobject/graphing/number_line.py` | Written on V4's `Line`; a conversion of an expression is an expression; parts a keyed line makes are keyed from its key; a number is one typeset node until V6's `DecimalNumber` |
| `axes.py` | `manim/mobject/graphing/coordinate_systems.py` (`CoordinateSystem`, `Axes`, `PolarPlane`), `Mobject.shift_onto_screen` of `manim/mobject/mobject.py` | The axes are a grouping owner; conversions of expressions are expressions; the frame is the theme's |
| `scale.py` | `manim/mobject/graphing/scale.py` | `LogBase.inverse_function` takes an expression |
| `numbers.py` | `manim/mobject/text/numbers.py` (`DecimalNumber`'s formatter and parameters) | One typeset node of the formatted string, not one per character |
| `_values.py` | `manim/utils/bezier.py` (`interpolate`), `manim/utils/space_ops.py` (`normalize`), `manim/utils/config_ops.py` | Exact on numbers, expressions otherwise |

The arithmetic is Manim's, operation for operation, so tick positions, tips, line ends
and label positions equal those of the pinned release (goldens
`tests/parity/goldens/v7_*.json`).
