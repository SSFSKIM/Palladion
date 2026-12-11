# Generated geometry: the IR's node kinds and their generators' inputs

Read from `cpp/eval/src/scene.cpp` (`Impl::run_geometry`, `run_step`), `frame_snapshot.cpp` (`drawn_path`,
`drawn_half_extents`, `narrowed_path`), `morph_bake.cpp` (`morph_at`, `morph_style`), `path_ops.h`,
`expr_path.h`, `plot.h`, `curve_clip.h`, as of origin/main 69f15f36. "Inputs" are everything the
generator reads at an instant; the prototype's M1 key (`Program::geometry_key`) hashes exactly these.

| Source (package.fbs) | Evaluator state | When it is per frame | Inputs at an instant | Output |
|---|---|---|---|---|
| `ParametricCurve` | `NodePrep::curve` (Program), `t_min/t_max` | it reads Time (`curve_varies && !last`), a read that varies (`last`: read-driven), or its world stretch crosses a power of two (`v.transform && p.curve`) | its expression (static), Time if it reads it, the values of the reads it reaches, every runtime input, the tolerance exponent (frexp of `curve_tolerance / stretch`, stretch the largest singular value of the world's linear part; under a framed box read, of the chain's locals) | adaptive sampling with breaks from the interval evaluator (`sample_curve`, `plot_breaks`); `complete=false` past the budget refuses the frame (PLOT_UNRESOLVED) |
| `SampledCurve` | resource, sampled at build | never (static) | none | the resource's polyline |
| `ExprPath` | `ExprPathPrep{verbs, points, program, per_instant}` | `per_instant`: a point output reads time or a read | verbs (static), Time if a point reads it directly, the step's read values, runtime inputs | one point per output pair; non-finite segments dropped by `narrowed_path` |
| `Morph` | `MorphPrep::Data` (aligned at build) | while `MorphProgress` varies | MorphProgress (f64) | `morph_at`: straight `morph_points` or Manim's `path_along_arc`; style from `morph_style` at the same progress |
| `WarpClip` (Geometry track) | `ClipEval` (map Program, captures, smooth handles) | while a warp clip runs, unless `warp_fixed` | the clip in force, its clip-local time (progress), its live reads, its captured geometry and frame (memoized per clip) | the map applied to the captured points |
| Path operations (`Path2D.trim_mode`, `Dash`) on any source | `PathOpsPrep` | while TrimStart, TrimEnd or DashOffset vary | the source path, the three properties (f64) | `apply_path_ops`; identity draws the resource by hash (`draws_as_source`) |
| Glyph `Choice` | `choice_items` | while Choice varies | Choice (f64 → item index) | a resource swap (by hash), or nothing at the empty choice |
| View clip of a curve (`clipped_curve`) | applied at the snapshot, not in the scene | the curve's path, world or stroke reach changes | the path, its local bounds, the world (f64, 16), the half extents (frame size, the stroke width as f32, join/cap factor) | `clip_curve` in double-double; cut to the box about the view |
| `ParametricSurface` | `KernelInfo` | its expression reads time or a read | Time, reads, inputs (kernel params, f32 in the snapshot) | GPU kernel (K8). The CPU still evaluates `surface_bounds` over the grid every frame although no render consumer reads a surface's bounds |

Not generated (values over resident geometry): transforms, opacity, colours, stroke width, Visible,
ZIndex (order only), StrokeScale.

Call history: `plot.cpp`, `expr_path.cpp`, `curve_clip.cpp`, `path_ops.cpp` hold no static,
thread-local or atomic state (grep). The two caches inside generators are keyed by the exact bits of
their inputs: the morph's last path by its progress (`MorphPrep::Data::last`), a read-driven curve's
last sampling by its read values, runtime inputs and exponent (`NodePrep::LastSampling`). Empirically,
every frame reconstructs byte-identically in order, shuffled, random-access, on 4 threads and with a
memo capped at one entry (forced eviction), so no output depended on call history on these scenes.
