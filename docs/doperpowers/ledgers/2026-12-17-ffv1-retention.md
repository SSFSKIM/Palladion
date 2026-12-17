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

## Reproduction and controls

Use `d9c02a0eb:cpp/media/tests/sparse/schedule.csv` (Git blob
`95bd661dedfb79cc7347b638584908dbaf77cbbb`) as the disposable input
`cpp/media/tests/delivery/schedule.csv` to the serial guest probe
`nice -n18 bash cpp/media/tests/delivery/probe.sh --retention`.
No other input files. The 485 rows export the advisor's independently
checked automatic route, not pictures, compressed sizes or synthetic
substitutes for payloads. Distances are in parts. Illustration is the
60 Hz producer only, outside the 30 Hz packet fixture.

This CSV replays one frozen result. For its input identities see
`39794df1d:perf/c11/pq_incremental/description_inputs.tsv` and the
corresponding ordered keys, as used by the Worker comparisons. A
historical package needs a reader built for its schema. For a new
schema or changed text layout, build **both** packages from scripts
with matching tools and regenerate keys, proofs, schedules and dense
picture truth together. A matching archived file hash identifies the
old input; it cannot authorize its masks on the new pair.

The dominance check compares all possible next winners with the
retained set for every length-four history over seven signatures
(empty and all one- or two-element binary sequences). The small
budget oracle independently enumerates voluntary dense substitutions
and spans each aliased packet set to its last use. It prices staging
one position at a time using explicit shape labels. In particular
three successive 17-slice cuts have shapes A, A, H. The opening holds
of the latter two cost 0 and 612 cells respectively, even though the
widths are equal. Check all budgets from zero through four against
this independent enumeration; on the films check dense staged cells,
automatic staged cells, codec cells and the availability of every
proposal with and without retirement.

## Results

The assigned single serial CPU guest at `4dc07ca05` (analyzer
unchanged from `46ebd4e9c`) passed all controls, including 2,401
four-hint histories and the 485 real openings. Four-set retirement
preserved every proposal and reproduced 6,607,548 staged and
6,861,456 codec cells across 2,909 positions. Compare 17,536,500 and
23,562,900 with only immediate full-frame staging. Those differences
are benefits of the original sparse route, **not** of retirement.

| At openings, summed over the shot | Logical before | Unique before | Logical after | Unique after | Peak unique before / after |
|---|---:|---:|---:|---:|---:|
| Physics (185) | 730 | 730 | 730 | 730 | 4 / 4 |
| Illustration (60) | 230 | 206 | 179 | 179 | 4 / 4 |
| Recap (240) | 950 | 689 | 254 | 254 | 4 / 4 |

Each unit represents six phase slots. With retirement the recap has
one prior set at 232 openings, but still four at three. Reducing 689
to 254 distinct set observations does **not** imply the same ratio of
bytes, especially if clean copies are smaller. Physics keeps every
set. Its proved uses were all at distance four.

Below, staged cells / previously admitted parts lost. All caps count
distinct backing sets, not a FIFO horizon. The hindsight column allows
deliberate dense substitution, not just eviction. The other two take
every available success.

| Input | Cap | Newest | Protect incumbent | Hindsight |
|---|---:|---:|---:|---:|
| Physics | 1 | 8,934,300 / 123 | 7,573,716 / 93 | 7,373,700 / 88 |
| Physics | 2 | 8,934,300 / 123 | 6,228,036 / 63 | 6,009,876 / 58 |
| Physics | 3 | 8,934,300 / 123 | 4,826,412 / 32 | 4,656,636 / 28 |
| Physics | 4 | 3,396,060 / 0 | 3,396,060 / 0 | 3,396,060 / 0 |
| Illustration | 1–4 | 2,028,492 / 0 | 2,028,492 / 0 | 2,020,392 / 4 |
| Recap | 1 | 1,182,996 / 0 | 1,402,920 / 6 | 1,182,996 / 0 |
| Recap | 2 | 1,182,996 / 0 | 1,276,308 / 2 | 1,182,996 / 0 |
| Recap | 3 | 1,182,996 / 0 | 1,229,436 / 1 | 1,182,996 / 0 |
| Recap | 4 | 1,182,996 / 0 | 1,182,996 / 0 | 1,182,996 / 0 |

The illustration hindsight minimum saves 8,100 staged cells, but
codec cells rise from 2,074,464 to 2,268,864 (+24 full inputs).
It spends four clean parts maintaining dense staging. That's a reason
to keep codec cells separate, not a recommendation to do it.

**Keep the four-set envelope.** Retire dominated descriptors without
changing the source or falling back. Neither dropping all but the
newest nor protecting incumbents is a general replacement for the
fourth slot. If the available bytes truly force a lower cap, protecting
incumbents salvages much of the periodic case at a measurable cost to
nearby reuse. Price that on real packets before picking a policy.
No wall-clock, allocator or actual memory saving is claimed here.

## Transport alternatives

`cac78ff72:cpp/media/tests/sparse/{lag,packet_bank}.{c,h}` retains
the original API and its defaults. Two independent additions:

* Call `pq_lag_direct` once after creation, before sending pictures,
  to join each sparse result into a new refcounted packet and move
  that reference into the ring. The control joins into a reusable bank
  allocation, releases the target, then allocates a new packet and
  copies the entire result a second time. The new destination must be
  independent even for an apparently unshared seed: old slices remain
  inputs until the join finishes. At maximum distance the target is
  the source. A newer clean alias of that very storage may also exist.
* Optional `pq_lag_retire(job,first,mask,&live)` after the last
  packet of a cut; first is the cut's initial position, bit d−1 refers
  to the part d cuts **before first**, not before the next opening.
  Use zero for observation without retirement. Check the slot's
  absolute origin before dropping: the oldest set normally contains
  new packets now. On a short tail it can contain both generations.
  A future request for a dropped source aborts the candidate; the
  producer, not the codec, must establish eligibility. Keep an archival
  edit book or another consumer's lease separately.

The `--retire` factorial control uses 225 slices, 46 slots and four
sets, with one all-dense reference per layout. All arms use the same
35-position schedule: A, clean alias B of A, 25 changes against A,
17 against that result, 46 against A in its oldest slot, then five
clean pictures from B, also in its oldest slot. The retirement arm
releases the 25-change set after its last use, the 17-change set on
the next cut, then all predecessors at the tail. Set the expired d=4
bit on both final cuts. This is a deliberately supplied lifetime
plan, not a measured hint trace. Compare with the independently
generated full-grid raw pattern, closed packet sequence and dual
decode checks. Include a premature retirement call and a structurally
valid but destructive mask that a later request must reject.

`workspace_peak` measures distinct ring AVBufferRef sizes plus the
bank's retained assembly capacity and any additional direct packet
while both old and new are live. It counts the state before replacing
the old packet as well as after. It does not include allocator growth
overlap within realloc, codec-internal buffers, grouped encoder
packets, raw staging, output clusters, mux references or verification.
The driver independently reconstructs the peak with the pinned 64
padding bytes per directly allocated packet. Retention stats are
after the cut, not a substitute for the overlap peak.

### Factorial results

Assigned serial single-TU CPU guest, `nice -n18 bash
cpp/media/tests/delivery/probe.sh --retire`, `cac78ff72` via
`0ba4d55e0` (ledger only). **All eight closed candidates passed**
the ordered packet check and the continuous and independent tight
picture checks, including alpha. No engine, GPU, prior export or timer.

| Layout | Join | Retire | Bank→ring copy bytes | Peak unique ring | Peak ring + join | Unique after cut at 24 | Unique after tail |
|---|---|---|---:|---:|---:|---:|---:|
| NV12 | Copy | No | 20,406,605 | 26,852,233 | 28,043,995 | 26,852,233 | 26,852,233 |
| NV12 | Direct | No | 0 | 26,852,233 | 26,852,233 | 26,852,233 | 26,852,233 |
| NV12 | Copy | Yes | 20,406,605 | 20,218,768 | 21,410,530 | 13,409,822 | 5,338,065 |
| NV12 | Direct | Yes | 0 | 20,218,768 | 20,218,768 | 13,409,822 | 5,338,065 |
| RGBA | Copy | No | 87,052,146 | 115,228,244 | 120,304,289 | 115,228,244 | 115,228,244 |
| RGBA | Direct | No | 0 | 115,228,244 | 115,228,244 | 115,228,244 | 115,228,244 |
| RGBA | Copy | Yes | 87,052,146 | 86,592,800 | 91,668,845 | 57,550,624 | 23,257,486 |
| RGBA | Direct | Yes | 0 | 86,592,800 | 86,592,800 | 57,550,624 | 23,257,486 |

The direct arm still **assembled** 20,406,605 / 87,052,146 bytes
across the 18 sparse pictures. It avoided only the second full
copy and the separately retained 1,191,762 / 5,076,045 byte buffer.
Old/new overlap did not increase its peak above the largest retained
ring on this fixture. That need not hold if the last reference to a
large packet is overwritten. With retirement, the tail retained five
packets; without it, 24. The d=4 mask did not clear the five new
origins. A deliberately retired source failed at position 12 and an
attempt to retire during the first cut also failed. Neither could
finish. Whole process high water 470,452 KiB including controls.

Each NV12 arm wrote 38,634,543 B and checked 38,634,025 B. Each RGBA
arm wrote 166,660,548 B and checked 166,660,046 B. The fresh reference
check read 38,633,691 / 166,659,744 B separately. Packet identity does
not require identical Matroska bytes. None of this reduces required
output I/O. Prefer direct assembly in a future crossing. Use retirement
only with a validated lifetime rule: the synthetic peak reduction is
**not** predicted on physics, which never retired a set early on the
observed schedule.
