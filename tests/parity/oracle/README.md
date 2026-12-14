# The generated oracle (C3 V10)

A seeded sampler draws cases from a versioned grammar; each case is played by the pinned Manim CE 0.20.1 and
compiled by the SDK, and a comparator gives one row per case. Shrunk failures are committed as goldens; nothing in
a test imports Manim.

Layout (plan-v1's, as amended by C3 on 2026-12-13: the goldens live here, not in `tests/parity/goldens/`, whose
rule wants a generator of the same stem per golden):

- `grammar.py`: the grammar and its version, the sampler, the release spelling and the SDK spelling.
- `release.py`: the release recorder (pinned venv only, on the host).
- `adapter.py`: the SDK side on a head's own `python/` tree (on the host): the `list` and `spans` adapters.
- `run.py`: the comparator, the pipeline, the acceptance of v1, and the goldens' writer.
- `shrink.py`: delta debugging that keeps a row's mismatch kind.
- `pick.py`: one case per (row, message) key from a rows file, the lowest seed of each, and the count per key.
- `shapes.py`: the named cases (the seventeen shapes, stage C's five criticals) and their release checks.
- `hand.jsonl`: cases written by hand outside the sampler and the named shapes: a structural `Sequential` nested in a
  `Parallel` (`StructuralSeq`, the release's `Succession(group=Group())`), its subject absent at the inner play's
  begin, as a question beside s15's.
- `manifest.json`: the grammar version, the seeds run, the counts per row, the goldens.
- `goldens/oracle_<id>.json`: one shrunk failure each: its case, its release record and its row, the field
  `generator` naming `tests/parity/oracle/run.py`.
- `test_compare.py`: the comparator on hand-made records.
