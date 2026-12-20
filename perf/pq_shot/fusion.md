# No-view resolve and shutter fold from a retained strip program

**Keep the tight changing atlas as the reference. Don't fuse eight
whole 64×4 resolves per thread.** The seven later steps buy at most
32.68 MB/frame of eliminated record traffic on the steady workload.
Three extra 32-bit spill/reload pairs per step on all launched lanes
already lose that. If testing fusion, keep opening separate and try
**one 4×4 cell across several poses**, not one thread walking eight
wide lists. A 3+4 split leaves 23.34 MB/frame of margin before
differential input, dispatch and occupancy costs. This is a costed
source comparison, **not** an executed shader or a speed result.

## Measured basis and what can be inferred

Private integrated CPU result `f17d2faf1`, advisor reports :329–330,
`12a7f9af4:docs/doperpowers/ledgers/2026-12-20-cubic-shutter.md:182–202`,
`cpp/render/regions/tests/grid_test.cpp:115–158,179–214,517–576`.
Same [package and output](no_view_fold.md), now with the timed N1
file SHA-256 independently matched by its owner:
`3ae5f41db69abddc807aaf512f6256a381cca4fd6f3b76e1ea26707d14dcf4e9`.
15 real 1080p frames, 8 steps, fresh product path. Retained tests
4/4 including seeks and failure controls, same page and fresh RGBA
digests and passing encoder checks. **New plan**: ordered alignment
and 8-wide support under explicit Tier0 width neutrality; the
[previous common-directory inference](no_view_fold.md#why-the-common-mask-is-enough-here)
does **not** carry through this narrower held mask.

| Frame | Active 8×8 | Resolved sites, all steps | Loaded Y5 | Output mask sites |
|---|---:|---:|---:|---:|
| 0 | 2,641 | 1,607,168 | 1,217,024 | 199,072 |
| 1–14 each | 2,641 | 1,610,240 | 1,220,192 | 198,976 |
| Sum | 39,615 | 24,150,528 | 18,299,712 | 2,984,736 |

Only two installs (2,287 then 2,337 positive fills), 118 program
hits, 4,624 fetches. Retained peak 6,032,092 B. Materialized
24,679,744 B = 5,548,088 + 5,672,936 packed word arrays + 109,776
+ 119 × 112,176 palettes. The 32 B difference from each program
size in `253979aff:perf/c11/pq_incremental/n1/exposure.tsv` is the
four sample positions (`resource.h::program_bytes`). Neither an
upload measurement nor eight identical pictures. Every hit can
change paints. The 600-frame alignment census (1,550,460 active
tiles, maximum 2,641) does not give later per-cell costs.

**Hot frames 1–14.** All eight calls bind the same immutable command
and coverage arrays. Opening keeps every raw column; steps 1–7 use
that same byte AND the current active map. Thus the output union
is opening, U = 198,976 sites. Later each reads
V = (1,220,192 − U)/7 = **145,888** sites, 4,559 8×4 pages.
53,088 held ink-candidate sites take only opening. Don't use all
169,024 active-map sites as actual later loads. The unpruned
program occupies 816 nonempty 64×4 headers: the earlier run had
all eight masks equal, 1,671,168/(8 × 256) per step. Same stock
program and unpruned spans here. Therefore later each selects
(1,610,240/256 − 816)/7 = **782** wide groups or 200,192 lanes.
These are counts, not proof that the selected indices persist from
frame to frame. Frame 0 changes program; don't infer V there.

## What a pixel-major fold can pay

Y5 is a 16 B raw record. Charge one write and one read if stored
tightly, even if the actual hardware would keep the read in cache.
On the aligned input `0e3b19980` selects physical 8×4 pages inside
the original wide program. Use that *tight* price, not just
f17d2faf1's 64×4 stores. No execution of the tightening assumed.

| Uncompressed Y5 boundary | Measured-site wide price | Tight price |
|---|---:|---:|
| First 15 frames, all steps | 679,203,840 B | 585,590,784 B |
| One hot frame, all steps | 45,286,912 B | 39,046,144 B |
| One hot frame, later seven only | 38,760,960 B | 32,678,912 B |

The last row is the defensible prize if the opening grid remains
available for held ink, current picks or another reader. Keep
opening's 3,183,616 B Y5 and its IDs common. Even on a hot hit,
`retained.h::View` expires on the **next build**, including failure.
Resolve opening before the short donor can disappear. Snapshot the
seven later palettes (785,232 B) and pin or upload the shared words
once until all work and retries finish. Never queue borrowed views.
A program miss inside those seven invalidates that sharing; split
or use the atlas. Copying seven extra full word streams adds
39,710,552 B, more than even the all-step tight budget. Don't charge
a CPU copy against GPU bytes as though they had the same rate.

For immediate 64×4 fusion replay steps in order, stage once per
wide group **per step** just as the producer does, and fold as each
half record becomes available. The 32,678,912 B allowance is only
23.32 B per later launched lane-step, or 32 B per demanded one.
Three extra scalar round trips cost 24 B, a spilled 32 B open state
costs 64 B per round trip. These are *differential* costs relative to
resolve plus gather, not register predictions. Against the wide
staged control even an extra 8 B command pair fetched independently
by each of 256 lanes on every command costs at least 33.91 MB
**per later pose** before caching (command bound below). Do not
read that as physical traffic or give fusion exclusive credit for
sharing input words that an atlas writer can also share.

An elapsed-time test needs the atlas path's **exposed** store/read
time, not its logical byte count. At an illustrative sustained 300
GB/s and complete serialization, deleting the later boundary buys
108.93 µs/frame; the split below buys 77.81 µs. At 50% exposed
halve those budgets. Add any saved launches, subtract extra setup,
cuts, lost parallelism, staging and spills at their own rates. If
a required capture or second reader still needs later records,
the corresponding writes cannot be saved.

## Why wide temporal replay is the wrong unit

The relevant GPU loop is `f17d2faf1:shaders/tier0/tier0_resolve_common.slang`,
especially Pixel.apply and resolveTile. At width 64 **all** 256
threads participate in three barriers per 64-command chunk (3,584 B
of shared commands + paints). No early exits for held or clipped
lanes around those barriers. Keep the 4×4 classifier, mask bits,
fixed overflow/tie rules and current opacity; six fragments alone
are 36 scalar words per complex site, besides points, simple colour,
offsets and temporaries. An in-thread fold carries another eight
words across resolutions. The existing `shaders/overlay2d/bind.py`
at `822ddea49` fuses **lists**, not poses.

A conservative source bound for this package, not an arbitrary path:

* Full program: C = 25,263 commands. In the matched first-exposure
  comparison above, the Buckets/Rows relocation visits every command
  exactly once (`target.cmake`, `resource.h::relocate`); the stock
  strip source has the same SHA at f17d2faf1. Subtract 8,100 four-word
  headers, 8,100 list indices and 2C command words from 5,672,936/4.
  This leaves D = **1,327,208** coverage words. With aligned width,
  the sweep stores each nonempty MASK/ALPHA payload once; splitting
  a span divides its columns, not its data.
* `cpp/ir/tests/py/bench_builder.py:28–58`: one baseline per group
  row, at most eight groups per baseline, 135 px between rows,
  centres spaced 16.2 px **within** a group, radius ≤9.45 px. No
  geometric animation. Even allowing 0.1 px each side for placement,
  subdivision and the 0.01 px piece guard, span width <20 px
  (`regions/src/composite.cpp::columns` bounds the float evaluation
  term below .004 px). One 4×4 cell intersects at most two such
  centres' footprints per group (4 + 20 < 2 × 16.2). One draw
  contributes at most once in a cell: sweep emits one of empty,
  FILL, MASK or ALPHA, with disjoint interior gaps. Thus ≤16
  commands per cell, ≤256 per wide header and ≤8,192 coverage
  words per wide header. Use actual list counts as the admission
  guard elsewhere.
* Removing 34 unselected wide groups can therefore leave **no
  fewer** than C′ = 16,559 commands and D′ = 1,048,680 coverage
  words across the 782 selected groups. At least one group costs
  at least the average of any nonnegative weighted sum. The same
  group replays on every later step; cutting the grid into smaller
  batches cannot reduce that group's depth.

Stress-test, **not an applicable calibration**: extrapolate the
existing provisional Apple fused row at
`822ddea49:cpp/render/overlay2d/src/cost.cpp:315–322` to repeated
work (47 µs/command, 1.7 µs/data word). For a wide temporal group
the worst charge is ≥ n(47C′ + 1.7D′)/782 µs even without fixed,
depth or fold terms. At n=7 that is **22.92 ms**, at n=8 **26.20
ms**. The former exceeds the 8 ms default; the latter even exceeds
the 25 ms hard ceiling. `f17d2faf1:cpp/graph/include/palladion/graph/registry.h:176–197`
distinguishes lowering one over-bound chunk per finest unit from
refusal; Vulkan core defaults to unbounded. These numbers reject
blind reuse of this row, not the physical feasibility of a kernel.
A temporal dispatch needs its own worst group, fragment work,
thread depth, ordered closes, actual chunk count and calibration.

## A more discriminating candidate: cells across time

On the common full program, expand each wide command into an ordered
8-byte posting per touched 4×4 cell: paint/op and adjusted absolute
coverage offset (MASK +8 words/column, ALPHA +2). Retain the original
complex bit separately. The 13,190 draw-row visits in the same full
program times at most six cells per draw-row (width <20) give
**79,140 postings maximum**. A 129,601-entry u32 prefix with the
complex bit in the high bit, plus postings, costs ≤1,151,524 B.
Even adding that to 6,032,092 B fits the 8 MiB retained limit
before allocation slack. Build only on installation of a reused
program, check actual capacities, and count scan, prefix, emission,
upload and transient scratch. Rebuild the active worklist from
unpruned support on each exposure, including both 4×4 halves of
each 8×4 page. A 16 B descriptor per cell can carry the output
coordinate, posting start, count/class and opening index.

* 9,118 cells per later pose. One 64-thread group per cell handles
  16 sites × 4 instants. First batch loads opening then processes
  1–3 (fourth slice idle in resolve); second processes 4–7. Stage
  one list and coverage, **different paints** per pose, preserve
  order and all point fields. With 16 postings the group needs
  at most 128 B commands, 2,048 B coverage, 3,072 B paints and
  1,024 B shared packed results = 6,272 B before padding. Barrier
  after cooperative fetches before use and after publishing raw
  records; no lane skips a group barrier. Sixteen owners fold in
  order; no cross-group dependency inside a dispatch. Keep geometry,
  palettes and cell descriptors in checked addressable buffers, not
  eight copies of the existing 96 B push (128 B total limit). Declare
  all graph reads, writes and dependencies, with no hidden alias.
* Keep exactly [the verified compact state](no_view_fold.md) between
  batches: previous raw uint4, closed float3 and length. No early
  close at the split. Preserve the device's half conversion before
  comparison and shading, background sums, no contraction, encoded
  blend, linear average and final encoding. Opening-only pages
  close repeated opening, absent contributions are ordered zeros.
  Handle the different opening in frame 0 by actual indexed
  lookups (zero if certified absent); never assume opening covers
  the later union. Include every output pixel/pick or deliver the
  same mask, page order and background restoration to the same sink.
* On the same provisional stress scale the four-pose cell's existing
  resolve terms would cost at most 100 + 4×5 + 4×16×47 + 4×512×1.7
  + 16×0.7 + 32×5 = **6,780.8 µs**; a lane resolves just one pose.
  Not a certified bound for new work. Even a passing finest unit
  can mean thousands of costly dispatches under an overly loose row.
  Don't infer scheduling viability without a real row and brackets.

**Break-even against the tight control.** The intermediate is
4,668,416 B stored once and read once, vs 16,339,456 B of later
atlas written and read. Net margin **160V = 23,342,080 B**. With
the same cell projection on the materializing control, three extra
scalar spill pairs per live pose-site cost 24,509,184 B and lose.
Against an efficient wide writer with tight stores, use the following
independent bound on the change of input traffic:

1. For H active postings, two list reads and seven 48 B paints each
   plus two descriptor walks cost 352H + 291,776 B. Subtract at
   least 7 × 56 × C′ = 6,491,128 B of wide staged commands/paints.
   At H ≤ 79,140, even crediting **no** coverage reuse leaves
   1,684,152 B of margin. Count logical staging, not cache misses.
2. If wide reads coverage once per pose and cell staging once per
   batch, credit five fewer reads of the active words. At most
   32 words per excluded posting, hence at least
   max(0, D − 32(79,140 − H)) active words. The upper bound on
   extra input bytes now peaks at H = 37,665 (352H grows until
   5 × 4 × 32 B per posting takes over). It is 7,058,568 B,
   leaving **16,283,512 B**. Don't take this credit against an
   atlas writer that also shares the coverage. Neither margin
   includes the one-time projection, actual cache effects or spills.

## Against a retained resolved opening

The separate proposal at `5707f17a6:perf/c11/pq_incremental/n1/opening.md`
retains 4,234,500 B above the existing program including owner ranks,
and marks candidate pages from changed paint occurrences. Charge
that memory, reverse lookup, opening update and independent picks
to both arms using it. A later noncandidate means **opening**, not
zero. A positive-alpha program mismatch, failed admission or missing
anchor needs the ordinary control. This is a conditional comparison,
not measured incidence.

Count Q candidate page-steps over k=1…7, D actual differing page-steps,
I pages with candidates in **both** 1–3 and 4–7, and R of those with
at least one late noncandidate. Each page is 32 sites. With one
opening load per site common, in units of 512 B:

* Conservative overrides cost 2Q to write then read; comparing
  every candidate to the anchor first as proposed costs Q + 2D.
  Comparison wins on these terms only at D < Q/2. A writer that
  shares anchor reads across candidates deserves its lower charge.
* A split fold can finish pages that touch only one batch there,
  including ordered opening repeats on the other side. Pay 4I
  for state traffic and at most R additional opening reads for
  holes after the cut. Require **min(2Q, Q+2D) > 4I+R** for a
  positive conservative budget before staging and launch overhead.
  For one page changing at steps 2 and 5, conservative overrides
  cost four units; the split needs four plus potentially one
  reread. For all seven candidate and changing, it is 14 vs 4.
  As incremental-animation points out, Q ≥ 5(I−R)+2R: a crossed
  page has at least one early and either four or at least one late
  candidate. Thus R ≤ I/4 guarantees 4I+R ≤ Q even for D = 0.
  Equality buys nothing for the extra scheduling.
  If exact overrides are required elsewhere, don't count avoided
  writes. If cheap addressable anchor reads are shared, reprice
  both sides with the same assumption.

**Next test if authorized:** compare the same posted program writing
tight pages vs feeding the fold, retaining wide tight stores as a
third control. First record actual H, depths, per-cell coverage,
simple/complex counts and resulting dispatch cuts; reject on unmatched
raw words, splits, picks or final words, any unsupported binding or
excessive finest-unit charge. Then inspect register/spill and actual
device times including palette snapshots, posts and cold installation.
An additional resolved-owner proof that reduces V moves the budget
down by 160 B per omitted changing site; don't keep using this
ceiling after a stronger hot control lands.
