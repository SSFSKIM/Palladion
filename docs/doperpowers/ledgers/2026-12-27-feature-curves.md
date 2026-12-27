# Drawing the feature that moves across a surface

Visual study, 2026-12-27, against `adf397f49d`. [Root](../specs/2026-12-05-palladion-design.md), H1–H3, P1 / PC / P2. **Advice, not a new interface or a phase commitment.** Both experiments below ran outside the engine on a CPU.

## The opportunity

Let the author paint *the cheek as it turns into profile*, not just the material of the face or the pixels on its edge. Let one drawn highlight end on the cheek and two quite different ones begin on the nose and lips. The moving feature should be usable as geometry: a stroke, the edge of a patch of tone, the line along which to put bristles, or the anchor of a label. Its owner can be a piece of a figure, a fold of fabric, a branch of a moving field or a section through a machine. A shot can correct one of these without editing the underlying model or repainting the film.

Why here, before another lighting or rendering model:

- The [painted bay](2026-12-24-cinematic-3d/notes/shot5.md) needed both marks that stay on a thing and a rule for those that meet a turning outline. Screen marks crossed boundaries. [Rows on a surface](../specs/2026-12-26-rows-on-a-surface.md) and [marks](../specs/2026-12-25-marks.md) solve the first. The former explicitly leaves the second open. A material can already colour a grazing point; it cannot place an ink tip beyond the surface or give another drawing a connected path.
- [The shutter](2026-12-26-c2-kept-shot-diary.md) exposed acting and cloth as the limits of a drawn performance. New drawings by pose (`c2/poses` at `a34f5c126e`) can show a design inconsistent between views. A [posed solid](../specs/2026-12-25-solid-figures.md) can give contact, depth and foreshortening when the camera moves. The missing operation is to take an editable drawing from that performance. Ink alone won't fix acting, cloth or a poor design.
- The [earlier study](2026-12-13-studio-3d-goal/content.md#54-looks-produced-inside-the-renderer) identified stroke coherence and editable looks from reference art. A fitted look needs something to fit **to** that survives an edit. Fitting the pixels of one key pose won't say where the ink should go when the silhouette changes owners.

## A turn, three placements and a revision

An original generated character from the solid figure trials (nurse, third set; skin SHA-256 prefix `abee308f4f9c`). 35,547 points of the face, its own blink and smile shape keys, an orthographic turn of 14°–70° with pitch, roll and scale changing too. One invented sunset treatment throughout. 96 poses at 24 Hz. Each panel drawn at 1120 square and reduced to 560. No temporal filter, motion blur or lens blur. This compares attachments, not renderers.

Give the brush a coordinate from under the eye towards the chin. Here it is rest height from 1.379 to 1.276 m, 361 equally spaced levels. Intersect mesh edges with each level once and keep their endpoint indices and weights. On posing, project those points. Try:

1. **Material.** Follow the same points that were leftmost in the cheek patch at the opening pose. The paint stays on the skin as it should. At frame 24 its centreline is a median **7.36 output pixels** inside the unrestricted left extremum horizontally. On turning further the skin carrying the stroke goes out of sight.
2. **Outer edge.** Take each level's leftmost point of the face anew. At frame 72, **88%** of the middle levels now select points outside the cheek. The stroke runs around the nose and lips. Even perfect edge detection wouldn't know that the artist had meant the cheek.
3. **Named patch.** Take the extremum only on the intended side (here, more than 32 mm left of the rest midline), taper towards its boundary and into profile, and test depth at the root. Use the original level, not the length left visible, to place the brush breaks and hatching. At six poses recomputed out of sequence the unencoded panels matched byte for byte. This is a directed approximation: the transition near profile is authored, not inferred. The comparison uses the same display-width brush even on the material points.

Frames count from zero. Middle means the 237 levels strictly between 12% and 78% along the brush. Over all 22,752 such queries, on 17 of them the last two constructions were **less than a pixel apart in projection and over 40 mm apart on the model** (Euclidean, rest space, before smoothing and clipping). A rare but telling failure for matching by where a line lay on the screen.

**Revision.** Two readers independently noted that in the third treatment stray ink still ran past the nose, and then the light appeared to go out. In a second take the cheek stroke shortens, then separate accents rise on the bridge, tip, lips and chin over overlapping spans of the turn. Compare competing surfaces at the stroke's **root** before letting its tip cross the outline. A foreground object over the **tip** must still cover it. The take tests the first distinction only, with approximate depth tolerances; the glow and brush changed too, so this is a revision, not a controlled comparison. It is an authored handover, not a detector of facial anatomy.

## What failed to generalize

The disc-method film's inner profile, in cm: `r(z) = sqrt(z³ − 22z² + 120z + 144) / 3`, 0 to 12. A new orthographic view pitched up by angle a. A section's widest point projects to `(r(z), z cos a)`. The **actual** side contour is where the view grazes the wall. For depth d towards the viewer before pitch, `d/r = r′ tan a`; project to `(sqrt(r² − d²), z cos a − d sin a)`. The two curves are different. Neither replaces the rim at an open end.

![At 28 degrees: the section extrema against the projected envelope, then the tangencies](2026-12-27-feature-curves/pot.jpg)

At 65 px/cm before reducing the diagram, the worst horizontal gap from the section extrema to the projected envelope was **10, 34 and 56 px** at 10°, 20° and 28°. Measured at 1,201 heights, maximizing x over 6,001 rings for each projected height. Interpolating the zero of normal dot view on 128 angular intervals of the right half of each ring came within **0.04 px** horizontally of the analytic side at matching z in these tests. No claim about the film's own render.

But replacing the portrait's selector with that zero is not enough either. On the deformed face, intersect the piecewise linear zero of vertex normal dot view with the same rest levels, inside the patch, **before** visibility (triangulated faces, normalized mean of incident unit normals). Of those 22,752 queries **2,107 had no crossing and 3,437 had more than one**. An open patch can end without a tangency, and several folds can face the camera. A function returning one point unconditionally is the wrong interface.

## What to try inside the engine

A **family of directed features**, not an outline effect. The unit of revision is a drawing decision (“this side of the face catches the light”), not one persistent curve ID. Separate three things:

- **Find** candidates on the evaluated form, by the property requested: apparent contour, crease, intersection, border of an authored tone. Keep which part and branch, local support on the form, depth and tangent. Distinguish an intentional support extremum from a geometric silhouette. A cast shadow boundary needs lighting data; the geometry probe did not have it.
- **Choose and edit** in a coordinate the artist owns. A named patch and a scalar on it can replace tracking for some drawings. Keep gaps, allow multiple pieces, and let one end as another begins. Width, colour, offset, suppression and hand-drawn replacements can depend on pose and view. Clip visibility without renumbering the brush. Don't turn this into a requirement to annotate every mesh. Automatic extraction and shot-wide correspondence are other ways of producing the same drawing.
- **Draw** with existing ink, lines, marks or filled shapes. For example, a pair of curves could bound the shape of a light or a shadow. Keep the scientific quantity separate from its graphic emphasis; a moved line must not masquerade as a measured boundary.

First try [posed points](../specs/2026-12-25-shapes-by-samples.md) and the actual camera feeding [derived rows](../specs/2026-12-25-data-from-data.md), then the ordered lines at `f2d25e8322` (`Lines`: frame width, along, row visibility). These parts are at different stages of construction, **not** a working chain. Bounded rows and absent runs suit a named patch. Check first for access to the [active view](../specs/2026-12-25-views.md) (including its own camera, time and overrides) and posed points, owner-aware visibility, order at self-contact and support for an offset tip. The line's own depth alone won't solve those. A feature can move on a stationary object. Test the actual shutter poses when a branch can change, not just the velocity of the material. Key extraction on what it reads, not on brush colour. No mandatory full-frame buffers or temporal dependency for scenes that don't ask.

[Kalnins et al.](https://pixl.cs.princeton.edu/pubs/Kalnins_2003_CSS/kalnins2003css.pdf) separate brush paths from silhouette paths to avoid popping and swimming. [Buchholz et al.](https://perso.telecom-paristech.fr/boubek/papers/TCoCo/) build charts over the animation through visibility events. If local coordinates fail on unmarked shapes, compare a deterministic shot bake of that kind; do not depend on which frame rendered last.

**Decision experiment.** Have a new author turn an acting figure behind a hand, change the lens, then repaint one patch of shadow and one stroke without changing the performance. Compare with the best material-only treatment and drawings by pose, in motion. Repeat on a sectioned mechanical part with an opening that closes in projection. Look for a stroke transferring to the wrong surface, restarting at a gap, or covering the hand; check shuffled frames and the cost of changing ink alone. If a helper over existing rows suffices, keep it there. Widen the renderer only for a failure those pictures establish.
