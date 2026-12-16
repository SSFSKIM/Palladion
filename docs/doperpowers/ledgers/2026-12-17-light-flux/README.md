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

**What I would carry forward.** First validate the finite shadow estimator,
not a new shading default. On an indexed, rigidly moving, consistently
attenuating sheet the engine could preserve the full count along each
requested direction while doing visibility work on projected edges.
The relevant comparison is against a batched fresh traversal as well as
individual rays. Include initial pairing, projection, binning, memory
limits and irregular receivers; these CPU probes do not provide that
last case. Original indices plus a position check on boundary edges
were enough to remove the most expensive false silhouettes here.

Where a different estimator is deliberate, the integrated count is the
smallest extra state worth taking first: one scalar per sheet and site
plus reachable count spacing, with the sample residual retained. For
the highest quality, integrate the actual joint aperture. Retain low
moments only where the response is smooth; a narrow peak needs its own
integral. Both the bias of that integral and the cost of finding it
matter. A better held image is not enough if a changing light switches
between approximations and creates temporal noise.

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
