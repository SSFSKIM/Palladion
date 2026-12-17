# Same animation program, distinct inputs, identical narrow controls?

**Only on a narrow-only branch.** On a synthetic sound-wave clock
the same motif comes back with slightly different radii across emitter
identities. A small exact-input cache can already avoid most evaluations
at one sample. Certifying an entire input interval helps further. In
every hit added by that certificate the source *double* geometry differs.
It would be wrong to feed these hits to the [ordinary expression
evaluator](driver.md), let alone assume equal paint or picks.

[Numeric probe](motif.cpp), [all rows](motif.tsv). The driver builds
one template of 25 points for an eight-cubic ring, with 50 independent
fixed coefficient pairs. A fresh component is float(a × r + b) using
two separate binary64 operations then conversion. Radius r is positive,
finite, <13. This is a generated test, **not a package replay**. Its
clock follows the 1110-position [physics](../library/physics/scene.py)
motion formula, including repeats and the sampled interpolation rule.
Test one or eight equally spaced forward instants within a frame, take
only active unclamped crests and compute their live radii. The program
doesn't use a frame number, period, label or lag to decide admission.
No claim that shutter positions, SDK expression trees or coefficients
match actual Worker inputs. No placement, clipping or render work priced.

## Certificate

Each stored entry starts at an exact binary64 input and owns its 200
output bytes. A cell key clears the low 16 bits of the positive double.
Only when *another* input in that cell arrives, evaluate the two extreme
representable inputs (low bits all zero and all one). Compare all 200
output bytes. For these bounded coefficients, round-to-nearest, no
contraction or fast math, every component is monotone in the input,
possibly decreasing or constant. Multiplication by a fixed nonzero
factor fixes direction, addition of a fixed offset and conversion
preserve it. This includes the order −0 before +0 (exact cancellation
under round-to-nearest gives +0); a zero factor has fixed sign for
positive inputs. Matching endpoints therefore certify the stored
payload for the entire cell. If they disagree, remember that failure
and use only the original exact input or fresh evaluation. Hash collisions
don't authorize anything. Each query, even on a hit, was compared
bytewise to evaluating at that input. A control using 0.9 and its
immediate successor has equal float radii but **different float output**
after subtracting the centre offset; the split must be detected.

Equal budgets: one immutable program, 512 sets × 4 ways per arm;
476,016 B including the counters, template and owning plan, not
allocator overhead, stack, output or validation. `proof=0` uses exact
binary64 input tags and the same float payload. `stable=0` replaces
the least recently used of four, `stable=1` keeps the first four;
`guard=1` retires a stable bank for the rest of a job if the first
8192 requests contain fewer than 128 hits. Still pay initialization
and the check. `evals` counts whole 50-component vectors including
both endpoint queries on each proof attempt, first fills and refusals.
`exact` and `cert` are disjoint hit counts; `reject` counts split
proofs, not subsequent fresh calls. `unsafe` is the subset of certificate
hits with different raw radii (the first binary64 coordinate is r).
`probes` counts slots inspected; `writes` counts slot fills, not metadata
updates. Ordinal stamps, two-vector proof comparisons, hashing, copying
outputs and all live radius evaluations still cost work.

## What limits it

* Mode 0, one step: 22,430 calls, 4,328 vector evaluations with exact
  input LRU, 1,469 with certificates. **Missed the 4× reduction target**
  (2.95×). Two endpoints on each of 485 proof attempts cost 970
  evaluations alone. The original experiment failed that target; it
  remains an explicit diagnostic on stderr, not a correctness assertion.
* Mode 0, eight steps: LRU thrashes. 179,536 calls, 173,395 exact LRU
  vs 167,693 with proof. Keeping the first anchors improves both:
  153,646 exact vs 91,825 proved, including 2,016 two-ended proofs.
  The latter still inspects 578,435 slots and fills 2,021.
* Modes 1 and 2 (drift by 1e−7 per position, or independent radii):
  no stable certificate hits. On eight-step drift the LRU certificate
  even loses to exact (177,505 vs 177,383 evaluations). Guarding cuts
  the stable scan from 718,144 probes to 32,768 but does not pay for
  itself against simply evaluating.
* Mode 3 starts with drift for 450 frames, then returns to the original
  clock. The frozen bank misses **every** call; LRU recovers (10,555
  evaluations for 22,430 calls). Don't pick the policy using only
  the opening. A binding switch or new job could warrant a fresh plan;
  there need not be such a signal for an ordinary phase change.

No timing claim. An actual consumer would need to show that no
double-valued read, bounds, rebase or other operation needs the skipped
calculation, and pay for recognizing common programs rather than starting
with shared coefficients. Until then this isn't a replacement for the
ordinary driver or placement cache.

Reproduce on Linux with the pinned compiler; table is stdout only.

```bash
set -e -o pipefail
d=perf/c11/pq_incremental
mkdir -p build
clang++-20 -std=c++23 -O2 -Wall -Wextra -ffp-contract=off -fno-fast-math "$d/motif.cpp" -o build/motif
build/motif | cmp - "$d/motif.tsv"
```
