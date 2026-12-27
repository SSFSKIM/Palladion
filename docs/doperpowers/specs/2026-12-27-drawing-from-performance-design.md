# Drawing from a performance

[Root](2026-12-05-palladion-design.md), P1 / Characters and Acting. Owner's direction, 2026-12-27: make evaluated pose, acting controls and the current view available **together** to a drawing. Engineer for the visual quality of characters and procedural work. This takes the [engine pilot](2026-12-27-drawn-view-design.md#outcomes--retrospective) beyond its experimental scripts.

## Purpose

Make drawing a way of directing what a moving form shows. The artist may depart from a literal rendering: replace part of the face, change the shape and timing of a shadow, pull a highlight off a crest, expose the folds of a field. A change of performance or camera should reach the drawing without the artist evaluating the animation again, tracking the result or repainting frames. The actor and its drawing should still feel lit by the same light. No prescribed style.

## Progress

- [x] The pilot established the value of replacement and of features with several branches. It also exposed the cost of solving a performance twice and of painting over the light.
- [ ] Live drawing in the engine: a shared source for motion, controls and view.
- [ ] Character and procedural motion studies; independent reading and next limits.
- [ ] Integration, guidance and reproducible checks.

## Roadmap

**Start from the engine's evaluation.** Follow a few named places or frames of a posing thing and values of its performance into ordinary drawing inputs. See what the existing expression, rig and painted surface paths can do before changing the record. A rig frame isn't a point on deformed skin. A named camera for directing action isn't necessarily the one making the picture. Test the distinctions, including time within a shutter.

**Make the difference visible.** In the first replacement an approaching finger hid the eye, but its shadow stopped at the paint. Try a single drawing across several receiving surfaces that can keep, simplify or redirect the light. Also try an effect whose subject is itself procedural: e.g. where a moving sheet of rays folds. A fold under projection by a light and the outline seen by a camera are different even on the same form. These are probes of generality, not proposed engine nouns.

**Find the next common operation from the pictures.** Dense work belongs near the evaluated geometry, not in thousands of expressions or a readback to the host. Compare [data made from data](2026-12-25-data-from-data.md), [rows on a surface](2026-12-26-rows-on-a-surface.md), [marks](2026-12-25-marks.md) and [views](2026-12-25-views.md) with what fails. Preserve gaps and separate branches, stable artist coordinates before occlusion, and a distinction between measured geometry and graphic emphasis. No change to what an unmodified scene shows or dependency on a previous frame.

## Acceptance

A drawing reads the actual pose, a control that changes the acting and the view making the picture. Edit each independently and together. Show what follows and what stays put. Check a different view of the same motion, including two views together when available; a drawing that follows only the primary camera doesn't pass for the current view. Check attachment under inherited motion, lighting and foreground crossings, nearby shutter times and a frame rendered on its own. Show how an author requests it, what is unsupported, and what an edit costs. Avoid an obligatory extra pass for scenes without this drawing.

Judge rendered motion against strong controls on a character and a different procedural subject. Look for a change in what the film can express, not only for correct coordinates. Include a separate visual read. Verify the code on the branches that will actually meet. One focused architectural read once a shared design is settled; high whole-branch correctness review for the implementation. Record the evidence, surprises and remaining limits here or in linked ledgers.
