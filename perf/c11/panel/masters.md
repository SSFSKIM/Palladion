# Can the scene benchmark represent full chapter deliveries?

This audit covers existing Manim chapter files, **not** Palladion
timings. Its two questions concern compressed payload volume and real
revision scope. It cannot infer draw cost, lossless reuse, picture
quality or speed from an H.264 file.

## Selection and predictions before collection

Use all numbered development chapters in the local index marked
platform-public by the ledger, math (calculus AB/BC, linear algebra,
real analysis) and science (AP Physics 1/2 and Chemistry). Exclude
the entire AMC 10 series and A1 projects. Use the local artifact named
by the last judge event, retaining escalations separately; publication
does not prove the served copy still matches. Never choose a repair
merely because that directory exists. Pair a judged repair with
the original in that workspace, not with every prior attempt. These
are production revisions, not a sample of future interactive edits.

- Predict total **compressed video packet bytes** from positions at
  the pooled rate of the published math chapters with earlier scene
  coverage (membership by project in [the census](population.jsonl)).
  Test on the published math chapters outside that set and separately
  on physics 1, physics 2 and chemistry. Report signed total error and
  chapter-mean absolute relative error per series, not per frame.
  Compare the observed maximum over any 30 adjacent display positions
  to the within-chapter average per 30. That is a local burst, not
  wall-clock I/O, network throughput or exact one-second demand.
- Match whole keyframe groups in order, maximizing reused positions
  without repeating a group. Compare to requiring the same position.
  Report both counts, and the chapter median. Test whether a change
  of duration is enough to explain their difference. Keep AAC separate.
- Validate the group diagnostic against decoded video on one repair
  per available series: lowest SHA-256 of `c11-master-check-v1/PROJECT`
  among pairs, before seeing matches. Test every reported match,
  and separately count same-position decoded matches not captured by
  the group rule. Do not treat a successful small validation as proof
  on all files.
