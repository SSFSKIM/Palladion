# P2: refusal classes of the real SDK, admitted and measured against Manim CE 0.20.1

This is the real-SDK half of C3 V10's visibility measurement. The bar is root `I1`'s tolerance:
1 px at 1080p on exactly-defined values (135 px per unit at a frame height of 8, so 0.0074 units),
and visual equivalence for everything else.

The SDK is at main `b60c79f4b2afe792c97d384d2b0f03a6495f7ad6`; the runs are on the CPU build machine.

## Method

- **Taxonomy** (`classes.json`): every raise statement under `python/palladion/`, tests excluded,
  grouped by `file::function qualname::exception type[code | admission clause]`. Each site carries:
  - its admit form, or null with a reason;
  - the engine's registry codes of severity error, as `engine::pld-ir build::<CODE>`.

  A case's class comes from its exception, never from the message text:
  - the innermost traceback frame inside palladion, with its line normalised to the raise
    statement's first line;
  - the exception object's type, code and clause.

  A case counts as refused only where that frame is a raise statement; any other exception is an
  error. Verdicts are given per family (V10's mapping, `admit.family`).
- **Census** (`harness/census.py`): every case of each population is built the way the runner
  builds it (`to_wire(for_build=True)`, then `pld-ir build`).
  - A bake scene, which the runner's single run refuses with `BAKE_NEEDS_RUNNER`, is noted along
    with its cause. It is then built by both builder runs in one process, the route the bake tests
    take.
- **Admit switch** (`harness/switch.py`): a measurement switch kept in the harness. No SDK file
  changes.
  - At a class's raise sites the guard takes the path it protects: a line jump past the guard's
    block (or into its else branch), a jump to the enclosing loop's header, or a return of None
    from a function that the raise ends.
  - Every bypass is logged with the case.
  - A further refusal of the same family is admitted too, up to 6 rounds. Whatever stands after that
    is recorded as the case's result.
- **Values** (`harness/admit.py`): per frame, against the release's own records.
  - Grid: the x-centre of the written object and of `y`.
  - Updater-calls golden: per watched object, centre, width, height and whether it is drawn; the
    style columns are reported apart.
  - Oracle: presence and paint order per frame, plus each named object's box per frame.
    `harness/release_geo.py` is the oracle's release recorder with boxes added, run under the
    pinned Manim.
  - Scene-list goldens: presence and order at play boundaries only, since their records hold no
    geometry.
  - Each reader also records the signed SDK-minus-release x offset.
