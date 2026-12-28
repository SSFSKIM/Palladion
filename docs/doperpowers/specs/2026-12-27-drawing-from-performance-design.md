# Drawing from a performance

[Root](2026-12-05-palladion-design.md), P1 / Characters and Acting. Owner's direction, 2026-12-27: make evaluated pose, acting controls and the current view available **together** to a drawing. Engineer for the visual quality of characters and procedural work. This takes the [engine pilot](2026-12-27-drawn-view-design.md#outcomes--retrospective) beyond its experimental scripts.

## Purpose

Make drawing a way of directing what a moving form shows. The artist may depart from a literal rendering: replace part of the face, change the shape and timing of a shadow, pull a highlight off a crest, expose the folds of a field. A change of performance or camera should reach the drawing without the artist evaluating the animation again, tracking the result or repainting frames. The actor and its drawing should still feel lit by the same light. No prescribed style.

## Progress

- [x] The pilot established the value of replacement and of features with several branches. It also exposed the cost of solving a performance twice and of painting over the light.
- [ ] Live drawing in the engine: a shared source for motion, controls and view.
- [x] [Character and procedural motion studies; independent reading and next limits](../ledgers/2026-12-27-live-drawings.md).
- [ ] Integration, guidance and reproducible checks.

## Roadmap

**Start from the engine's evaluation.** Follow a few named places or frames of a posing thing and values of its performance into ordinary drawing inputs. See what the existing expression, rig and painted surface paths can do before changing the record. A rig frame isn't a point on deformed skin. A named camera for directing action isn't necessarily the one making the picture. Test the distinctions, including time within a shutter.

**Make the difference visible.** In the first replacement an approaching finger hid the eye, but its shadow stopped at the paint. Try a single drawing across several receiving surfaces that can keep, simplify or redirect the light. Also try an effect whose subject is itself procedural: e.g. where a moving sheet of rays folds. A fold under projection by a light and the outline seen by a camera are different even on the same form. These are probes of generality, not proposed engine nouns.

**Find the next common operation from the pictures.** Dense work belongs near the evaluated geometry, not in thousands of expressions or a readback to the host. Compare [data made from data](2026-12-25-data-from-data.md), [rows on a surface](2026-12-26-rows-on-a-surface.md), [marks](2026-12-25-marks.md) and [views](2026-12-25-views.md) with what fails. Preserve gaps and separate branches, stable artist coordinates before occlusion, and a distinction between measured geometry and graphic emphasis. A scene that uses none of this must not pay a new drawing pass. No dependency on a previous frame. The timing correction below changes only shading that used a value from the wrong moment.

## Acceptance

A drawing reads the actual pose, a control that changes the acting and the view making the picture. Edit each independently and together. Show what follows and what stays put. Check a different view of the same motion, including two views together when available; a drawing that follows only the primary camera doesn't pass for the current view. Check attachment under inherited motion, lighting and foreground crossings, nearby shutter times and a frame rendered on its own. Show how an author requests it, what is unsupported, and what an edit costs. Avoid an obligatory extra pass for scenes without this drawing.

Judge rendered motion against strong controls on a character and a different procedural subject. Look for a change in what the film can express, not only for correct coordinates. Include a separate visual read. Verify the code on the branches that will actually meet. One focused architectural read once a shared design is settled; high whole-branch correctness review for the implementation. Record the evidence, surprises and remaining limits here or in linked ledgers.

## Design

Use two scales of the same idea. For a small set of named controls and places, let ordinary evaluated expressions drive an existing drawing, including a painted surface on a moving receiver. For many points, make the shape of the drawing itself from the posed surface and the projection; let existing readers draw it. A shader on one material alone cannot make a line leave the skin, and a bone frame cannot tell where a fold in the skin lies. Conversely a film that needs one number or an axis should not have to extract a mesh.

### Cross-child contracts

- **A. Same performance (S).** The author reads a named scalar drive of the figure or a weight of a named pose drawing as a live expression. It follows later action. The common blink includes automatic, spoken and gaze-driven closure when they contribute; it is not an individual lid's final deformation. A named part's frame is its evaluated affine transform, including inherited motion, not a box or a fitted approximation. Offsets transform as vectors, positions as points. No new rig solve. These values can go anywhere the SDK accepts expressions.
- **B. Same picture (T, R).** A named directing camera is an input to the scene. The view making the picture is a different input, supplied at the reader. A painted surface has the ray to the eye and the light arriving at each hit. A maker that reads the projection must see the actual view. Time, overrides, nested motion and relevant view changes must reach readers and their keys. Keep view-independent work shareable. **Use the numbers of the instant at which shading is requested.** Until T lands, shader parameters held at opening cannot register a moving attachment in a blurred shot.
- **C. Drawing as data (R).** For dense readings use the existing [data made from data](2026-12-25-data-from-data.md) family. Follow the original point numbering, not transient storage order. Keep small lengths accurate under large displacements by working in a local frame. Missing points, unsupported sources or readers and cycles must not silently become plausible drawings. No GPU to host trip for the points of a line. The [shared record](2026-12-25-data-from-data.md#rows-by-a-shader) is the authority. N6 owns the shader interface, reflection and compiler; this track owns the producer, SDK, evaluation, graph connections and integration.

### Children and tracking

Approved baseline `c7a641abe9` (owner assigned engineering and coordination, 2026-12-27). All inherit Purpose and Design. Default direct review: high. No additional gate on any phase.

| ID | Required | Grain | Base SHA | Edges | Purpose and evidence |
|---|---|---|---|---|---|
| S | yes | direct | `7c38e47b7c` | unblocked | Sparse frames and controls (A). Test actual evaluated values in the package, with later acts, transformed parents, separate sides, a blink and a copy. Show them on a moving surface using the eye that sees it. |
| T | yes | direct | `830c641e5f` | test derived from S, no code dependency | [Temporal registration and light](../ledgers/2026-12-27-painted-motion.md) (A, B). Compare fast movement during exposure with separately posed samples and a mark fixed in the receiver's own coordinates, without world layers. Inspect a foreground shadow on drawn receivers. On a rigid plate the mark fed by a material parameter stayed sharp and lagged by 8 pixels. T owns the correction and repeated check. |
| R | yes | spec | `9f8e189f9f` | external: [row record](2026-12-25-data-from-data.md#rows-by-a-shader) agreed, shader compiler and graph bindings in progress | [Dense derived drawing](2026-12-27-rows-from-performance-design.md) (B, C). Establish a first vertical from a posed surface into ordered lines, with gaps and two eyes. Demonstrate that moving one camera changes its drawing, not its neighbour's, and that an edit to paint alone needn't pose the surface again. |
| V | yes | spike | `c7a641abe9` | progresses alongside S, T and R | [Author and compare new character and procedural shots](../ledgers/2026-12-27-live-drawings.md) (A–C) in motion, including material and drawing controls. Report the opportunity gained and what still limits it, independently of acceptance of the engine paths. |

The acceptance above applies across these children: working inputs alone are not a successful picture. Review the integrated paths together on the head that will ship. Later generalization to other consumers and topology-changing producers follows evidence, not an up-front catalogue.

### T — from evidence to a rendering correction

The step at which an authored surface shader sees a place is the step at which it needs its numerical inputs. Otherwise a translated mark can be both displaced **and sharp** in an exposure that blurs its carrier. The same applies to an authored volume at the moments it is asked for. Make this the ordinary behavior, not an opt-in discovered only after a bad picture. This follows the [measured failure](../ledgers/2026-12-27-painted-motion.md) and the 2026-12-27 agreement with the schema and package shader tracks. Keep intentionally single-instant readers at their specified moment (e.g. a finished-picture effect), existing explicit holds, and ordinary shared texture contents. A dependency of a moving parameter need not itself be a shader. No new record on the wire.

The frame and view keys must see changes between steps, including an input that returns to its first value. Two walks through a volume may share results only if those inputs agree too. Avoid inflating the ordinary static case into one copy per sample. Verify the reference path alongside the production renderer. Do not solve the defect by increasing the sample count or shifting an entire held block to a different instant.

Acceptance: compare the profiles of the two parts of the moving stripe, with the same blur as well as the same centre. Include moving parameters on distinct receivers, a changed view or time and a frame-local edit, and compare with a static-valued control (unchanged image). Measure the cost on several varying values at eight steps against the old job under the same conditions. The first fix may be narrower than the shared rule; record what remains explicitly and verify each reader before closing T.
### Integration notes

- S: `8c74dca89f` on the solid figure branch. A part is a pose attachment. The [named skin](../../../python/palladion/figures/stage.py) is the receiver itself, not an instruction to draw a second mesh. On the trial branch a material can be assigned to a skin with `actor.mesh(name).material = ink` before play. A material slot is a selector of the skin, not the identity of a scene node; the selector survives a copy.
- T: the [light definition](2026-12-24-3d-light-definition.md) separates numerical shader inputs from ordinary looks and held frame resources. A texture chosen by an integer index and a sub-index time need the *same choice*: hold the index at opening and let the time since it advance. This matters to the foam on moving water. In a walking close-up the artist would otherwise see sharp eyes left behind on a blurred face. This moved T up to join S if verified in time for the 53rd. A detection pass that sees no motion of the object cannot infer that its two materials are alike. Nor can two equal quarter-shutter probes prove a shader held throughout. Check the actual reader with a still object, a transparent layer and an interior pulse. A single representative cannot show the streak of art moving **across** a still object. Next opportunity: shade the *same* hits at more instants without paying for the geometry again. Changing paint is a reason to keep time even at a stationary hit: averaging red and green before applying an overlay that hid only the red lets a hidden colour through. A transparent mark's first visible pixel can be outside its opening footprint.
- **54th, T with R:** take a shader's numbers that depend on a copy's row at the instants it shades, using the row evaluator that places the copies. In the 53rd they still hold at opening with other looks by row; numbers shared by the copies already follow the instant. Check the difference on two copies of one material, with a moving control shared between them and a different row input each. A colour-only change should not cost another placement or pose.
- R: [settled first reader](2026-12-27-rows-from-performance-design.md) at `2000d7af5f`; pre-join authoring and table checks are not yet a drawable product. The branch identity and the intervals for which it is present both matter; the drawing may leave the surface but cannot connect one branch to another because their rows happened to be adjacent.
