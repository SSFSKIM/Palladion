# The updater bake: what baking costs a scene that traces today

An updater the tracer can follow becomes step clips in the package; one it cannot follow is run in
Python once per frame by the stepped bake (`python/palladion/animation/bake.py`) and played back
from its samples. The question this workload answers: if the tracer kept only what is provably
simple (updaters that follow a runtime input, and pure functions of time) and every other updater
went through the bake, what would those scenes cost to build, and which of them would the bake not
build at all? Each scene is in one of four classes under that narrowed list:

- **(a)** a recurrence on the object's own state: it moves to the bake, which serves it today;
- **(b-served)** a step that reads animated values, every read landing on an admitted row of the
  stage's read table (`docs/doperpowers/plans/2026-12-12-p1-c3-bake-y-stage.md`, section 2): it
  builds once the stage lands, and today's bake refuses it, as expected;
- **(b-refused)** a step with a read off that table: the narrowing would cost its author the scene;
- **(c)** a runtime-input follower or a pure function of time: it stays traced.

The workload measures, for each scene:

- the build-time cost, traced against forced through the bake: the Python compile (for the bake,
  `record`'s loop plus the playing compile) and `pld-ir build`, apart and together, with each
  package's size. The summary gives the median and worst of forced minus traced over class (a), in
  seconds and as a ratio; class (b-served) is timed against the stage once it lands;
- the scenes the bake refuses, with the refusal's code, which no timing row hides. A refusal of an
  (a) scene is a loss today; the (b-refused) list, with the read off the table, is the loss that
  goes to the owner if it is not empty.

A scene whose traced compile already bakes (the tracer refuses one of its updaters, so it stops at
`BAKE_NEEDS_RUNNER`) is listed as such: it is a bake scene today, not one that would change.

**Parity comes first.** A scene gets a timing row only when its two packages evaluate equal by
`pld-ir evaluate`: the same frame count, and every keyed node (every node, when the two node lists
have the same shape) at every frame with the same world matrix, inherited visibility and opacity,
geometry and properties (a node's own `visible` and `opacity` properties are compared apart from the
inherited values), bit for bit as the hex floats come out. A keyed node is identified by its IR id (which hashes
the parent's id and the key), so one key under two parents is two nodes and a keyed child of an
unkeyed group is compared; two siblings with one key cannot be told apart, and the scene is a build
failure. Reports and declarations name a node by its key path from the root, an unkeyed ancestor
as `{"index": i}`; a bare key in a declaration that names more than one compared node is refused
and the path is required, and one that names none matches nothing, so its frames are reported as
stale (a misspelled key does not stop the run). A difference outside the scene's declared
`NAMED_DIFFERENCES` makes the scene a parity failure, reported by node, property and frames; a
declared difference that does not occur on a frame it names is reported as stale. Timing a bake
that draws something else would compare two different scenes.

- `scenes/<name>.py` is one scene as data: `make()` returns a fresh `palladion.timeline.Scene`;
  `CLASS` is its class (`"a"`, `"b-served"`, `"b-refused"` or `"c"`, above); `Y_ROWS` names, for a
  (b) scene, the table rows its reads land on (row, state, phase, class) or the read off the table,
  and is empty otherwise; `CAUSES` (optional) lists named causes priced across classes, such as `"author override via
  super()"` (an author's override reaching a library method through `super()`, which the bake
  refuses today), counted in the summary's `by_cause` within each class; `SOURCE` is free text
  provenance; `NAMED_DIFFERENCES` lists the traced-against-baked differences allowed, each
  `{"key": <node key, or its key path from the root as a list when one key sits under several
  parents>, "property": <schema name, or world/inherited_visible/inherited_opacity/geometry>, "frames":
  [k, ...] or "a:b", "named": <the documented named difference: document and section>}`, empty
  unless a documented one applies.
- `measure.py` runs every scene (or those named): parity once, then the timed runs.

## Adding a translated scene

Translate the Manim scene faithfully, its updaters as written: the point is how the scene's own
updaters fare, so do not rewrite one into a form that traces or bakes better. Key every node a
difference could be reported on (`m.node.key = "..."`); keep the scene to the part that carries its
updaters. These scenes derive from the owner's public videos, so committing them is fine; never
copy a file of the reference set, and write no bucket or local path into a scene or its `SOURCE`.
Set `CLASS` and `Y_ROWS` by the allow-list's rule and the stage's table, not by what happens to
trace or bake today. A step that reads the scene's time inside a recurrence is (b-refused), with
`Y_ROWS = ["time(), no row"]`, until the table has a pinned row for that read.

Translate on the default frame clock, so the traced and baked rows compare the same scene, unless
that clock is what is being measured: the bake does not refuse a scene for `frame_clock="manim"` as
a whole, only a `Do` in one.

## Running it

`--check` builds and parity-checks every scene once, untimed and without the lock, and prints the
per-scene results and the summary:

    python3 perf/workloads/updater_bake/measure.py --pld-ir build/release/cpp/ir/pld-ir --check

Without `--check`, the script re-runs itself under the machine's measurement lock (`tools/measure`)
and times `--runs` runs (default 5; medians), traced and forced alternating within a run, with the
load average before and after. Inside the lock it first waits for the one-minute load to fall below
`--quiet-load` (default 4), up to `--quiet-wait` seconds (default 900; past that it exits 3 and times
nothing), and records the seconds waited. No pass or fail number on the timings; the exit status is
1 when a scene fails parity, fails to build or raises, or a timed recompile fails (the timed rows
are then withheld and the failure is in `summary.timed_failures`), and 2 when the `pld-ir` executable is
missing, with the full JSON printed either way. A refusal by the bake and a scene that already
bakes are findings, not failures. `test_measure.py` checks the parity function and the exit status on
synthetic `evaluate` output, with no `pld-ir`; it imports the SDK, so it runs under `tools/env`.

Each row also carries `calls_traced` and `calls_baked`: the author-Python calls a build makes (every
call into the scene's own file but `make`), counted once in the untimed pass under a profile hook,
which is the build-time cost's untimed proxy. In the recorded rows the bake makes frames + 1 calls
per updater (601 for the 10 s, 60 fps spin; 91 for the 3 s, 30 fps forms), and the traced build three
per updater (3 for each single-updater scene, 60 for the 20-updater `spin20_10s_60`).

## The scenes

The three seeds; four scaled scenes, three class (a) recurrences (`spin_10s_60`, `spin_60s_60`,
`spin20_10s_60`) and one class (c) follower (`follower_10s_60`), which give the loop's cost its
length and width; four of the updater forms the tracer admits (`form_*`), so the traced and baked
rows compare the same scene; `compile_heavy`, a large scene (200 still circles) with one updater: in
its recorded row the forced compile is 262 ms, of which `record` (a compile and the loop) is 235 ms,
against 52 ms for the traced compile, a split the harness does not break down further; and
`calcab_s01_hook` and `calcab_s12_payoff`, reduced translations of the two distinct scenes the
tracer takes whole in the held4 census (each also has a patch copy). Neither builds by either path
yet: `become` waits on the floor's `Baked.redraw_paths`, and S12's opacity branches on an animated
value; they are listed with their codes until they build.

## The node guard's inactive cost

`guard_inactive.py` times two trees against each other with no stepped call active: the per-call
cost of the node reads and writes the guard sits on, two method-level reads, and the plain compile
of every scene here that compiles on both trees, in fresh processes, A then B, round after round.
Each case reports both trees' medians, the same-tree spread and the difference; the guard's cost
counts as unmeasurable where the difference stays within the spread. The timed part takes the
measurement lock and waits for the same quiet load. It stops, timing nothing, when no scene compiles on
both trees, and it discards a sample whose timed compile did not build exactly the selected scenes:

    python3 perf/workloads/updater_bake/guard_inactive.py --a <base checkout> --b <change checkout> --rounds 10 [--check]

## Recorded rows and the commits they ran

The workload was built on `c3/v5-updater-bake` and lands here at that branch's `ca368d060`. The recorded rows cite the
commit each ran, under `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-m1-runs/`:

- `window-2026-12-14/row1-updater-bake.json`: the bake's build cost, at `5df275f71` (the M1 stepped-bake page,
  section 8). Its scenes are this directory's, except `form_no_dt_shift.py`, whose named difference here adds why
  neither path is Manim's static wait.
- `window-2026-12-14/manim-percall/`: Manim's own cost per updater call on the class (a) scenes, translated.
- `window-2026-12-15/`: the per-call rows of the bake speed page on `spin20_10s_60.py`, copied there from `0de4a0d65`.
  The scene is unchanged since.
