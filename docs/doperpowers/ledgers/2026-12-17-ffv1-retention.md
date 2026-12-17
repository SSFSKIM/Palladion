# Which compressed histories must remain live?

Follow-up to [phase transport](2026-12-17-ffv1-lag.md) and the
automatic chooser at `0302f64d3:cpp/media/tests/sparse/CHOOSE.md`.
No codec or renderer in this model. The question is **whether the
next proof can still use the same source**, not whether two hints
imply two equal pictures. Only the producer's proof can authorize
a clean or sparse part.

## Exact online retirement

An opening hint is a sequence of up to 16 visible-draw hashes. Score a
candidate by counting equal entries at corresponding indices, ignoring
indices absent from either sequence. Ties go to the most recent of
the preceding four six-picture parts. Only the winner gets a proof
attempt. Failure forces a complete dense part, not a second choice.

When the new hint arrives, every older hint that is its **prefix**
(including equal or empty) can be retired **after the current use**.
Every match such an old hint can earn against any future query is
also counted for the newer one. Ties favor the newer one and it stays
in range at least as long. If the newer hint is itself retired, prefix
inclusion is transitive. Expiry of the oldest slot is independent.
The current opening can still need the very source it supersedes.
No future frame descriptions, extra producer evaluation or new
hashes are needed. A score equal to the old hint length detects the
condition in the existing comparison.

Conversely, take a surviving hint H as the next query. H achieves the
maximum possible score, its length. A newer hint tying it must contain
H as a prefix, contrary to survival. Older ties cannot win. Thus each
survivor can be the next proposal absent further restrictions on future
hints. This is a tight set of *possible choices*, not a lower bound on
unique compressed allocations or successful proofs. A chooser with a
second attempt on failure could need even the dominated hints.

## Accounting under a smaller budget

`46ebd4e9c:cpp/media/tests/delivery/retention.py` models the exact
per-cut proposed and used distances in parts, active slice count,
prefix retirement mask, immediate-repeat bits and equality of the
ordered predecessor shape. Keep the score, witness and support charges
of the original route. This is a packet budget, not a limit on book
memory. A missing packet **cannot** select a different sparse mask.
Force dense before starting the whole cut. The successor remains a
complete description of the same colour output. The projection relies
on dense and sparse successors being interchangeable for future proofs;
it is not a rerun of the altered producer.

* Count complete retained sets of six phase packets at each opening.
  Each dense or sparse interval creates a new set. Clean copies logically
  independent descriptors sharing the source's compressed storage.
  The alias group is a bit mask of one to four ages. Expire ages
  individually, freeing backing only at the last retirement. Charge
  neither accidental equality across fresh encodes nor deduplication
  of sparse packet fragments. The final partial cut isn't a later donor.
* For a 225-slice grid, charge 36 cells per active ordinal per position
  for codec input, 8,100 cells on full fallback. Stage immediate holds
  only on equal effective shapes. A hold within a cut always has the
  same shape; at its opening use the recorded equality for two admitted
  masks. Two full arms now match even if one had to fall back. A sparse
  arm after a forced full arm cannot rely on the original equality bit.
  A clean interval stages nothing and does not preserve an older hold.
* After prefix and age retirement, compare keeping the newest
  representatives to protecting existing backing until expiry (discard
  a new set if no space). There is no eviction choice on a clean hit
  without new backing. Both know only the past and present.
* For a hindsight bound, keep the lexicographically least total of
  staged cells, codec cells, and lost admissions per state. State =
  disjoint live alias masks and whether the last cut ran full. Try
  both accepting an available proved source and refusing it for dense,
  then every subset fitting the budget. State is sufficient because
  the next proposal, successful mask and hold relation are fixed by
  the trace. This is an offline optimum for these transitions only:
  no reload, alternative donor, partial phase storage, changed key
  interval, new hold strategy or proof elimination.

A budget of four sets is **not** four frames, nor does counting sets
bound bytes. A byte-capped implementation would need actual backing
sizes and admission or eviction checks, and must charge partial
in-progress results, mux and encoder buffers separately. A live donor
must survive its last read even if a budget denies admission to its
replacement. Dropping the new payload from retention cannot drop it
from the current output. Compressed reads, writes and closed checks
are not removed by this study.
