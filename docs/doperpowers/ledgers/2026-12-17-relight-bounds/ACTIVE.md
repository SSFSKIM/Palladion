# Which eight extra pixels should an inverse lighting solver ask for?

**ACTIVE1** [source](active.h) at `2a5b65360`. Use `build active`
then `active` with the private CPU runner. Same conditions and 6,561
discrete light edits as [FIT1's finite experiment](FIT.md). **No
assumed access to the evaluation image.** First reacquire the near
pair sets on f51: 76 edits from the floor-only mask or two edits from
the whole sampled reference. The original view, geometry, lighting
and prescribed sampled rows are unchanged. Now freeze the eight
object poses, advance the camera by 60 frames (90°) to f111, and
permit eight additional RGB8 observations from this side angle. These
are ideal noiseless readings, not stochastic sensor measurements. The
final reverse camera f171 is not constructed until after selection,
audit and negative control. No errors on f171 inform the policy.

## Observation choices

Permute all 7,360 coordinates (320 × 23 rows, **including empty
pixels**) with the fixed integer permutation from the palette test.
Use 16 disjoint 256-site pools in that order. Compare policies on
matched pools; don't pick a lucky offset. One fixed true edit, not
16 independent light rigs. Discard an edit at the first byte mismatch
on a queried site. Check all eight answers even after uniqueness.

- **Blind** takes the first eight without looking at the geometry
  or candidate predictions. Only those eight positions are charged.
- **Ends** initially predicts the two extreme feasible power splits
  at each of 256 sites. Ask first for the greatest absolute channel
  gap between those two packed colours, breaking ties in blind order.
  Reacquire the selected site and check the entire surviving set;
  don't assume monotonicity or prune by endpoints. Re-use the initial
  ranking, not new extreme predictions. Once unique, check unused
  positions in blind order.
- **Exact** predicts every initial candidate on each of the 256 sites.
  For each new query, partition the **current** survivors by predicted
  RGB8 at each unused site. Minimize the size of the largest bucket,
  then the sum of squared sizes (expected survivors up to a constant
  for a uniform prior), then use blind order. This is greedy, not
  optimal multistep planning. **Dense** does that over all 7,360 sites
  once, still requesting only eight observed pixels.

The simulator builds a common table of hypothetical outputs for a
pool. Blind reads only the index sequence and performs its own exact
replay on requested sites. Ends can see only the two-extreme gap for
ranking, not interior predictions; it recomputes all survivors at a
chosen site. Exact and dense use the full table. An independent fresh
target evaluation supplies each requested byte triple. Zero-hit sites
are a fixed background, with no candidate film call. The post-plan
`allLabelsLeft` diagnostic checks the ceiling on the **same sampled
rows** with all side-view observations, not a free query. No audit
outcomes flow into the eight-pixel results.

## What the costs include

The raw log reports **totals across paths** for model-side work;
divide by 16 for each sparse policy. Charge sites including empty
ones, candidate faces tested on four lanes, two cosine tests per
acquired hit, then per-candidate ordered hit sums, reference folds
and display evaluations. The selected-site recapture is charged for
Ends. `classProbes` counts colour equality probes in a per-site
linear dictionary; `rankOps` counts gap inspections or histogram
increments. More work is needed for loop control, mask scans, table
storage and compaction. The shared test harness isn't timed. Report
observation count separately: in practice eight scattered readings can
require a whole render, readback or human interaction. If a reference
already exists and all its pixels are cheap, minimizing readings
alone isn't a speed objective.

After freezing the sets, render every distinct surviving edit afresh
on the reverse camera (shared across paths for evaluation). Report
the mean number of reverse pixels with any RGB8 ambiguity, the subset
spanning >1 channel code, and the mean and worst over paths of the
largest continuous display-code span. This tests the entire feasible
set, not hindsight selection of a good point.

## Results and decision

[Recorded output](active.txt). **Finding where to look is the main
cost.** Eight readings uniquely identified the edit with exhaustive
discovery in both tests. With the 256-site pools the active policies
reduced uncertainty but never identified a unique answer from the
76-way start, and did so in only two of 16 pools from the two-way
start. Blind never found a unique answer in either test.

Starting from the floor reference, means over 16 pools except dense.
Face and film columns are *model discovery and replay* per path,
excluding the identical eight-reading budget:

| strategy | left after 1 / 4 / 8 | ambiguous reverse pixels | mean / worst peak range (codes) | faces | films |
|---|---:|---:|---:|---:|---:|
| blind | 75.8 / 63.1 / 53.6 | 813.4 | 6.20 / 8.71 | 1,565 | 324 |
| ends | 43.6 / 18.2 / 14.5 | 297.2 | 1.71 / 3.75 | 71,398 | 544 |
| exact | 32.5 / 11.9 / 11.8 | 242.2 | 1.38 / 3.75 | 64,988 | 11,486 |
| dense | 15 / 2 / 1 | 0 | 0 / 0 | 1,931,569 | 335,236 |

Ends gets much of the gain without scoring every possible edit.
But even Ends requires about 46× as many face candidates as blind
with this recapture policy. There are 314 informative sites among
7,360 on the side view. One separates interior powers despite matching
extreme bytes, so extreme disagreement is a priority, not a safe
exclusion rule. Exact's mean count changes little between readings
four and eight. Exhausting this particular pool cannot be remedied by
better fitting to the very same measurements.

With the **whole first reference**, only **four of 7,360** coordinates
separate the final two powers. Dense discovered them with 8,822
predicted films and 615,194 layer references; the first selected
reading resolved the pair. In 14 of the 16 limited pools neither
active selector found a separator. Yet the maximum reverse-view range
before spending anything more was just .128 code. If exact parameter
recovery is unnecessary, this is a poor place to spend the extra
capture. These are properties of the sampled views and this palette,
not a general guarantee for eight queries.

One implementation price for the dense 76-way **prediction table**
alone is 7,360 × 76 × 5 = 2,796,800 bytes for a packed word and class
byte, excluding indices and the retained hit lists. Exact sparse uses
97,280 bytes for that layout; Ends needs only gaps and indices between
discovery and recapture. Dense uses 23,377,372 ordered layer visits
to locate eight readings, versus 307,597 visits to render the whole
sampled side view with a known edit. The post-plan reverse evaluation
shares the 76 distinct assignments across all paths, costing 327,712
fresh pixel evaluations. No claim about elapsed time or GPU occupancy.

**Contradiction test.** Start with the unique wide-pair solution from
f51. At the eighth blind side query flip the low bit of observed red
to simulate one inconsistent measurement. It survives the first seven
and is rejected on the last, leaving an empty set. This tests failure
handling, not tolerance to noise; even a background observation is
binding here. The separate [off-grid case](FIT.md) exhibits the same
danger with an actual pair of powers absent from the palette. Eight
consistent readings cannot rule out a contradiction at an unobserved
pixel.

Use coarse disagreement ranking when observations are scarce but the
lighting model can be queried cheaply. If a full side reference already
exists, use it directly for early rejection instead of paying for dense
discovery. A sparse answer should retain uncertainty and reject supplied
contradictions rather than invent precision.
