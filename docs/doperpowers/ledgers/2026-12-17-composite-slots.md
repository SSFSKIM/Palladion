# 4K shutter history: where the allocation actually changes

**The 24-row design fits a 256 MiB run slot by 64 KiB. It does not
make a 4K composite with a 3D view fit a 256 MiB slot limit.** A
separate Y10 input check still requires 506.25 MiB. For a memory
comparison use the resulting unit's scratch charge, not the run slot
alone. The reduction can save 0, 256, 320 or 512 MiB in the cases below.

Source analysis at 395378acd; the graph, GPU charging and regions code
are unchanged at the row trial f3d194fb8. That trial's author reported
24 rows on W-3d f17/51/83 at 4K and eight at 320×180, with no changed
CPU mirror record outside the chosen rows (all 120 preview frames).
The independent calculation here prices those row counts. It does not
re-run the mirror or establish device equivalence. No engine run,
device grant, renderer change or timing here. MiB = 2²⁰ bytes.

## Which bytes are in the slot?

At `cpp/render/regions/src/composite.cpp:33–56,212–263` the fragment
has one frame-local scratch slot for runs when steps > 1. Eight
passes **share** it. Today the global 32 B form requires the restricted
route and at most one overlay step. With varying screen overlays the
general form keeps 64 B everywhere even when changes are tiny. The
existing sparse tile layout for a held overlay is a different case.

For the proposed dense 32 B base with 32 B extra per exceptional pixel,
pack the extra records after the base in the same slot. At width W,
height H and R full exceptional scanlines, B = 32 W (H + R).
The existing push block is already 128 B. A possible single-interval
control is to use the existing non-local 4 B tiles stream entry for
two 16-bit row-block endpoints, with bounds checked; no extra pointer.
A 270×u32 row-block directory takes 1,080 B → 1,280 B aligned instead
of 4 B → 256 B, an extra **1,024 B of Stream**, not Scratch. Its
actual charge depends on the aggregate stream part. Both would need
new upload and consumer logic; these are not the current tile semantics.
Pad and initialize every address a later pass can read. Discovery must
precede sizing or reservation must cover the fallback.

| 3840×2160, 8 steps | Slot B | Isolated scratch charge | Logical writes + reads, B |
|---|---:|---:|---:|
| General, 64 B | 530,841,600 | 512 MiB | 7,431,782,400 |
| Base only | 265,420,800 | 256 MiB | 3,715,891,200 |
| Base + 24 rows | 268,369,920 | 256 MiB | 3,757,178,880 |
| Base + 32 rows | 269,352,960 | 288 MiB | 3,770,941,440 |

The proposed inclusive support y=2080…2096 rounds out to [2080,2104):
three 8-row blocks. One row adds 122,880 B; one block adds 983,040 B.
Twenty-four rows add 2,949,120 B, leaving 65,536 B below 2²⁸.
If the proof also needs y=2079, the first block starts at 2072 and
the charge is the 32-row case. Do not trim a conservative proof to fit.
A 25th full row crosses by 57,344 B even before block rounding.
The slot reduction vs general is **262,471,680 B**. Traffic multiplies
by 14 (seven writes and seven reads across boundaries), assuming all
exception records are visited, excluding inputs, directory, IDs and
output. It is neither a physical bandwidth nor a speed estimate.

At 320×180 the eight-row control needs 32 × 320 × 188 = 1,925,120 B,
or 1.875 MiB in isolation, the same class as base only. The 64 B
control needs 3,686,400 B, or 3.75 MiB in isolation. No whole-tile
padding of the dense plane is implicit here. For a clipped final
row block the exception extent must agree with the addressing rule:
either clamp to in-bounds rows and do not touch padding, or reserve
and initialize the padded records too.

## The three thresholds

1. **Contiguous slot feasibility.** At `composite.cpp:97–110,137–145`
   the nonzero slot limit must cover the maximum of the composite's
   own slots, 64 WH when a view is present (else 16 WH for overlay
   only), and 4 WH if IDs are requested. The check is on worst-case
   view capacity, even if the actual edge store is sparse or a Read.
   Current recording refuses a split input. Cutting dispatches or
   reducing run size does not change this check. The view producer
   independently checks its own slots and 64 × edge capacity
   (`cpp/render/view3d/src/view.cpp:199–202,240–255,302,513–516`).
   With a 4K view the composite's input term alone is 530,841,600 B
   even though the initial edge slot is just 33,177,600 B. With
   **only overlay** the 24-row option can clear a 256 MiB limit where
   general fails, subject to the other slots. A separate exception
   slot could help an individual slot check, not the aggregate charge.
2. **Reservation.** The run slot is counted once, aligned to 256 B.
   Let S be all **other** frame-local scratch after reuse in the same
   unit. Its scratch request is S + align256(B). Stream, readback and
   texture parts are separate. Don't include shared products, carried
   slots or another unit's parts. The ordinary multi-step ReadWrite
   history is not declared lifetime-local; don't assume a free alias.
   See `cpp/graph/src/instance.cpp:231–289,1641–1754,2904–2950`,
   `cpp/gpu/src/names.cpp:149–166`, `cpp/gpu/src/core.cpp:4157–4169`.
3. **Admission.** Round the **sum** in each part, not each slot,
   using `cpp/gpu/src/core.h:24–74`. At these sizes round x up to a
   multiple of 2^floor(log2(x))/8. The fresh frame charge is the sum
   of four such part charges. The loop's first cold check sums unit
   reservation totals, **not** this charged value; the real admission
   separately tests whether that charge can ever fit, and can wait
   for room. Retries with carries use growth, not a second fresh frame.
   See `cpp/render/loop/src/engine.cpp:631–660,1105–1114`,
   `cpp/render/loop/src/core.cpp:838–846` and
   `cpp/gpu/src/core.cpp:4269–4290`. Headroom in a size class is
   not device availability.

For a slot limit L the run-only maximum R is
floor(L/(32 W)) − H, capped at H and rounded down to the row quantum;
negative means even the base doesn't fit. For a target scratch class
replace L by that class minus S (aligned down to 256 B).

* At 256 MiB, 3840×2160 can add 94,208 pixels, i.e. 1,472 full 8×8
  tiles. Three entire tile rows use 1,440 of them. With 24 scanlines
  the largest width at H=2160 is 3840; width 3841 already exceeds
  the cap by 4,352 B. At W=3840, H=2161 with those same 24 rows
  also fails. These are thresholds of the **combined run slot**.
* At 512 MiB the independent 64 WH guard allows at most 8,388,608
  pixels, e.g. 3840×2184 or 3883×2160. DCI 4096×2160 needs 540 MiB
  on that check. Its 24-row run slot is 273 MiB (288 MiB isolated
  charge), not a 256 MiB case.
* The figures are breakpoints, not claimed hardware limits.
  `cpp/graph/src/registry.cpp:353` takes the default from device
  facts (Metal maxBufferLength, Vulkan min of allocation and buffer
  limits); the composite inspection test supplies 2³² bytes.

## What happens in a graph unit

Scratch class in MiB, holding S fixed. The exception column substitutes
the proposed 24-row bytes, not a claim that those particular sources
need the bar. The first two nontrivial examples use recorded reservations;
the next uses the sizing of an existing inspection test. The final row
is a stress control, **not** an observed W-3d allocation.

| Other scratch S, bytes | General → base → base + 24 rows, charged MiB | Interpretation |
|---:|---:|---|
| 0 | 512 → 256 → 256 | isolated history |
| 65,536 | 512 → 256 → 256 | last aligned fit |
| 65,792 | 512 → 256 → 288 | next 256 B |
| 1,061,683,200 | 1,536 → 1,280 → 1,280 | eight local 16 B overlays |
| 597,199,360 | 1,152 → 832 → 832 | opaque stored-view trace |
| 4,379,443,200 | 5,120 → 4,608 → 4,608 | eight full view stores, one overlay |
| 5,308,416,000 | 5,632 → 5,632 → 5,632 | eight full view stores, eight overlays |

* The [eight-overlay trace](2026-12-14-c12-execution-ceiling.md)
  at 48ad0dd03 has no 3D, whole extent, all kept, and includes a
  fixture sink. Its general scratch **1,592,524,800 B** would become
  **1,330,053,120 B**, total reservation 1,924,339,712 →
  1,661,868,032 B with unchanged other parts. The scratch charge
  falls 256 MiB. The next break here is after 120 exceptional
  scanlines in units of eight: 128 rows lift it to 1,408 MiB.
  The original broadcast control is a different comparison.
* At 395378acd `cpp/render/view3d/OPAQUE.md:11–35` reports
  1,128,040,960 B scratch for the opaque f17 subset at fce094f51.
  The test's default FrameContext has restrict=false, so subtract
  530,841,600 B. No moving overlay here: base alone is the relevant
  control. Treating 24 rows as a stress surcharge still leaves
  865,569,280 B under 832 MiB. This is not mixed-scene evidence.
* `cpp/render/regions/tests/composite_test.cpp:175–318` uses eight
  model steps and one overlay, Keep, no scratch reuse, no IDs, no
  producer-owned temporary bytes and a readback capture. Each fixture
  view defaults to one 64 B store record per pixel, not the learned
  pool in the real view (`cpp/graph/src/instance.cpp:954–988`,
  `cpp/graph/src/forms.cpp:15–23`). Hence S=(8×64+16) WH. With eight distinct
  such overlays S=(8×64+8×16) WH. Both arms of that last stress case
  land in the **same** 512 MiB-wide class, despite the raw reduction.

For actual W-3d, use the frame unit's reservation after graph placement
and subtract only the history. Track the other three part charges and
any overlapping producer units separately. View storage policy, learned
pools, retries and which products are Read, Publish or Keep can all move
the class boundary. None of the analytical substitutions establishes
that another complete frame or a native submission fits.

## 1080p crossover for an independent tiled exception proof

For 1920×1080 the base is 66,355,200 B. Each of 32,400 full 8×8
tiles identified as exceptional adds 2,048 B. In isolation 368 tiles
still fit 64 MiB. With eight distinct local 16 B/pixel overlays,
S=265,420,800 B, directory in Stream, no other scratch, the thresholds
instead are:

| Exceptional tiles in one exposure | Scratch charge |
|---|---:|
| 0–1,840 | 320 MiB |
| 1,841–18,224 | 352 MiB |
| 18,225–32,400 | 384 MiB (same as general) |

For the 352 MiB target, proving 14,176 tiles safe suffices; all
unexamined tiles may use the general form. If the classifier commits
to 18,225 exceptions, the target is already lost. Either bound can
save discovery work **only** when targeting that allocation class,
not when minimizing traffic. An extra Δ aligned bytes of co-resident
scratch lowers the 18,224 limit by ceil(Δ/2,048). Apply the class to
each exposure, not to its population's mean exception count.
