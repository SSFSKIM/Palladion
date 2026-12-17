# Which 8×8 blocks need general shutter state?

**Use span presence for the captured math play.** The exact ordered
test gets within four blocks of the CPU output oracle in 15 groups,
but it only saves another 1.53 MB of state on average over scanning
span bounds. **Presence is a poor test on moving full-screen art.**
For the flattened illustration it reserves the entire 132.71 MB.
The ordered proof reduces that to 106.67 MB, but costs a 51.29 MB
input scan plus temporary references. Consider it for capacity, not
as a proven speedup.

[CPU probe](mixed.cpp), [counts per group](mixed.tsv).
Same three PDLs, flattening, sampling and half conversion as
[the adjacent-frame census](halves.md). All 300 positions at 1080p,
nonoverlapping groups starting at 0 in steps of eight. These are
**consecutive animation frames, not authored shutter samples**.
Use the last four illustration positions as a separate group; no
padding, wrap or selection based on results. No renderer, graph,
shader or contract changes.

## Model and proof

If the overlay is invariant at a pixel throughout the group, the
[run test](../../../shaders/frame/composite_common.slang#L153)
never splits. Model one 32-byte state per such pixel even if the
backdrop changes at **every** step. This does not skip any backdrop
work. Reserve the general 64 bytes for all 64 pixels in an 8×8
block if any pixel lacks a proof. The model is the state only:
66,355,200 + 2,048 × marked blocks in bytes, max 132,710,400.
One 4,050-byte map per decision method, separate from that state.
No pricing here for turning bits into dense indices, alignment,
slots, simultaneous generations or admission; not a device fit test.

The three alternatives see only the strip inputs; the output oracle
runs after marking. No opacity or visibility shortcut, hash, draw
identity or screen-space displacement heuristic.

* **Wide union:** OR in the eight blocks touched by each nonempty
  64×4 header in any position. The two vertical halves share a byte.
* **Span union:** instead OR in only the blocks intersecting an
  emitted command. Skip the header's commands if the accumulated
  byte is full on entry. Within a header stop early only if that
  header's commands cover all sixteen 4×4 cells by themselves.
  An empty region resolves to zero for all eight halves, even if
  the complex classification changes. Neither presence test calls
  a painted but opaque region unchanged.
* **Ordered:** compare each later position to the first, keeping
  the union of rejections. Same dimensions, 64×4, complete groups,
  standard pattern and Hybrid64 throughout. A change in packed
  sample bits or any ordered 3D sample position rejects everything.
  The remaining pattern coordinates are already reflected in the
  payloads. No claim across different algorithms or compiled modes.
* Project both lists onto 4×4 cells. Check the local complexity bit;
  a neighbour changing the wide tile's classification doesn't by
  itself change the [CPU arithmetic](../../../cpp/render/tier0/src/resolve.cpp#L164).
  In one wide tile at a time, post anchor command indices in order
  to the unresolved cells. Scan current commands in order and take
  the next index from every affected cell. Reject the whole 8×8
  on any mismatch, missing command or leftover. Stop comparing
  rejected blocks. A command may split differently or have a new
  payload address; compare the actual 8 Alpha words or 32 Mask
  words per 4×4 after applying row base and column displacement.
* Compare the op, flags, exact float alpha used for point updates,
  and either float RGB bits (simple) or all four fixed channels
  (complex). Resolve the referenced paints, not the indices. ID is
  a separate answer, not one of the eight Y5 halves. A same-ID
  colour change rejects; ID-only changes can take the short state
  but **must not** reuse the old pick.

Thus every unmarked pixel receives the same initial state, branch,
ordered effective operations and point samples each time. This is
sufficient, not necessary: hidden paints or different arithmetic
rounding to the same halves can still reject. The result assumes the
same deterministic consumer. The simple path's CPU/GPU agreement
is not bitwise; this is not native evidence of identical binaries
across shader specializations or an implementation of mixed state.

## Results

Counts for complete groups of eight. Each entry is **marked blocks /
false positives**. False positive means all 64 pixels kept the same
eight stored halves at every position, not that the final image
happened to look unchanged. **No false negatives** for any arm:
checked against all eight CPU mirror halves at every pixel against
the first position, after each marking step.

| Input | Total blocks | Wide union | Span union | Ordered | Y5 oracle |
|---|---:|---:|---:|---:|---:|
| Captured math (15 groups) | 486,000 | 46,560 / 40,535 | 17,256 / 11,231 | 6,029 / 4 | 6,025 |
| Flat illustration (7) | 226,800 | 226,800 / 109,828 | 226,800 / 109,828 | 137,792 / 20,820 | 116,972 |
| Synthetic math with fades (15) | 486,000 | 484,816 / 209,484 | 404,130 / 128,798 | 275,432 / 100 | 275,332 |

Mean logical MB per group (decimal); peak is the largest ordered
state in any one group. The pixel oracle replaces only the pixels
actually different, separating the 8×8 granularity cost from proof
conservatism. Neither oracle exists before resolve.

| Input | Wide | Span | Ordered | Peak | Y5 8×8 oracle | Pixel oracle |
|---|---:|---:|---:|---:|---:|---:|
| Math | 72.71 | 68.71 | 67.18 | 67.36 | 67.18 | 66.76 |
| Flat | 132.71 | 132.71 | 106.67 | 107.08 | 100.58 | 84.04 |
| Fade | 132.55 | 121.53 | 103.96 | 105.63 | 103.95 | 86.74 |

The four-position tail of flat marks 32,400 / 32,400 / 19,104
vs 15,364 oracle, with 380,871 changed pixels. Ordered state
105,480,192 bytes. No claim that a 4K slot or true shutter
exposure has these proportions.

## When do fewer exceptions change the reservation?

Conditional arithmetic only, following the independent 8e1760acd
composite-slots analysis at 395378acd. Suppose the block directory
is in Stream and the unit's only other Scratch consists of **eight**
local Y5 inputs of 16 B/pixel, 253.125 MiB together. Add that to
the run slot **before** rounding the whole part. In this range
the quantum is 32 MiB. At most 1,840 blocks means 320 MiB, up to
18,224 means 352 MiB, above that 384 MiB, the general class. Each
extra 2,048 B of co-resident Scratch removes one block of margin.
Count each actual eight-position group separately:

* Math: wide needs 352 MiB all 15 times. Span and ordered both
  reach 320 MiB all 15 times. In isolation (no other Scratch)
  ordered would fit 64 MiB at starts 48, 56, 64 and 72 (≤368
  blocks); otherwise 72 MiB, the span class throughout.
* Flat: every proof above needs 384 MiB in all seven groups, even
  though the output oracle fits 352 MiB in all seven. Ordered
  counts 19,388–19,883 vs a required maximum of 18,224. In
  isolation ordered reduces 128 to 104 MiB in all seven groups.
* Fade: both presence tests stay at 384 MiB. Ordered and truth
  each reach 352 MiB at starts 0, 96, 104 and 112; the other 11
  groups still need 384 MiB. Isolated: 128 wide, 120 span, 104
  ordered, in MiB for every group.

Different Y5 aliasing, carry, graph split, other scratch or slot
limits can change these conclusions. This is neither a measurement
of actual graph residency nor evidence that a slot can be allocated.

## Can hidden commands put flat in the lower class?

**Sometimes.** A [separate test](mixed_suffix.tsv) compares current
commands in reverse order with each anchor cell's list from the end.
It needs an equal suffix only up through a matched **Fill** whose
opaque flag is set and whose actual float alpha is exactly one.
This is a cell-local stop, not a tile-wide stop. Keep both original
complexity fields and reject any difference first. No shortcut for
a near-one alpha that rounds to half one, or for an Alpha with
coverage byte 255: its sample bits needn't be all set. Controls
check these cases and a hidden complexity mismatch.

In simple cells the Fill overwrites the accumulated colour. In
complex cells [apply_all](../../../cpp/render/tier0/src/resolve.cpp#L118)
sets the first fragment to that paint and its mask to all ones, and
clears every other mask. Empty slots' old colours can't contribute:
a split overwrites a newly occupied slot, matching existing colours
requires occupied samples, and overflow selection needs a full
set. All four point transmittances become zero. Thus the earlier
prefix can't change Y5 even if it incurred fragment merges. This
does **not** remove that work from rendering or predict its overflow
counter. It only shortens the proof.

Across seven complete illustration groups, 3,030,414 matched
cell stops hide 7,247,788 anchor references. Exceptions fall from
137,792 to **129,253** (12,281 false positives, no misses). Mean
state 104.17 MB. This cuts ordered input reads from 51.29 to
45.47 MB per group but **increases** scratch index traffic from
9.14 to 11.80 MB: the anchor still posts its whole list, and more
blocks survive for later comparisons. Peak reference storage 4,864 B.
The four-position tail separately marks 17,074 vs 15,364 truth.
The original forward run reproduced its flat rows byte for byte.

With the eight local Y5 inputs above, two groups now charge 352 MiB:
starts 8 and 40 have 18,199 and 18,103 exceptions, leaving just
51,200 and 247,808 bytes of additional Scratch respectively. The
other five still charge 384 MiB (18,365–18,748). Do not count
two successes as a lower worst-case reservation.

Directory placement matters. The CPU-built Stream assumption keeps
the directory out of Scratch, not free. If it shared Scratch instead,
a u16 offset index per block would add 64,800 B (65,024 B aligned),
losing the first crossing. One u32 bit mask plus a u32 exclusive
count per 32 blocks takes 1,013 entries, 8,104 B (8,192 B aligned).
A marked block's compact index is that count plus the population of
lower bits in its mask. This would leave 43,008 and 239,616 bytes
respectively. These are layout calculations only; the probe emits
a bitmap and does not exercise that binding.

## What it costs to find the exceptions

Mean logical reads per complete group in MB. Wide reads one count
word per header (8 × 8,100); span adds command word zero until
covered. Ordered charges the pattern fields, four words per opened
header, scanned command words, anchor word rereads, offsets for
non-fills and both sides of each paint and data comparison.
Reference traffic is separate: one u32 write per anchor posting
and one u32 read per consumed posting. The anchor is needed until
the last comparison, not a prior output image.

| Input | Wide | Span | Ordered | Reference traffic | Peak reference capacity B | Peak anchor MB |
|---|---:|---:|---:|---:|---:|---:|
| Math | 0.259 | 0.300 | 5.052 | 0.138 | 216 | 0.350 |
| Flat | 0.259 | 0.275 | 51.286 | 9.140 | 4,864 | 34.220 |
| Fade | 0.259 | 0.485 | 16.187 | 2.519 | 768 | 4.641 |

These are **not** memory transactions, elapsed time, or incremental
allocation measurements. Anchor bytes count logical tiles, commands,
data, paints, point positions and sample bits; no charge for the
lists which the proof doesn't read. Excludes map and counter updates,
vector bookkeeping, allocation growth, validation, builds and resolve.
State capacity held over a group and bytes read to select it are
different costs. In particular, a 51 MB CPU scan need not cost what
26 MB of state saved is worth over repeated reads and writes.
Measure on the real binding before making a speed decision.

Columns: case, start, length, different pixels, oracle blocks, wide,
span, ordered; union headers and span bounds read; ordered wide
visits, opened headers, anchor and current command scans, references
posted and consumed, compared paint and data word **pairs**, offset
words, end checks, sample word pairs, total input words charged,
peak reference capacity bytes, logical anchor bytes, stock fragment
merge count. The suffix table adds cell stops and the number of
earlier anchor references they hide. A marked block costs 2,048
additional bytes.

Controls exercise span relocation, identity-only edits, active paint
bits, point alpha in complex cells, flags, order, insertion/deletion,
classification, changed sample metadata, the last mask bit, and
successive rejections in one span. The initial presence-only stand-in
failed the ID-only case. Reproduce on the assigned Linux CPU with
the [same three input files](halves.md):

```bash
set -e -o pipefail
d=perf/c11/pq_incremental
bash "$d/halves.sh" mixed
{
  build/mixed math build/captures/spikes/s1/data/W-math.pdl
  build/mixed flat build/flat.pdl
  build/mixed fade build/fade.pdl
} | cmp - "$d/mixed.tsv"
build/mixed suffix build/flat.pdl | cmp - "$d/mixed_suffix.tsv"
```
