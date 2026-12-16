# An exposure as a row merge rather than eight pictures

**Prefer the local row merge over retaining a general tuple programme.**
Interning bought no additional reduction in distinct colour evaluations
on the three exposures and increased the retained payload on 1080p
parallax. Keep the actual rounded equality test: a shortcut invisible in
packed output changed linear bits at 125,577 pixels on that exposure.

[exposure.cpp](exposure.cpp), a private numerical experiment. Suppose the
compiler already emits runs of identical overlay states per scanline. Does it
pay to build an entire exposure as a dictionary of eight-step expressions,
or simply merge the runs once and finish locally? The controls give both
arms a memoized close for each (state, run length) pair. The same linear RGB
and packed codes must come out despite repeated inputs and edits that alter
equality.

## Arithmetic scope

No 3D view. The arithmetic being modelled is the variable-run branch in
`shaders/regions/compose.slang` at `7d5ae66b8`, with a nonblack constant
display-linear background (0.032, 0.012, 0.08). A run is a maximal sequence
of consecutive equal **rounded overlay values** including the four labelled
point alphas. Keep the ordered float adds, even on repeated inputs. For a
run of length m precompute the ordered sums of m copies of the background;
divide by m, composite in the encoded space with alpha-zero and alpha-one
shortcuts, decode, and add with weight m/8 in sequence. Use a CPU float32
model with contraction off, not a claim about native pow or Y5 parity.

Use W-math 50–57 and W-illus-flat 0–7 at adjacent authored positions as
eight **synthetic steps of one exposure**. These are not actual samples of
a scene shutter; no retiming, integration, reconstruction or blur accuracy
claim. The input generator is the earlier [all-mask six-slot probe](finite.md)
on a transparent base, inclusive tie rule. Labelled transmittance follows
the draw alpha derived from this model's Q24 paint. Round the eight state
components to half, represented losslessly as floats. For a constructed
post-overlay edit replace the encoded premultiplied RGB by 0.75 × rounded
alpha, rounded again to half. Every state may change, and previously
different states may become equal. This edit is a pure function of the
original state; no second version needs to be stored. This is **not** a
palette edit upstream of compositing.

## Discovery and controls

The producer scans draws and sorts the first probe's crossings. It
computes states per constant interval, interns them by exact value and
merges adjacent equal IDs. The atlas includes all eight input positions.
Iterate the minimum next endpoint among the eight scanlines at each joint
interval; pay eight endpoint inspections and eight advance decisions per
interval. Never change the order of the steps.

* **Local**: process every joint interval directly. A table indexed by
  original state and run length computes each requested close once per
  version. Its values do not depend on location because there is no view.
* **Tuple**: intern the eight ordered IDs, retain their placement, evaluate
  each tuple once per version and expand to dense output. Pay the same row
  merge plus tuple discovery, but the merge needn't run again on revision.
  No special handling of stationary pixels in either arm.
* **Control**: stream the actual float values in step order, without
  factorization or memoization. Evaluate once per interval of identical
  input tuples; compare **each** expanded pixel's display-linear bits and
  packed bytes. This is an independent reduction, not an independent
  generator of the step states. Also count per-pixel close operations of
  an ideal dense local kernel and perfect 8×8 hold discovery on original
  values. The latter is an oracle, not a free test.
* **Wrong variant**: use original IDs rather than rounded values when
  deciding whether to close a class on revision. This can split runs after
  the edit. Look for a float difference even when packed pixels agree.

## Result and costs

Private `80d2e21e9`, GCC 11.4, same [runner](README.md), argument
`exposure`. Both ordered arms matched all linear bits and RGBA words
on both versions. CPU numerical controls only, no actual shader,
file, hardware or rate inference. For the original colours:

| Synthetic exposure | 1080 math | 320 parallax | 1080 parallax |
|---|---:|---:|---:|
| Dense close calls with per-pixel run detection | 2,098,360 | 195,203 | 3,873,622 |
| Joint scanline intervals | 20,416 | 30,283 | 614,579 |
| Unique ordered tuples | 5,651 | 24,512 | 420,866 |
| Run visits, local → tuples | 42,828 → 20,811 | 165,966 → 154,197 | 2,358,211 → 1,879,895 |
| Distinct cache fills, either | 2,562 | 92,512 | 292,537 |
| Input spans B → tuple programme B | 729,096 → 330,084 | 2,618,962 → 2,367,670 | 16,385,514 → 21,679,302 |
| Wrong-ID revision, pixels differing in linear bits | 95 | 16,253 | 125,577 |

All stale-ID negatives had **zero** packed RGBA differences. The opaque
sky in parallax makes the override a particularly strong negative: after
rounding every resulting pixel holds across all steps, so one can answer
that specific edited image by a constant fill if one proves full opacity
and identical point alphas first. A general downstream look change does
not promise such a collapse. For arbitrary edits retest values, not old
class boundaries. This does not mean that equality of IDs in a current,
fully deduplicated state table is unsafe.

The storage model charges 16 B per original state (the eight halves; the
override is derived), 4 per row offset including end sentinels, 6 per span
(u16 end, u32 index), and 32 per tuple. The probe uses floats and hash
tables in memory. Even for 1080 math, 32,064 of 32,400 8×8 blocks are
already unchanged on all steps: a sparse fused competitor can exploit this.
On 320 parallax the compact input and tuple programmes both exceed the
230,400-byte packed output by an order of magnitude. Credit direct streaming
with no mandatory tuple publication and a local-only implementation with
the option of processing one row across all steps.

At 1080 parallax both paths first constructed 3,390,648 input intervals,
visiting 48,145,892 active commands after 295,976,926 sample crossings.
Tuple construction adds 614,579 lookups of eight IDs and requires both
forms to coexist until the merge completes. It saves a new merge on
revision but still evaluates 420,866 sequences and walks the whole
placement. Both arms use 97 bytes of logical close cache per original
state (8 × float3 + 1 B valid mask), or 27,401,239 B here per evaluator;
only 292,537 of 2,259,896 entries fill on the original. The tuple arm
also needs 5,050,392 B for its linear result table. With this cache shape
the honest next control would be per-row locality, **not** comparing
against eight published dense intermediate pictures. Cost at least one
full final write per version on all arms, 8,294,400 RGBA bytes at 1080p.
Peak RSS includes both arms, dense controls and the deliberately wrong
class computation.

Raw per-exposure `checkedB` counts two versions × (12 display-linear
bytes + 4 RGBA bytes) per pixel. `cmds` counts active draw visits,
`sourceRuns` spatial spans after rounding; `localRuns` and `tupleRuns`
count visits to temporal runs, not unique cache entries.

```
math width=1920 first=50 segments=48418 crosses=3533724 intervals=113536 cmds=97628 sourceRuns=112012 states=1402 jointRuns=20416 programs=5651 heldPx=2062799 heldBlocks=32064/32400 sourceB=729096 jointB=330084 checkedB=66355200
override=1 denseCloses=2097856 heldPx=2062929 localRuns=42457 localCache=2528 tupleRuns=20543 tupleCache=2528 idError=95 packedError=0
override=0 denseCloses=2098360 heldPx=2062799 localRuns=42828 localCache=2562 tupleRuns=20811 tupleCache=2562 idError=0 packedError=0
parallax width=320 first=0 segments=2659225 crosses=49163512 intervals=258255 cmds=3451084 sourceRuns=202051 states=87554 jointRuns=30283 programs=24512 heldPx=31304 heldBlocks=92/920 sourceB=2618962 jointB=2367670 checkedB=1843200
override=1 denseCloses=57600 heldPx=57600 localRuns=30283 localCache=15728 tupleRuns=24512 tupleCache=15728 idError=16253 packedError=0
override=0 denseCloses=195203 heldPx=31304 localRuns=165966 localCache=92512 tupleRuns=154197 tupleCache=92512 idError=0 packedError=0
parallax width=1920 first=0 segments=5439626 crosses=295976926 intervals=3390648 cmds=48145892 sourceRuns=1971855 states=282487 jointRuns=614579 programs=420866 heldPx=1485680 heldBlocks=15333/32400 sourceB=16385514 jointB=21679302 checkedB=66355200
override=1 denseCloses=2073600 heldPx=2073600 localRuns=614579 localCache=75403 tupleRuns=420866 tupleCache=75403 idError=125577 packedError=0
override=0 denseCloses=3873622 heldPx=1485680 localRuns=2358211 localCache=292537 tupleRuns=1879895 tupleCache=292537 idError=0 packedError=0
peakKiB=257808
```
