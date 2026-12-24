# What thirteen new authors ran into

From their own reports, 2026-12-23, on the closed forty-seventh (`c904f6461`).
Each had the guide, the docstrings and the examples, and nobody to ask. The
messages are quoted. Nothing here was checked against the code but what says so.

## What they wanted and the library hasn't

| Wanted | Who | What they did |
|---|---|---|
| Lamps that cast shadows; local lamps, area lamps, reflections | `saddle`, `container_port`, `reading_room`, `hub_gear`, `kirchhoff`; `rotation` went flat for it | Baked light and shadow in the script into normals or into thousands of one-coloured meshes (packages of 90 to 220 MB, 15 s to 2 minutes of script), or laid see-through shapes over each other |
| Gradients, of a fill or along a stroke | `accumulation` (160 strips), `orbits` (90 discs for a sky), `ivt`, `cats`, `vector_spaces` (14 polygons for a halo), `saddle` (shells) | Stacks of translucent shapes; the steps show close up |
| A sans typeface | `orbits`, `vector_spaces`, `forces`, `hub_gear`, `rotation`, `cats` | The serif. `no bundled font family "Noto Sans"` doesn't say which there are; "Palladion Text" is named in one docstring |
| A changing number in the text face | `accumulation`, `forces` (139 `Text`s for one temperature) | `DecimalNumber`: "digits set as text are not available yet" |
| A table read inside a surface or a growing shape | `saddle`, `hub_gear`, `reading_room` met `EXPR_SAMPLED_IN_KERNEL`; `container_port`, `cats` and `kirchhoff` read in `sampled`'s docstring that it can't be | For a value over time (all but `kirchhoff`) a formula, or `Tracker.read` in between; `kirchhoff`'s walls, whose height follows the wire, are many small faces |
| Outlines on cards in the scene | `cats` | "cards require solid fills": a larger shape behind |
| The points where two moving curves meet | `ivt` | Tracked in NumPy into `SampledTable`s |
| A mesh that bends | `reading_room` | One mesh a frame for a turning page |

## What the guide doesn't say

- **3D at all:** cameras, lamps, surfaces, meshes, cards in the scene, unlit
  colour. Seven of the thirteen shots use it, and their authors learned it from `examples/` and
  docstrings. The missing shadows were found out by trying.
- Which fonts and weights there are (`MEDIUM` and `LIGHT` look like `NORMAL`,
  without a warning), and `Scene(background=)`.
- `mob.node.z_index`, `.visible`, `.angle` and `.opacity`, which can change
  over time; `VMobject(expression_points=True)`; round line ends.
- `X.sampled` and `SampledTable` as what drives a whole shot: read at
  `X.time()`, they move the camera and most of `orbits`. The guide has one line.
- "1.2 s into this play" is `Sequential(Wait(1.2), …)`; `.at(1.2)` is the
  scene's time (`TIMING_CONFLICT`, 40 lines long).
- `label.always.next_to(…)` doesn't return the label: "FadeIn: Always is not a
  mobject".

## What looks like a fault

- **`ivt` has no finished video:** `PLOT_UNRESOLVED` at frames 675 and 1158,
  in both its scripts. Its author saw stills and a clean check. Another form of
  it had failed in the contact sheet and was replaced for that. Checked: the
  reading has the refusal. Cause: a table read exactly at
  one of its samples was taken to be a whole step wide, so the curve was cut far too
  finely; fixed by C3 (`c3/table-knots`).
- **"The first picture was not this frame's; drawing it again (please report
  the scene)":** `kirchhoff`, `palladion preview scene.py --at 4.8 --no-sheet`,
  also at 2, 9.8, 24.6 and 37.6, not at 57.4. Checked: it does so each time. Cause:
  the first picture was right, and an identical one replaced it. A parametric surface's
  function was hashed with the numbers its scene gives its nodes, which one frame's package
  counts differently; fixed by edit-preview for the forty-eighth.
- `TransformMatchingTex` with `term_pairs` broke Σ → ∫ into fragments.
- `DecimalNumber` drops a leading `\,` in `unit=`.
- Lines of no length still give `TEXT_STRUCK`. An outline copied behind text
  gives nine `TEXT_OVERLAP`s, and one `lint: ok` accepts one.
- `Text` takes no `z_index=`, `MathTex` does.
- `SURFACE_MESH_INVALID: … normals point to the back of most triangles` for
  normals that carry baked light: a hidden triangle was added.
- A surface with roughness 1 keeps a grey sheen (`saddle`, `reading_room`); the
  `film` look pales strong colours (`container_port`, `kirchhoff`).
- `hub_gear` doesn't run on the forty-eighth, where `Surface(smooth=)` became
  `normals="smooth", crease=`. The old name gives a bare `TypeError: Node.__init__()
  got an unexpected keyword argument 'smooth'`.
- `gearbox`'s comments describe looks that aren't drawn ("becomes glass").

## What shaped the shots besides their authors

Their previews ran on software Vulkan, where one daemon takes 6 GB. The hosts
ran out of memory for half an hour, and from then on each command had 12 GB.
Twelve-frame strips of see-through scenes didn't fit. `saddle` has fewer
see-through layers for it, and `forces` lost nine sheets of haze; `reading_room`
was told to leave its scene as it was. So the set is, if anything, lighter than
its authors wanted.
