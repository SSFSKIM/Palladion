# Editable drawing from moving forms — engine pilot

[Program root](2026-12-05-palladion-design.md), H1–H3, P1 / PC. The owner approved this trial on 2026-12-27. [The CPU study and design reasoning](../ledgers/2026-12-27-feature-curves.md) are its starting point, not evidence that it works in Palladion.

## Purpose

Direct a drawing **from** the performance. The same movement can support different ink and shapes of light, still attached to the intended feature after a camera or pose edit. A feature is a part of the drawing the artist can name, like the far cheek, not necessarily the same points on the model from frame to frame. A highlight can leave that cheek and appear as two other strokes on the profile. Test whether this opens meaningfully better pictures or more control than painting the material or drawing key poses. The goal is not a new default look.

## Progress

- [x] Outside-engine probes and approval to run the pilot.
- [x] Moving comparisons in the engine, revision and independent reading.

## Roadmap

- Try the geometry and line paths already in the engine. The 52nd integration includes ordered lines over sampled tables. Start with a declared camera and a build-time calculation, on the same motion as the subject. Establish how much can be expressed through that alone. A precomputed picture passed off as engine drawing would not answer the question.
- Probe on two unlike subjects. An acting figure turns behind a hand: is the drawing intentional at the hand, in profile and in the change between them? A machine in section has an opening that closes in projection: can another author use the same idea without facial landmarks? Compare moving pictures before deciding what to keep.
- If a limit remains, bring the picture, the smallest missing capability and the cost of widening it back to the owner. **No change to public scene format, defaults or phase gates** in this pilot. No new production interface is approved here.

Provisional: keep a coordinate in the author's space before visibility cuts the stroke, and distinct rows for distinct branches even within a shutter, so no line sweeps from cheek to nose. The attachment can be hidden while the mark lies on the background; a foreground object still has to hide the mark. A fixed number of rows can hold gaps. A shot with unbounded topology changes, transparent occluders or secondary views may need more. A table that reads the scene camera is not a table that knows the view looking at it: do not share view-dependent work across different cameras.

## Acceptance & verification

Report an experiment, including negative results. Show moving **Palladion** pictures with and without the intervention, compare a strong material treatment and drawings by pose on the performance, and say what differs between arms. Change the framing or lens; revise a stroke and a patch of shade without reauthoring the motion. Examine visibility, crawling, pops, and transfer between parts, including adjacent frames. Compare isolated frames to the sequence and record the cost of repainting separately from new geometry. Give the pinned build, reproduction entry points, machine class, limitations, and an independent visual read. These samples probe distinct risks, not all styles or forms. If code is proposed to land, one focused architectural review and a medium whole-branch code review before integration; experimental scene scripts and results alone do not change the engine.

## Outcomes & Retrospective

**Let an artist replace a feature, not just outline it.** Two scene authors shared a way to send lines to the engine, not a way to find them. What transferred was a name the artist could revise, a coordinate that survived temporary hiding, and separate pieces for competing interpretations of the shape. On one object the drawing *explains* the geometry. On another it has to be allowed to *disagree* with the geometry.

### The opening in a moving machine

Three rotating valves in a cutaway. The material picture already shows the metal well. The drawing distinguishes the cut, the wall of the bore and daylight through it. The perimeter of that daylight belongs to several different rims as they move. It contracts to nothing without a line jumping across the hole (watch frames 23–38). A different direction and colour of ruling inside the bore made rotation much easier to follow. The hidden dashes sometimes compete with the hatching. At 58° instead of 27°, moving closer, the openings close at different times; the author changed neither the drawing nor the motion for that view. An independent read of the comparison strips rated this the strongest result.

I initially thought the machine needed a second model to decide what was hidden. **Removing it changed very little.** With the extra analytic distance tests disabled, ordinary depth, small offsets and the calculation of each opening from its rims were still in place. All eleven sampled frames changed, but they were hard to tell apart side by side. In compressed JPEG inspections, 368–399 of 921,600 pixels per pair changed by more than 32/255 in any channel. That's a scale indication, not an accuracy test. This weakens the case for a new visibility pass. It doesn't make arbitrary cuts easy: the author knew the circular ports and arranged the section to avoid more complicated intersections.

### A turn, a hand, a blink

- Same performance and lighting, with and without the drawing. We chose 125 heights on the resting face and found projected extremes along those sections of the posed triangles. One set of marks fades as the edges of the nose, lips and chin take over. The fingers break the lit contour into pieces and it rejoins (18–33); no obvious restart or sweep across the hand. Repaint changes its width and colour and the shape of the cheek shade. At 31° instead of 19° and closer, the same recipe follows the framing. Neither change requires new acting.
- The first shade broke into holes. Our independent triangulation connected outer skin to inner folds. Keeping the outer skin triangles removed the breakup (an approximate depth probe found 358 points at or below the skin at frame 30 before, none after). The result still looked pasted on. Painting on the receiving material in a moving head frame was more flexible, but the hard purple shape and bright slash read as a bruise and scratch. These were authoring failures, not evidence of wrong depth in the renderer.
- A separate author drew the beat by pose using interpolated drawings and masks. Timing and action are comparable, not the staging, light, exact motion or artwork. A flat zoom is cheap there; another perspective calls for new art. Among the first treatments the reviewer preferred that performance and especially its blink: in the shaded 3D version, the pupil narrows to a slit and the closed eyelid breaks up (42–49). More contour work won't repair a lid.
- The clearest improvement came from **replacing** the eyes. Hide the old lashes and draw a single lid, iris and catchlight across the skin and eyeball in a view-facing frame attached to the moving head. Use the blink beat to animate a new aperture, not a tracing of the mesh. Change the light around it and take out the slash. A second independent read of the first replacement found the gaze clearer but the eye in a pale oval, the blink abrupt and the brow and cheek too still. This is a change in acting and light, not a fix for the asset's eyelids or a controlled test of lines alone.

### What it cost and what was checked

Pinned 52nd integration candidate `9cfddfdc8f8664d2699f7b8ead9dadc58ba4f28d`, Linux release, Vulkan on NVIDIA L4. 84 frames at 24 fps, 1280×720, four shutter samples over 150°. Raw frame digests matched uncached isolated renders of the same packages: machine 35, drawn pose 32, surface-bound patch 30, painted cheek with lines 24, redrawn eye 44. These are spot checks, not backend parity or proof of temporal coherence. A **different** machine build storing distances as float32 matched the earlier film on 10/11 checked frames (not frame 0); don't conflate that revision with random access in one package.

At 48 Hz, 169 instants, the sampled rows carried 9 paths / 1,125 points on the figure and 782 / 26,599 on the machine. One build of the figure with the painted cheek took 15.1 s, repaint reusing poses 5.9 s including about 1.4 s to find the paths again. With a new cache in the machine script the drawing calculation took 63.8 s, repaint reusing distances 16.1 s, and the original treatment without those distance tests 10.0 s. These build times on shared hardware are not benchmarks. Rendering wasn't free either: the original machine's 84 frames took 82 s with lines versus 16 s without in one shared run. This comparison includes renderer startup under different cache conditions; profile before attributing the difference.

Local study `~/.local/share/palladion-visual-3c39236b/pilot/` (includes private artwork; not a repository fixture): `README.md` maps the comparisons to source. For the first replacement use `eye1.slang` in place of `final/paint.slang` in a copy. Entry points are `scene.py` in `machine`, `shape`, `drawn`, `final`; the first two take `ARM=base|ink|repaint` and `WIDE=0|1`. The engine renders the geometry, ink and painted surfaces, not input frames. The clips are compressed for inspection; the private scripts are not an SDK.

### Next experiment, not a contract

Test one **drawing driven by evaluated scene data** as a client of [data made from data](2026-12-25-data-from-data.md), not a new outline renderer. Let an artist's rule read a named region's posed points, performance controls and the particular view at the requested shutter time. Let its result drive both existing lines and filled artwork. An artist could replace an expression or change the shape of a light; an illustrator could emphasize an intersection or a moving boundary in a scientific figure. Keep the measured curve available separately from artistic displacement.

Today the figure script samples a second evaluation of the acting, and the valve script shares formulas but solves the opening itself. Both bake for one camera. A few stable rows with gaps work here, not for arbitrary births and splits. Posed points alone also don't give [cut faces](2026-12-24-solids-cut-open.md). Don't assume the renderer owns an explicit post-cut mesh. First try the posed surface and the actual cutter description; don't require every render to extract boundaries.

A useful test: a hand's shadow leaves the eyes, and the lids, brows and cheeks answer as one drawing. Delay the reveal; the performance should still read without repainting. Give a second asset the same treatment in two simultaneous views, change one lens, then recolour the shade without rebuilding motion. Look for drift, false connections, the wrong drawing in the other view, and unnecessary recalculation. Taxing every scene, depending on previously rendered frames or silently baking the primary camera into secondary views would defeat the purpose. No format, default, gate or engine implementation changed here.
