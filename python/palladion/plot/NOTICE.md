# What this package ports from Manim

The modules here are ports of Manim Community Edition 0.20.1 (MIT). Its two licence
texts are beside this file: `MANIM-LICENSE.txt` (3Blue1Brown LLC) and
`MANIM-LICENSE.community.txt` (the Manim Community developers).

| Here | Ported from (Manim CE 0.20.1) | What changed |
|---|---|---|
| `number_line.py` | `manim/mobject/graphing/number_line.py` | Written on V4's `Line`; a conversion of an expression is an expression; parts a keyed line makes are keyed from its key; a number is one typeset node until V6's `DecimalNumber` |
| `axes.py` | `manim/mobject/graphing/coordinate_systems.py` (`CoordinateSystem`, `Axes`, `PolarPlane`), `Mobject.shift_onto_screen` of `manim/mobject/mobject.py` | The axes are a grouping owner; conversions of expressions are expressions; the frame is the theme's |
| `functions.py` | `manim/mobject/graphing/functions.py` (`ParametricFunction`, `FunctionGraph`, `ImplicitFunction`) | The curve is the engine's (a traced `ParametricCurve`, or a `SampledCurve` sampled at build split at the declared discontinuities); Manim's control points are computed for reads, areas and placement, carried through the node's transform |
| `graphing.py` | `manim/mobject/graphing/coordinate_systems.py` (`CoordinateSystem`'s graphing: plots, points on a graph, lines, labels, areas, Riemann rectangles, slopes; `Axes.plot_line_graph`), `binary_search` of `manim/utils/simple_functions.py`, `ManimColor.invert` of `manim/utils/color/core.py` | A constant region is clipped to the engine's clip box as a polygon; a region whose bounds or graph vary is an expression polygon (`regions.py`), its edge the function at fixed fractions of the interval |
| `_isoline/` | `isosurfaces` 0.1.2 (`isoline.py`, `cell.py`, `point.py`; MIT, Jared Hughes, its `LICENSE.txt` beside the port), which `ImplicitFunction` calls | Unchanged |
| `scale.py` | `manim/mobject/graphing/scale.py` | `LogBase.inverse_function` takes an expression |
| `numbers.py` | `manim/mobject/text/numbers.py` (`DecimalNumber`'s formatter and parameters) | One typeset node of the formatted string, not one per character |
| `regions.py` | the polygons `get_area` and `get_riemann_rectangles` make (`Polygon`, `Rectangle` of `manim/mobject/geometry/polygram.py`) | Vertices are expressions the engine evaluates; placement reads them at the base values; point reads are refused |
| `trail.py` | `TracedPath.update_path` of `manim/animation/changing.py` (its dissipation rule) | `TracedPath` has the release's name and arguments and no updater: the timeline's compile writes the tracing (`timeline/trails.py`), as a `StepTrail` drawn from baked samples. The rule gives a count of segments at the scene's frame rate |
| `streams.py` | `StreamLines` of `manim/mobject/vector_field.py` | Lines end where the field's do and take as many steps as it turns; the flow is each line's visible range, a function of the time; a line's colours are a gradient |
| `sample_space.py` | `SampleSpace` of `manim/mobject/graphing/probability.py` | A part is four points on its space's own sides, expressions where a probability follows a value; probabilities that are no such are refused, and so is `add_label`, which shows nothing |
| `_values.py` | `manim/utils/bezier.py` (`interpolate`), `manim/utils/space_ops.py` (`normalize`), `manim/utils/config_ops.py` | Exact on numbers, expressions otherwise |

The arithmetic is Manim's, operation for operation, so tick positions, tips, line ends
and label positions equal those of the pinned release (goldens
`tests/parity/goldens/v7_*.json`); a function graph's control points and the regions built on
them equal the pinned release's too (`v7_curves.json`), while the curve drawn is the engine's.
