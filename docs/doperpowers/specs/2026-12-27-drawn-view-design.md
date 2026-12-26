# Editable drawing from moving forms — engine pilot

[Program root](2026-12-05-palladion-design.md), H1–H3, P1 / PC. The owner approved this trial on 2026-12-27. [The CPU study and design reasoning](../ledgers/2026-12-27-feature-curves.md) are its starting point, not evidence that it works in Palladion.

## Purpose

Direct a drawing **from** the performance. The same movement can support different ink and shapes of light, still attached to the intended feature after a camera or pose edit. A feature is a part of the drawing the artist can name, like the far cheek, not necessarily the same points on the model from frame to frame. A highlight can leave that cheek and appear as two other strokes on the profile. Test whether this opens meaningfully better pictures or more control than painting the material or drawing key poses. The goal is not a new default look.

## Progress

- [x] Outside-engine probes and approval to run the pilot.
- [ ] Moving comparisons in the engine, revision and independent reading.

## Roadmap

- Try the geometry and line paths already in the engine. The 52nd integration includes ordered lines over sampled tables. Start with a declared camera and a build-time calculation, on the same motion as the subject. Establish how much can be expressed through that alone. A precomputed picture passed off as engine drawing would not answer the question.
- Probe on two unlike subjects. An acting figure turns behind a hand: is the drawing intentional at the hand, in profile and in the change between them? A machine in section has an opening that closes in projection: can another author use the same idea without facial landmarks? Compare moving pictures before deciding what to keep.
- If a limit remains, bring the picture, the smallest missing capability and the cost of widening it back to the owner. **No change to public scene format, defaults or phase gates** in this pilot. No new production interface is approved here.

Provisional: keep a coordinate in the author's space before visibility cuts the stroke, and distinct rows for distinct branches even within a shutter, so no line sweeps from cheek to nose. The attachment can be hidden while the mark lies on the background; a foreground object still has to hide the mark. A fixed number of rows can hold gaps. A shot with unbounded topology changes, transparent occluders or secondary views may need more. A table that reads the scene camera is not a table that knows the view looking at it: do not share view-dependent work across different cameras.

## Acceptance & verification

Report an experiment, including negative results. Show moving **Palladion** pictures with and without the intervention, compare a strong material treatment and drawings by pose on the performance, and say what differs between arms. Change the framing or lens; revise a stroke and a patch of shade without reauthoring the motion. Examine visibility, crawling, pops, and transfer between parts, including adjacent frames. Compare isolated frames to the sequence and record the cost of repainting separately from new geometry. Give the pinned build, reproduction entry points, machine class, limitations, and an independent visual read. These samples probe distinct risks, not all styles or forms. If code is proposed to land, one focused architectural review and a medium whole-branch code review before integration; experimental scene scripts and results alone do not change the engine.
