# Private transport studies

CPU-only numerical and work-count experiments, not engine changes. Each
source pin below is local. Run from the assigned isolated checkout root
only, one invocation at a time:

```sh
bash docs/doperpowers/ledgers/2026-12-17-light-flux/run.sh JOB
```

The driver assumes the authorized eng3 guest lane and its preflight.
It does not reserve that lane. Use the exact pins for the outputs. In
particular, the original pairing, visibility and storage layouts differ
from the latest version. Failure jobs are deliberate mutations, not
alternate performance arms.

- [Area lighting and mirror paths](NOTES.md). Establish the cost of
  recovering a moving mesh's visible aperture. Separate the screen
  before enumerating shadow crossings. For an oblique glossy reflection,
  correct the displacement of the lobe, not only its amplitude. Include
  both legs of a reflected shadow. A compact record that survives
  ordinary relighting can still erase a moving glint.
- [Layered W-3d transmission](SHEETS.md). For constant attenuation per
  sheet, preserve crossing **counts**. Verify the finite estimator against
  all hits, then compare two distinct quality experiments: use an
  integrated mean count to correct a point estimate, or retain a
  distribution of simultaneous counts over the light. Neither the
  product of means nor a global polynomial survives all tested cases.
- [One diffuse bounce](BOUNCE.md). Test whether the light-facing
  aperture of a reflector survives edits at the receiver, and whether
  retaining an averaged value loses the overlap that matters.

**Transfer limits.** All tracks are prescribed primary samples on a
plane. These tests do not solve camera coverage, shutter integration,
arbitrary light/receiver geometry, smooth opacity across a triangle,
or general global illumination. No processed video, GPU timing or
throughput claim. The experiments that preserve a discrete estimator
are labelled separately from those that change the integral, fit,
precision, sample locations or arithmetic. Nothing selects a cheaper
output on eviction. The numerical work suggests experiments, not a
preset, cache contract or production renderer.
