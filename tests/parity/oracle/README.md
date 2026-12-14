# The generated oracle (C3 V10)

A seeded sampler draws cases from a versioned grammar; each case is played by the pinned Manim CE 0.20.1 and
compiled by the SDK, and a comparator gives one row per case. Shrunk failures are committed as goldens; nothing in
a test imports Manim.

Layout (plan-v1's, as amended by C3 on 2026-12-13: the goldens live here, not in `tests/parity/goldens/`, whose
rule wants a generator of the same stem per golden):

- `grammar.py`: the grammar and its version, the sampler, the release spelling and the SDK spelling.
- `release.py`: the release recorder (pinned venv only, on the host). Its records hold no wall time, so the
  file's digest depends only on the cases and the release.
- `adapter.py`: the SDK side on a head's own `python/` tree (on the host): the `list` and `spans` adapters.
- `casetime.py`: both recorders' per-case timeout (a harness record, the worker going on) and their output
  file, renamed into place only once complete.
- `run.py`: the comparator, its `signature` of a row, the pipeline (its cached release bound to the cases by
  `release.jsonl.meta`), the acceptance of v1, the goldens' writer (which re-checks each golden's picked signature
  and refuses to write a byte holding a literal of the running host, such as `$HOME`, the checkout, the temp
  directory, `/Users/`, `/home/`, the user or the host name; `scrub`'s path regex only makes paths host-independent),
  and `replay`, the goldens' cases recorded fresh at a later head
  against their stored release records (a report).
- `shrink.py`: delta debugging that keeps the (row, message) signature a case was picked for.
- `pick.py`: one case per (row, message) signature from a rows file, the lowest seed of each, and the count per
  signature.
- `shapes.py`: the named cases (the seventeen shapes, stage C's five criticals) and their release checks.
- `hand.jsonl`: cases written by hand outside the sampler and the named shapes: a structural `Sequential` nested in a
  `Parallel` (`StructuralSeq`, the release's `Succession(group=Group())`), its subject absent at the inner play's
  begin, as a question beside s15's.
- `manifest.json`: the grammar version, the seeds run, the counts per row, the goldens.
- `goldens/oracle_<id>.json`: one shrunk failure each: its case, its release record and its row, the field
  `generator` naming `tests/parity/oracle/run.py`.
- `test_compare.py`: the comparator, the signature, the scrub, the goldens' writer and replay on hand-made records;
  `test_grammar.py`: the sampler's invariants over many seeds (a pin means one time on both sides and one both
  can meet; a play's reserved operands, a morph's subject and target and a map's group, are named by no other
  animation of the play nor by an animation group's `group=`, while other operands may be shared, as two
  `FadeOut(a)` in one play; one `.animate` per object per play; one key per keyed FadeTransform);
  `test_recorders.py`: the timeout and the output files. Run with
  `python3 -m pytest -q tests/parity/oracle/` (no Manim, no SDK).

## Triage: rows are candidates

Every `differs`, `failure` or refusal row is a candidate SDK disagreement, not a finding. Before filing one, check
that the case spells the same thing on both sides (`grammar.release_lines` and `grammar.sdk_text`: the same
objects, the same times, operands the release can share); a row a spelling made is a grammar defect, fixed in
`grammar.py` with a version bump. The tally (`pipeline`, `compare`) is a census of candidates at trunk; the goldens
with `replay` detect a change at a later head. Each printed tally and replay summary carries this note.
