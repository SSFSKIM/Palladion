# The updater bake: what baking costs a scene that traces today

An updater the tracer can follow becomes step clips in the package; one it cannot follow is run in
Python once per frame by the stepped bake (`python/palladion/animation/bake.py`) and played back
from its samples. The question this workload answers: if the tracer kept only what is provably
simple (updaters that follow a runtime input, and pure functions of time) and every other updater
went through the bake, what would those scenes cost to build, and which of them would the bake not
build at all? It measures both for each scene that would lose its tracing:

- the build-time cost, traced against forced through the bake: the Python compile (for the bake,
  `record`'s loop plus the playing compile) and `pld-ir build`, apart and together, with each
  package's size; the summary gives the median and worst of forced minus traced, in seconds and as
  a ratio;
- the scenes the bake refuses, with the refusal's code (`TIME_VARYING_READ`, `BAKE_MAKES_MOBJECT`,
  ...), which no timing row hides.

A scene whose traced compile already bakes (the tracer refuses one of its updaters, so it stops at
`BAKE_NEEDS_RUNNER`) is listed as such: it is a bake scene today, not one that would change.

**Parity comes first.** A scene gets a timing row only when its two packages evaluate equal by
`pld-ir evaluate`: the same frame count, and every keyed node (every node, when the two node lists
have the same shape) at every frame with the same world matrix, visibility, opacity, geometry and
properties, bit for bit as the hex floats come out. A difference outside the scene's declared
`NAMED_DIFFERENCES` makes the scene a parity failure, reported by node, property and frames; a
declared difference that does not occur on a frame it names is reported as stale. Timing a bake
that draws something else would compare two different scenes.

- `scenes/<name>.py` is one scene as data: `make()` returns a fresh `palladion.timeline.Scene`;
  `KEPT_TRACED` says whether the narrowed allow-list would keep it traced (only scenes with
  `False` enter the summary; the others are still built, checked and listed); `SOURCE` is free
  text provenance; `NAMED_DIFFERENCES` lists the traced-against-baked differences allowed, each
  `{"key": <node key>, "property": <schema name, or world/visible/opacity/geometry>, "frames":
  [k, ...] or "a:b", "named": <the documented named difference: document and section>}`, empty
  unless a documented one applies.
- `measure.py` runs every scene (or those named): parity once, then the timed runs.

## Adding a translated scene

Translate the Manim scene faithfully, its updaters as written: the point is how the scene's own
updaters fare, so do not rewrite one into a form that traces or bakes better. Key every node a
difference could be reported on (`m.node.key = "..."`); keep the scene to the part that carries its
updaters. These scenes derive from the owner's public videos, so committing them is fine; never
copy a file of the reference set, and write no bucket or local path into a scene or its `SOURCE`.
Set `KEPT_TRACED` by the allow-list's rule, not by what happens to trace.

The bake runs only on the default frame clock: a scene built with `frame_clock="manim"` is refused
by it as a whole, so translate on the default clock unless that clock is what is being measured.

## Running it

`--check` builds and parity-checks every scene once, untimed and without the lock, and prints the
per-scene results and the summary:

    python3 perf/workloads/updater_bake/measure.py --pld-ir build/release/cpp/ir/pld-ir --check

Without `--check`, the script re-runs itself under the machine's measurement lock (`tools/measure`)
and times `--runs` runs (default 5; medians), traced and forced alternating within a run, with the
load average before and after. No pass or fail number.

No rows are recorded yet.
