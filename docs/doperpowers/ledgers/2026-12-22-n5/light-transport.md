# N4 follow-up: display-card support is a preset choice

**Recommendation (reasoned):** keep the ordinary preference for parity. Offer the
plane group to render eligible small in-world display glyphs without a
path-space launch cap. Neither is a change to N5's 2D function. Consider changing
the preference only after both native pixel jobs and a paired cost comparison.

## What changes

**Read in code.** The inverse pixel map in `cpp/render/view3d/src/card.cpp`
can give positive area even when no raster sample enters the quad made by
`prepare.cpp`. The old margin is capped at half the longer path dimension.
That limit need not cover a filter footprint in pixels; even a numerically
identical square can get a different launch mask in another basis.

`register_view3d` registers a second identity for each class. In a render
preset, replace the `engine.view3d` implementation preference on that class
with the ordinary id plus `.plane` (e.g. `abuf_px_cs.plane` on Vulkan or
`abuf_px_cs.metal.plane` on Metal). The same suffix applies to requested-link
counting. The chosen group enters the canonical class preset hash and hence
the product and render keys. No setting, tuning field, graph form, shader
or glyph ABI changed. No fallback between identity groups.

**Read in code.** At each recorded step the new group's CPU upload starts
from the same prepared records. It bounds the actual quadratic controls
*after* the path transform. A plane rectangle and identity vertex transform
replace the old launch quad. The inverse map still sees the original path.
The card's depth, entity indices, sample positions, alpha, shading and
order have not changed. The opening pick can change because sample zero can
now receive a nonzero layer. This does not integrate joint subpixel overlap
or change how a depth-clipped footprint is filtered.

**Reasoned.** Let F be the inverse projection from centred pixels to the
card, with affine denominator h of gradient g. The first-order filter point
F(p) + DF(p)t, with both components of t at most 1/2 in magnitude, equals
F(p + t h(p)/(h(p) − g·t)). For m = min h on the viewport and a = ‖g‖₁/2,
require m > a. Bound the screen displacement by m/(2(m−a)), add 3/8 for
the most distant lane along each axis and 1/8 for slack. For a plane point
u = F(q) with clip W, F(q+v) = (u+W A v)/(1+W g·v), where A holds the
numerator slopes. Subtract each edge coordinate before bounding its
outward displacement over this square; round each resulting bound outward
to float. This explains the geometric enclosure, not a proof about
finite-precision fragment arithmetic or every device's rasterization.

**Read in code.** Selection is per view, eligibility per glyph and step.
Lit cards still use interpolated world positions and winding, so they keep
the original upload. A singular inverse, a horizon or footprint pole in
the domain of the bound, a degenerate control hull, unrepresentable
bounds or failure of a strict clip-depth check at the four expanded
corners also retain the original glyph. A bound on the float projection
of those vertices must leave at least half the 1/8-pixel slack. Lateral
viewport crossing alone does not require fallback. A smaller original
quad (area in the physical plane) stays if its path margins already
enclose the required displacement and the float path transform and
projection pass the same vertex guard. The support loss can persist wherever
the original glyph is kept.

## Evidence and limits

**Measured on CPU.** All nine changed C++ source/header blobs of
`ee8fdc244` matched the tested worktree. Before the change the plane
preference could not resolve. Ordinary glyphs missed required lanes on four of
the five bases. With the new upload all five masks are 15, with the same
2.34375-pixel box width and height at 64×64, including the shear by 32.
The ordinary masks remain 0, 9, 6, 15 and 6. Tests also cover changing
projection, shared curves, a tilted glyph, a near-plane boundary and a lit
card. Preset resolution on both trace classes preserves stock selection
and gives distinct render keys on opt-in. The existing cross-registry
and IR pinned-key tests pass. The shared preset, which requires a group
common to both classes, still has no such view group.

**Measured on CPU.** Review found two counterexamples to the initial
selection at `4118aca73`: a view translation of 1.5 lost when combined
with a plane translation near 2²⁵, and a rotated 2048×1 rectangle that
already had enough path margin. Both now retain their stock upload bytes.
A third case at `fb408de86` had the large offset in the path, not in
the camera or plane. There the smaller stock quad can lose its short
side before translation cancels. The new upload selects the plane box.
The affine native fixtures also compare the *recorded* plane glyph stream
against #612's independent CPU construction on both trace classes.
Release tests: `pld_view3d_prepare_test`, `pld_view3d_record_test`,
`pld_view3d_trace_test`, `pld_graph_builtin_presets_test`, `pld_ir_test`.

**Not yet measured.** Run `n4-view3d-pixels` on both backends. The
unmodified pixel assertions from #612 now use the production selection
instead of a test upload hook. They require 96 and IDs 42–46 at the
five sites, black and ID zero elsewhere, while still requiring today's
losses on stock. A separate 24-pixel square requires equal linear words,
RGBA8 and IDs between the two selections. Trace exercises the graphs,
not GPU results.

**Cost (reasoned, not timed).** No new per-pixel record or upload bytes.
The opt-in group rescans each glyph's controls per recorded pose, builds
an outline-offset directory and can change raster and list traffic. The
current graph warmer visits both groups even if only one is selected.
Separate cold pipeline creation from steady CPU upload, GPU time, pool
demand and retries. Pair the two groups on the same frames and hardware
with identical counts and storage choices. Include ordinary labels,
tiny moving glyphs and strongly sheared or foreshortened inputs; an
axis-aligned plane box need not be tight on screen.
