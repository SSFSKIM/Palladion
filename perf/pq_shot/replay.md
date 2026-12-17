# What has to survive a colour edit?

[Joint membership](slab.md) separates area from paint. But the area
histogram by itself doesn't tell a random reader which paints to use.
Measure two self-contained placement streams on the interacting sites
only. The caller supplies the same indexed palette, alpha and background,
the image size, and the stream type. A recolour changes RGB only. No
opacity, visibility, geometry, entity, exposure or backdrop edit is
authorized by this representation. It is a private alternative colour
model, not an engine product.

## Representations

[replay.h](replay.h) writes actual bytes for these record bodies and
reads them back in shuffled pixel order for both palettes. The numerical
target is the same in-memory evaluation as the [local trace](trace.md):
Q24 source-over at each draw, then double accumulation of area or
point weights in increasing original membership-word order, round
back to Q24, composite on the background and pack. No unlimited-precision
algebra or reassociation. Each method is compared with its **own**
fresh result; the point and area models visibly differ.

* **Local.** Per-site list of draw ordinal deltas with a bit for
  uniform fill. Each term has a membership word of ceil(edge count/8)
  bytes. Read top-down to the first opaque included draw, then blend
  that suffix bottom-up. A separate consumer doesn't need global
  stack values. A pathological palette still has the same access cost.
* **Global.** Start from the same reverse cut. Intern the exact ordered
  paint stack as (prefix, draw ordinal) nodes with root 0, not by a
  colour coincidence. Serialize both integers and store just a node
  number instead of a word in each term. Evaluate nodes once in
  topological order into one 16-byte Q24 RGBA each including the
  transparent root. Preserve term order and repeated terms. If every
  positive-area word has the same node, one unit term suffices: mass
  differs from one by <1e−10, at most 0.00168 Q24 units even at full
  colour. Under 4,096 nonnegative binary64 additions and products
  leave the total error safely below half a Q24 unit.
* Both use unsigned base-128 variable integers for counts, deltas
  and nodes. Point weights take one byte; continuous weights use
  eight bytes. Omit the last weight only if 1 minus the preceding
  ordered sum returns that weight exactly. No dependence on a new
  palette being similarly coloured, and no exception repair.
* Addressing uses the smaller of sorted 32-bit pixel numbers and a
  bitmap with a 32-bit cumulative rank per 64 pixels. Check both
  lookups. Add a 32-bit start offset per variable-length record.
  The same 16-bit index per site selects a tuple of four exact Q24
  alpha fields computed at raw lanes 8,24,40,56 from the actual
  ordered paint list. An arena with >65,536 distinct tuples would
  require a wider index. No coverage reallocation for those labels.
  The labels are *not* entity IDs. No test of the engine's sample
  selection or output conversion is implied.
* **Finished** is the same address index and alpha table plus one
  fixed four-byte packed pixel per site, no variable offset. It
  cannot be recoloured. This is not a full-frame byte count.

Compare total representation sizes, the warmer global total including
evaluated Q24 nodes, and edit work. A cold isolated lookup into a
global book as tested first evaluates the whole dictionary; the local
stream does not. The diagnostic retains maps, both fresh and serialized
forms, references and verification data. Wire sizes exclude container
headers, lookup scratch, palette memory common to all treatments, and
allocator overhead. No throughput claim from fewer blends.

## Result

**Intern paint stacks for repeated palette evaluation, not for a
single cold lookup.** On flat art the global area representation
saves only 733,529 bytes cold, 511,769 including its hot values. But
instead of over a million Q24 blends per full repaint it has 13,859
node evaluations plus 366,304 weighted lookups. Whether this wins
depends on lookup locality and the number of edits. Do not replace
finished-picture retention when the palette is fixed.

Private `72329b0f9`, runner argument `replay`, GCC 11.4. Warnings for
unused functions from other experiments in the shared TU. Both
addressing schemes agreed and both record decoders matched every
fresh packed result at every shuffled site for both palettes; alpha
table reads matched the original tuples. The underlying area controls
are those in [trace.md](trace.md). Original palette and one full
nonlinear recolour, not sparse-edit behavior. Area and point are
distinct numerical targets.

| f51 | Sites | Finished bytes | Local bytes | Global bytes | Global incl values |
|---|---:|---:|---:|---:|---:|
| Math area | 1,571 | 15,934 | 43,866 | 39,155 | 39,619 |
| Math point | 1,571 | 15,934 | 26,951 | 22,272 | 22,736 |
| Flat area | 112,575 | 1,064,266 | 5,214,793 | 4,481,264 | 4,703,024 |
| Flat point | 112,575 | 1,064,266 | 2,819,187 | 2,042,409 | 2,247,881 |

Flat art has **one** distinct four-alpha tuple; math has 14. The
literal table uses 225,166 bytes on flat art. A constant-table flag
could save 225,150 bytes in every flat column (before the flag);
this is a projection, not the tested reader. All addresses cost
388,800 bytes there and 6,284 on math. For several finished versions
one should share this index and alpha table too. With the same
common overhead removed, one flat version costs 450,300 bytes vs
3,867,298 and 1,428,443 bytes for the cold global area and point
streams, respectively. That crosses at **nine** and **four** full
versions, or ten and four if keeping the evaluated nodes resident.
All 112,575 flat pixels changed on this particular recolour; do not
extrapolate to a history of sparse changes. A programme also needs
the indexed paints for each version and regeneration to publish it.
An output that cannot stream to the consumer still needs its
destination. No comparison to a video codec.

| f51 | Local suffix blends | Node evaluations | Weighted node reads | Last weight omitted |
|---|---:|---:|---:|---:|
| Math area | 1,705 | 28 | 3,258 | 966 |
| Math point | 1,643 | 28 | 3,141 | 1,571 |
| Flat area | 1,083,260 | 13,859 | 366,304 | 46,546 |
| Flat point | 957,945 | 12,841 | 322,112 | 112,575 |

For **construction** of the flat area dictionary, the reverse cut
inspected 1,715,057 layer entries and inserted or looked up 1,083,260
(parent, draw) keys. Only 51,249 bytes survive in the serialized
node table; 3,365,749 bytes are the global pixel terms. Of the latter
2,558,064 are the double weights alone. Fresh placement, trace
discovery, local integration and point labels still have to be
built. Reducing the dictionary further addresses very little of the
remaining footprint. The hot random-access reader decodes a record
without earlier pixels; it doesn't model cache-line traffic. The
reverse-cut control, rather than all 1,598,354 naive area blends, is
the comparison to use.

## Additional output

`point=0` means joint area. `probes` counts reverse layer
inspections during building, `linkLookups` dictionary attempts.
`dirty` counts packed changes on the palette edit; `constant`
counts multi-term sites collapsed to a single equal stack.
`peakKiB` includes the two-axis checks, live dictionaries, both
streams, references and validation, not just the result tables.

```text
math pixels=1571 addressesB=6284 labelKeys=14 labelB=3366 finishedB=15934
math point=0 terms=3264 probes=4890 linkLookups=1705 nodes=28 constant=6 omitted=966 dirty=1543 loads=3258 directBlends=1705 directB=27932 compiledB=23165 nodeB=56 offsetsB=6284 warmB=464 localTotal=43866 dagTotal=39155 liveTotal=39619
math point=1 terms=3152 probes=4724 linkLookups=1643 nodes=28 constant=11 omitted=1571 dirty=1517 loads=3141 directBlends=1643 directB=11017 compiledB=6282 nodeB=56 offsetsB=6284 warmB=464 localTotal=26951 dagTotal=22272 liveTotal=22736
parallax pixels=112575 addressesB=388800 labelKeys=1 labelB=225166 finishedB=1064266
parallax point=0 terms=366304 probes=1715057 linkLookups=1083260 nodes=13859 constant=0 omitted=46546 dirty=112575 loads=366304 directBlends=1083260 directB=4150527 compiledB=3365749 nodeB=51249 offsetsB=450300 warmB=221760 localTotal=5214793 dagTotal=4481264 liveTotal=4703024
parallax point=1 terms=322528 probes=1523341 linkLookups=957945 nodes=12841 constant=354 omitted=112575 dirty=112575 loads=322112 directBlends=957945 directB=1754921 compiledB=930922 nodeB=47221 offsetsB=450300 warmB=205472 localTotal=2819187 dagTotal=2042409 liveTotal=2247881
peakKiB=444180
```
