# Direct child emission into a partially painted root

**A capacity result, not a bandwidth win.** On the original W-illus
f51 hierarchy, avoid keeping 103,345,192 B of simultaneous compact
direct child packets. A paged root sample partition needs 271,456 B
beyond the required output, plus at most 4,025,444 B of pending
returned-layer metadata and nested packets. The common working
scratch is separate. All 2,073,600 root float4s match bit for bit.
On interleaved subpixel slits, the partition instead exceeds the
entire child packet by more than 15×. Do not assume direct emission
is cheaper whenever the children are sparse.

## What changes the recommendation

* Original: 50 filtered siblings at the root, but just **795 partial
  root pixels** ever need distinct sample classes. At most two
  classes each, 143 later reset by a fully opaque input. The dense
  root output itself costs 33,177,600 B. Directory 162,368 B **inside**
  the 271,456 B figure. Largest single compact child 13,042,544 B;
  keeping only one at a time is a much stronger control than
  retaining the whole tree.
* 6,331,396 direct child pixels no longer require a separate store
  and fetch: 202,604,672 logical bytes. But there are now 8,389,825
  directory checks and 8,388,764 simple root updates. Those updates
  at a nominal float4 read and write are **268,440,448 B** across
  the output surface. Relative to keeping the root local and paying
  for one read/write pair per pixel, the difference is 202,085,248 B,
  nearly the same size as the avoided child traffic. This is an
  illustration of locality risk, not a subtraction of measured DRAM
  costs: pull does many updates too, but its base row can stay
  local. Full overwrites, cache policy and fusion all matter.
* No savings on filter work: 1,094,794,832 channel taps either way.
  Push visits 59,168,256 sample rows vs 59,168,000 for pull:
  direct root draws use the path row index (ceil of upper y plus
  one), which can include one more row than the pixel box (floor
  plus one). Both emit 124,768,724 sample endpoints.
* Reversing the two **same-group** glow and shadow siblings changes
  289,427 float pixels and **259,516** packed RGB pixels. Collapsing
  partial root coverage to mean contributions in the right order
  changes 323 float pixels but zero packed pixels here. Neither
  result justifies changing the order or the intermediate precision.
* Slits: all 82,944 root pixels diverge, up to four classes per site.
  20,649,024 B of partition state vs 1,337,412 B of child packet.
  Direct exact emission still matches. The mean shortcut changes
  every packed pixel. On the tiny nested fixture direct emission
  also matches and the mean shortcut changes 30 float pixels but
  no packed ones. Code comparisons use the opaque output's RGB
  rounded to nearest after multiplying by 255 in double.

## Question and alternatives

The [support probe](support.md) returned compact child layers but kept
all of them so the parent could visit every row in paint order.
Can that whole intermediate interface go away? Reuse the exact span
geometry and filter producer. Change **when** a resolved child pixel
is consumed, not how that pixel is filtered.

* Pull: materialize each isolated child, then render root rows in
  order using a row of divergent sample values. Sum the capacities of
  **direct child** packets required for this schedule, not the entire
  probe high water with nested images held for comparison.
* Push: walk the root items in their original order. Direct drawings
  still supply covered sample masks. For every isolated child, call
  the consumer with each output pixel as soon as its final float4 is
  known. This is a full-mask input regardless of the partially
  transparent colour inside that pixel: an isolated filtered image
  was already resolved. Keep nested children at depth two only as
  long as their parent is in flight. Release its output span table
  after use. This test uses a tree of depth at most two and one
  consumer; random reuse, edits and multiple consumers are separate
  questions. No depth or visibility reordering.
* Halfway option: execute one complete child, write and reread its
  compact image immediately, then discard it. It needs the **same**
  persistent parent state as push. The largest direct child is
  relevant to its peak, not the sum of all the siblings. It separates
  the gain from changing the traversal from that of avoiding each
  packet's transport.

## State at a root pixel

Start with the canvas background. A full-mask contribution to a
uniform pixel updates one colour. The first partial mask creates
an exception, indexed by an 8×8 page directory. Store an ordered
partition of **sample identities** into disjoint masks with their
current float4. Intersect each existing class with the incoming
mask. Leave its uncovered part alone; composite the covered part
once with exactly the reference float order. Full-mask opaque
coverage resets the partition. No limit other than 256 nonempty
classes, no opportunistic merging of nearly equal colours. On
finish, check that masks partition the 256 samples and reconstruct
the lane sequence for the reference double sum in index order.
Do not substitute a separately rounded weighted average. The
emitted root float4 plane doubles as uniform state.

The low-state control composites each partial draw immediately as a
mean premultiplied contribution, no sample partition. Repeated partial
draws can break this even in real arithmetic; a single partial draw
followed by full-mask inputs can also encounter rounding differences.
Measure it separately, never use it as the target of the exact test.

## Accounting and controls

* Compare every root float bit, not just final codes. Change the
  producer order and lifetime, but keep path construction, gradient
  evaluation, linear filter order, opacity, clip and child support
  unchanged. Test the original f51 and the small nested fixture from
  the support experiment. As a separate negative control on the real
  image, reverse **only** the neighbouring atmosphere blur and map
  shadow at the root, consuming the identical precomputed child packets.
  They share a motion group but not a z-order.
* Charge output separately: 16 bytes per pixel. stateB includes
  directory and page capacities, edge cell vector capacity and all
  partition array capacities. tableB is already included in stateB.
  fullLanesB is the alternative raw float4 payload for allocating
  256 sample values per partial root cell (ignores addressing).
  simultaneousB counts compact direct child pixel values and row
  metadata, largestB the largest such packet. maxPendingB charges
  direct layer output metadata during emission plus the compact
  packets of its nested children. Neither total is process RSS.
  Dynamic allocator metadata, vector growth transients, path
  tables, C/H/V scratch, support discovery, and the ordinary
  sample-row scratch used by children still matter. Comparison and
  early-mean images are extra diagnostic storage, not proposed state.
* A direct child site is emitted once in either schedule. Eliminating
  the packet avoids storing and then fetching a float4, **not**
  the cost of compositing. Push needs directory probes and repeated
  read/modify/write of the parent across layers instead of walking
  it one row at a time. No cache-hit, timing or bandwidth inference.
* The losing case starts from 384 vertical half-pixel slits at 384×216
  in a translated shadow group. Paint the same slits directly on
  the root before that group, then shifted by 1/8 pixel after it.
  Every pixel has a partial mask. This is a synthetic order and
  fragmentation test, not measured incidence.

For a consumer needing only this one root, prefer testing push
when the direct drawings have demonstrably sparse partial masks
and simultaneous child capacity is a real limit. Otherwise retain
the row-local control. A cost decision needs a real memory schedule
and its traffic, not another floating-point or motion-law variant.
No production renderer or preset changes.

## Reproduction

[push.cpp](push.cpp) at `9553ad6af`, [probe.sh](probe.sh) push.
Same standalone guest and archive as [support](support.md), with
the same historical add_curve compiler warning. The push arm
streams the direct layer result through a callback; the consumer
is not passed the control buffers. Only the order counterexample
uses the already materialized images. The controls retain their
own comparison data separately.

```text
case nested pose 0
pull paths 7 points 28 segments 28 itemRows 110 rays 16384 endpoints 30720 sort 435 cmds 188 peakCmdB 384 offers 673 cmp 867 merged 298 lists 451 empty 191 retainedB 44912
pull init 1939 root 1645 resolve 1939 paint 585 child 853 skip 0 expanded 77 lanes 16001 H 591 V 1117 accZero 3142 taps 15452 blocks 814 srcRows 955 out 2498 occupied 2498 clip 1720
matched 1645 rootChildSites 713 simultaneousB 14012 largestB 13172 maxInnerB 3320 maxPendingB 5084 taps 15452 sampleRays 16384 endpoints 30720
root visits 1144 lookups 1144 indirect 363 baseWrites 1091 partVisits 72 splits 34 reset 0 cells 34 maxParts 2 parts 68 tableB 2168 stateB 7480 fullLanesB 139264 outB 26320 earlyFloat 30 earlyCodes 0
case slits pose 0
pull paths 1152 points 4608 segments 4608 itemRows 249048 rays 63700992 endpoints 63700992 sort 497664 cmds 249048 peakCmdB 49152 offers 86785 cmp 769514 merged 1296 lists 1296 empty 0 retainedB 2672292
pull init 165888 root 82944 resolve 165888 paint 248832 child 82944 skip 0 expanded 165888 lanes 53084160 H 82944 V 82944 accZero 165888 taps 2131344 blocks 5574 srcRows 5574 out 165888 occupied 165888 clip 0
matched 82944 rootChildSites 82944 simultaneousB 1337412 largestB 1337412 maxInnerB 0 maxPendingB 10308 taps 2131344 sampleRays 63700992 endpoints 63700992
root visits 248832 lookups 248832 indirect 248832 baseWrites 0 partVisits 414720 splits 248832 reset 0 cells 82944 maxParts 4 parts 331776 tableB 529472 stateB 20649024 fullLanesB 339738624 outB 1327104 earlyFloat 82944 earlyCodes 82944
case original pose 51
pull paths 10057 points 430635 segments 3316786 itemRows 243451 rays 59168000 endpoints 124768724 sort 3540348 cmds 1078941 peakCmdB 49152 offers 1937266 cmp 12852224 merged 103757 lists 177910 empty 128310 retainedB 141779848
pull init 6592805 root 2073600 resolve 6592805 paint 15537555 child 6653392 skip 89769 expanded 364298 lanes 174846717 H 5016818 V 6279859 accZero 17422437 taps 1094794832 blocks 1854339 srcRows 1148221 out 8726992 occupied 8637223 clip 1832006
swappedGlowShadow float 289427 packed 259516
matched 2073600 rootChildSites 6331396 simultaneousB 103345192 largestB 13042544 maxInnerB 3978956 maxPendingB 4025444 taps 1094794832 sampleRays 59168256 endpoints 124768724
root visits 8440164 lookups 8389825 indirect 5139 baseWrites 8388764 partVisits 1041 splits 795 reset 143 cells 795 maxParts 2 parts 1447 tableB 162368 stateB 271456 fullLanesB 3256320 outB 33177600 earlyFloat 323 earlyCodes 0
```
