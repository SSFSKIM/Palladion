# Keep the pre-round view mean, not four samples everywhere

**Promote a private view handoff for uniform point weights. Do not
replace the reusable view.** This is a sufficient statistic for
composition, not an equivalent Y10. It works when **all four sample
colours differ and every view moves**. The scope is a separate producer
and consumer (judgments, pass cuts, or lifetime constraints); if direct
ordered consumption is legal and faster, stop there.

Source calculations only. Main is `60a36a37b`. No changes to arithmetic,
contracts, shaders or product storage.

## What the consumer needs

The view resolve has four already rounded seven-half samples w[j] =
(O.rgb,W,S.rgb). It tests whole-word identity and adds them in sample
order, then rounds the mean **again** to half for its summary. The
compositor ignores that summary at unresolved edges; instead it adds
weighted half samples in order. See shaders/tier1/tier1_list.slang:74–97,
view3d/resolve_store.slang:14–41 (also tail.slang:69–71) and
regions/compose.slang:86–108. Primary ID is a separate opening result;
keep it independent of weighting, including zero-ID fallback.

If the four **point** alphas b are equal, all weights are exactly ¼.
This includes fractional overlays and the all-one fallback even if
mean coverage is not one. With binary32 ties-to-even let t=1−b. Each
nonnegative half b≤1 is a multiple of 2⁻²⁴ so this is exact. The sum
RN(RN(2t+t)+t) gives exactly 4t. For positive t, write t=n×u with
24-bit integer significand n and unit u. The spacing at 3t is 2u or
4u. A roundoff of up to u disappears at 4t, whose spacing is 4u;
at a binade boundary t is a power of two and already exact. The only
possible 2u error is a midpoint with 3n ≡ 2 mod 4, so n is even
and the final tie rounds back to 4t. Thus t/(4t)=¼ when t>0.
An independent finite scalar check of all **15,361** nonnegative
half encodings 0 through 0x3c00 using rounded binary32 add/divide
found zero sum or weight discrepancies (minimum positive t = 2⁻¹¹).
This is not a backend codegen check.

At an edge, reuse **the float vector just before roundHalf**. A
power-of-two scaling commutes with these ordered additions: all
terms and intermediate sums are dyadic multiples of 2⁻²⁶ after
scaling, within normal binary32 range unless zero, and finite even
at four maximum halves. Keep the sequence, initial +0 and precision.
At *equal samples* keep the old direct path, including any sign of
zero. Preserve the original overlay words, shutter run splits,
tone mapping, ordered adds and output. Never move the mean through
the shutter. Never drop a sample before the equality predicate.

Two short rejection fixtures:

* Half reds (1,1,1,2⁻¹²) give 0.75006103515625 before the half
  round, 0.75 after. A half summary is insufficient even for no
  overlay. This is a linear-word witness.
* Permute a single lit display-red sample (1,0,0,0) to (0,1,0,0).
  Same mean. A black overlay covering the first quarter only,
  a=¼ and b=(1,0,0,0), gives backdrop red 0 vs ⅓; final nominal
  sRGB codes 0 vs round(255 × ¾ × enc(⅓)) = **117**. The mean is
  insufficient for a later arbitrary overlay or a new edit. Indeed
  four possible one-hot q vectors recover each sample separately.

## How to decide before shading

No overlay: all sites qualify without discovery. For an independent
producer with varying overlays, take the union of potentially
nonuniform **point** coverage over *all uses* of the view. With
the actual legacy solid strip commands an empty or fill-only tile
has uniform b: every covering operation applies the same factor
to every point (tier0_resolve_common.slang:82–93,246–265).
Conservatively flag any tile with a mask or analytic alpha command;
even cheaper, flag any command. A fill alone may vary across pixels,
which is harmless. This says nothing about equal mean a or equal
shutter records. For held views union the consuming overlays, not
their average. Include changes in current-frame settings, proof
scope and all readers. Unknown or unbounded reuse needs raw samples.

On the [archived moving title](demand.md) the already computed union
of *any* command covers at most 520,192 pixels at 4K. At least
**93.728%** of pixel locations therefore qualify in every step,
without reading finished Y5 or measuring opacity. The loose mask
costs 4,052 B as packed uint32 words, 259,200 tile-count inspections
if constructed separately, then one membership test per edge. This
is not an estimate of edge overlap. If E is total edge occurrences
and U the edges certified uniform over the eight moving views, only
U ≥ max(0,E−4,161,536) follows there. Do not transfer an edge
fraction from another extent, frame or workload. This is precisely
the complement of where visibility-first could have helped.

## A fixed-size base with exact exceptions

A private, aligned 16-byte uint4 base per site. Two high bits of the
fourth word are a tag. No float reinterpretation through a texture
that might canonicalize payloads.

* Equal: inline seven halves, high 16 bits of word 3 zero.
* Uniform-weight edge: three unrounded float32 sums scaled by ¼
  inline, fourth word points at one 16-byte record holding the four
  remaining floats.
* Unknown-weight edge: three packed half pairs inline, the other
  eleven pairs in three 16-byte records with one word padding.
  Keep all 28 half values in original order. The eighth half of
  each original sample is unused. Do the actual weighting later.

The last two tags have 30 bits for a record index. Guard total words,
index, byte limits and retry. A homogeneous no-overlay variant needs
only the first two tags. A mixed pool can charge in units of 16 B;
if original edge capacity/failure is observable, keep its demand
counter too or decline this form. Do not infer storage reservation
from touched records. No alias of existing public Y10. The proof
mask is an extra dependency when needed, not permission for a view
producer to read an undeclared overlay. Clear all placeholders,
handle each successful tail once, preserve opening IDs and every
other requested output. An unfused capture, secondary consumer,
raw depth or sample inspection still needs its own results. A
changed mask may force a rebuild. This is attractive for an
unpublished transient, not a persistent overlay-independent cache.

## Counted comparison

Use the actual no-overlay W-3d shot, frame 17, 320×180, eight
steps, 4× MSAA. `60a36a37b:docs/doperpowers/ledgers/2026-12-13-c12-motion-findings.md:255–277`
reports **460,800 pixel-steps P and 84,683 edge occurrences E** on
the Metal diagnostic at `7df229cbd`. It dereferenced each sample
store and compared edge state, not allocation order. No claim of
identical counts at other resolutions. No inference from the
nearby contraction discrepancy; the pinned arithmetic remains
required. One write and one consumption each, no IDs/depth,
atomics, headers, allocation slack or cache lines included below.

| Operand handoff | Logical writes B | Logical reads B | Total B |
|---|---:|---:|---:|
| Existing colour + edge fields and edge store | 14,635,712 | 13,280,784 | 27,916,496 |
| Dense seven-float contribution, no padding | 12,902,400 | 12,902,400 | 25,804,800 |
| Tagged, all edges raw | 11,437,584 | 11,437,584 | 22,875,168 |
| Tagged, all edges uniform | 8,727,728 | 8,727,728 | 17,455,456 |
| Legal direct consumption, no handoff | 0 | 0 | 0 |

Existing writes 20P+64E; reads 20P+48E since the edge replaces
16 summary bytes by 64 (cpp/graph/src/forms.cpp:17–25). Each tagged
direction costs 16P+48E−32U. Hence **5,419,712 B** of the reduction
vs existing comes from the sufficient statistic *after* granting the
tagged raw layout. It also avoids unpacking and weighting four
samples in the reader. Producer still checks equality, rounds the
four input samples and takes a guarded slot. The control can already
specialize quarter weights, and the candidate adds packing, address
indirection and a branch. No logical byte saving necessarily reduces
actual transactions or dispatch time.

**Disproof of universal use:** at 100% edges and uniform weights
the tagged payload is 32 B/site/direction, worse than plain 28 B.
Crossover at E/P = ¾ with all uniform, ¼ if all raw (in the latter
case dense 28 B is feasible only if the producer can consume the
actual weights). Use dense contributions for edge-heavy dedicated
readers and keep raw for general sharing. The existing moving-view
direct-accumulation experiment already avoids many middle handoffs;
do not stack the saving on those. Even if all seven sums fit in
registers, a separately ordered view still needs the live state
through its consumer or a legal direct fold.

The decisive comparison is an isolated consumer with a real edge
population, matching all float words, codes, IDs and retry outcomes
against dense 28 B, raw-tagged and ordinary forms on the same device;
include a direct fold wherever legal. The small archived extent is
sufficient for parity, not speed. The differential question is the
cost of materializing the view, not a change to primary visibility.
