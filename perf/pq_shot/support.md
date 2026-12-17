# Scheduling original layer scratch from transformed inputs

**Yes: avoid scanning whole scratch targets. Compare against separate
stage rectangles, not just full canvases.** The interesting difference
is what survives against that stronger control, after paying for the
support lists and using the same scalar filter. On one original
1080p pose, disjoint intervals cut non-root initialization and resolve
from 8,702,680 to 4,519,205 sites each. They also increase small block
visits. A single enclosing interval per row is a serious alternative.

## Original W-illus f51

| Executed counter | rect | boxes | hull | span |
|---|---:|---:|---:|---:|
| Base initializers incl. root | 10,776,280 | 7,766,044 | 8,053,066 | 6,592,805 |
| Child visits | 10,247,242 | 7,560,117 | 8,249,293 | 6,653,392 |
| Of which zero | 3,683,619 | 996,494 | 1,685,670 | 89,769 |
| Double accumulator clears | 28,735,145 | 20,105,675 | 21,147,367 | 17,422,437 |
| Filter channel taps | 1,641,321,296 | 1,338,400,386 | 1,231,716,297 | 1,094,794,832 |
| Tap blocks visited | 1,042,860 | 1,483,774 | 1,033,600 | 1,854,339 |
| Support offers | 23,819 | 984,549 | 1,599,845 | 1,937,266 |
| Support sort comparisons | 0 | 4,254,391 | 0 | 12,852,224 |
| Retained output capacity B | 198,678,544 | 156,117,816 | 166,710,604 | 141,779,848 |

The box-only route needs no knowledge of fill results but can overpay
for large shapes with holes. The actual-span route does not read a
finished colour to discover support; it **does** need access to the
resolved geometry commands. Hull uses only min and max, not the
general span sort. Compared with hull the full union cuts another
137M channel taps while visiting 821k more blocks. These are not
comparable units. Do not assume a winner in time or SIMD utilization.

Work **not** eliminated on any arm: all 10,057 paths, 430,635 control
points and 3,316,786 flattened segments; 59,168,000 sample-row
queries, 124,768,724 lane endpoints and 3,540,348 touched-x sort
comparisons; 15,537,555 direct pixel paints, 364,298 expanded
sample cells and 174,846,717 explicit sample blends. 1,832,006
clip counter writes. All 2,073,600 root values still initialized,
resolved and published. Returned values including all layers
and root number 12,320,842 vs 8,726,992 on rect vs span, of which
8,637,223 nonzero on both.

## What ran

[Standalone CPU probe](support.cpp), one original **layered** W-illus
pose f51 at 1920×1080, no gradient substitution or merged isolation.
Use the pinned `5197ba019:spikes/s1` display-list parser, scene tree,
device-path builder, R256 sample interval and paint routines and
Gaussian weights. No renderer target, timing or production key.
Compare four traversals through the same operations. This is a
test of execution **after** transforming paths, not a claim of
eliminating input discovery or a change to coverage quality.

* **rect**: strong rectangular control, **not** full-screen per layer.
  Use the viewport-clipped bounds of transformed flattened paths and
  the returned child bounds. For a clip without a filter crop to the
  clip box early. Bound the horizontal, vertical and output domains
  separately. Do not visit taps beyond the input rectangle even
  when the output needs a halo. The historical spike also knows
  per-layer rectangles; the relevant comparison starts there.
* **boxes**: union per-draw rectangles as disjoint intervals on
  each row, including the child output spans. No test of pixels,
  masks or colour required for scheduling.
* **hull**: on each row, one enclosing interval of the actual fill
  commands, with one interval also for each later stage of that row.
* **span**: union of those fill commands as disjoint intervals.
  Support is geometric, not a scan for nonzero final alpha. A large
  bounds box containing holes is not intrinsically expensive here;
  many short separate intervals can be.
* **canvas**: fully initialized, scanned and filtered dense targets
  on the small controls. Not run at 1080p; retaining all such images
  for comparison would itself exceed the guest memory limit.

All modes generate identical direct paint instructions within the
requested domain. Generate R256 sample runs on active path rows.
Sort touched x endpoints once per draw-row, XOR the corresponding
lane changes and emit uniform-mask spans. Do not first clear a
full row per draw. A multiply covered pixel expands to 256 distinct
sample positions only when needed (a partial mask); the other sites
use a single value. Preserve authored order and premultiplied
source-over, paint gradients at pixel centres, and average the
samples in double then store float. Each child is a resolved
pixel image. A missing child site means transparent, **not** an
uninitialized scratch load. The root is initialized at every site
with the opaque header background, including in an empty row.

## Following support through a filter

Keep separate sets C (content), H (intermediate), V (blurred) and
O (published layer), each intersected with the canvas. Expand C
by the horizontal radius to make H, H vertically to make V. For
a translated shadow, O includes both C and the shifted V; for
a blur it needs V alone. Intersect with a clip box only after a
filter, multiply by actual sampled clip coverage, then apply layer
opacity. A clipped child supplies its O to the parent; **a child's
clip must not truncate the parent's halo**. At 1080p the offsets in
this input are integral, checked. A fractional translation needs
the appropriate resampling and extra support. Filters with nonzero
response on zero input are not covered.

For each output row zero only the accumulator intervals, then visit
each kernel tap in order. Translate a defined row of the input into
the horizontal destination or visit the corresponding input row
vertically. Accumulate only those ranges. An omitted term in a dot
product was zero, not an approximation to a small Gaussian weight.
Compute all four channels for blur, alpha only for shadow. Preserve
the horizontal float store between double accumulators. Write each
defined output once; a parent scans only its child's returned
spans in the sparse arms. Omitting an explicit zero outside a
span must also survive the next **reuse** of the scratch memory.
The same content, H and V arrays start poisoned and are reused
across all layers without global resets. This saves clear/scan
work, not the virtual address span of the three arrays.

## What the counters include

One per-row initializer write counts a pixel's **base** and reset of
its expansion flag; expanded sample arrays are charged separately.
Resolve writes the same number of pixels to content. Child visits
include skipped zero pixels. Filter accumulator clears are in double
channel slots; H/V positions are pixel sites, taps are actual channel
multiply-add terms, blocks are tap-by-source-span visits, including
failed clipping. Support offers and sort comparisons are separate
from lane endpoint sorting. No conversion of those unlike costs
to time. Path discovery, masks and active row lists are common work,
not free savings. The exact comparisons of all sites including
implicit zeroes are checks, not part of producing the image.

The probe retains each layer for comparison. retainedB includes
capacity for returned pixel vectors, row headers and interval vectors.
It excludes masks, paths, pending stage intervals, input, allocations
and scratch. Three dense float4 scratch address spaces are still
99,532,800 B at 1080p (plus one-time initialization, row storage
and dirtying). The uniform/expanded row uses a further 7,864,320 B
of sample slots, plus base, flags, accumulators, clip row and
commands. The experiment avoids sweeping every address every layer;
it doesn't test a compact scratch allocator. Group trees are small
but orientations with very many subpaths may need large pending
interval lists. Clip coverage currently resets a full-width line
on active output rows; those writes are counted in clip.

## Checks

Compare **every float bit** of each returned isolated image and the
root against the stage-rectangle arm, using implicit transparent
values outside a row's intervals. Hash the root for identification,
not as the test. The arms share path and paint math. An independent
dense traversal of the tiny nested case allocates all 256 samples per
pixel, calls the pinned dense separable Gaussian, and compares the
root to the rectangle result. Assert changed foreground and actual
nonzero layer output, including the filtered halo outside the fill
and translated shadow outside the child clip. A later entirely
offscreen blurred child must return empty; the final untouched
corner must retain the background. A zero-opacity fixture would not
exercise those checks.

Synthetic adversaries at 384×216 use a radius-six alpha blur and
shadow offset (−3,+5). Nine separated unit draws exercise empty
rows and gaps. A single compound path puts two distant islands in
one path bound. A grid of small partly covered cells at five-pixel
spacing has overlapping halos. Finally half-pixel wide slits in
**every** column leave visual gaps but no empty sampled pixel.
Full-canvas execution is included on these small cases only.

* Nine islands: 2,131,344 taps in rect, 1,632 in boxes and 927
  in span. Only 15 content sites in span but 579 nonzero child
  results; charging only the drawn islands misses the shadow.
* Compound path: rect **and** boxes 2,120,481 taps, span 377.
  A separate bound per draw cannot see this gap.
* Crowded islands: 2,126,160 → 257,876 taps, but 5,574 →
  44,602 blocks and still all 82,944 vertical positions.
* Slits: all five arms 2,131,344 taps and the same base, H/V and
  output counts. Span adds 769,514 support comparisons. Raw
  geometric sparsity need not leave even a single skippable site.
* Nested: sparse traversal matches the rectangle result and dense
  independent root check, with 15,452 vs 120,937 rectangular taps.
  All 53 surfaces match the rectangle arm on the real pose.
  This is traversal equivalence, not a comparison with a full
  independently built production frame.

## Reproduction

`f46b73462`, [probe.sh](probe.sh) support, same trusted git archive
as [atmosphere](atmosphere.md) without resolve_cpu.cpp. Guest CPU.
The initial run at `35e809b87` had identical original counters and
hash but the synthetic group was value-initialized with zero opacity:
zero paint visits exposed vacuous agreements. Set group opacity
explicitly to one, add mandatory output and halo checks and the slit
case, rerun the whole study. [Corrected records](support.txt). Same
historical add_curve warning as the atmosphere study.
