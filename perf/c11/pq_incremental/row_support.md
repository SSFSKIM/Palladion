# Optional original row masks without a previous evaluator

8c76432ff, private `PQ_ROW_SUPPORT=1` in the Worker trial. Baseline
[direct producer](worker_rows.md) 6bf4d6202 remains the delivery pin.
C11's independent CPU join at 91746e7e3 put 54.6% of its 16-shot excess
writes on **standing_wave**. A whole rectangle for a thin, oscillating
stroke includes most of the space above and below the stroke. Recomputing
the old outline from a snapshot, as on the prior [4K experiment](order.md),
would require bringing back an input we removed.

### Storage and refusal

Use the same 4 MiB per shot, same slot directory, chronological group
choice and digest domains. Required records grow from the front of the
arena. Optional records grow down from the end. **Required always wins**:
neither its capacity tests nor width selection see the optional allocation.
One high 24-bit field in the existing width word holds a directory offset
in 32-bit words (zero means none). Thus at most 64 MiB with this option.
A directory has one word per original draw, each zero or an absolute
address. Its entire payload lies at higher addresses. If later required
writes overtake even the first word of a directory, ignore that whole
entry and use its ordinary boxes. No relocation, evicted-pointer walk
or extra old resources. The monotone required cursor and the incremental
seed-then-revise order matter. A hold shares its predecessor's entry.

On a materialized seed with individual groups, consider boxes occupying
at least floor(grid / 16) cells in paint order, subject to remaining
capacity. The [guarded outline proof](outline.md) walks already expanded
straight contours, including horizontal edges and implicit closes, and
retains the signed crossing prefix for the gaps. Save one u32 per covered
strip row at 1080 or two at 2160, including zero rows inside the box, only
if more cells are spared than there are mask words. Those choices govern
**cost only**, never whether an omitted cell is safe. A curve, range or
work refusal keeps the box. Each pass gets at most eight grid equivalents
of outline work per position (admitted verbs, box cells, segment-row visits).
That unit omits the directory scan, mask popcounts and copying, allocations,
and all ordinary matching, preparation and raster work.

For an unmatched original, mark its retained row support if available.
For a matched original, intersect the same support with the dirty set
before gathering the current draw. Changed current draws use the same
bounded outline test on their expanded geometry; no requirement that
an old mask exist. Mark every possible contribution, *including*
edge-only changes to Hybrid complexity, not just nontransparent samples.
Never test output data. Preserve the prior admission limits, painter's
order, transparent replacements, source checks and ID refusal.

### Verification

The previous policy failed the new hollow-panel control: changing a
large thin frame dirtied its entire interior. The optional arm must leave
an interior paint untouched and match fresh pixels. A second seed in
a tiny arena deliberately overwrites the first optional directory:
the first slot must still have its primary witness and refuse the broad
old box rather than trust the overwritten mask.

As with the earlier producer, every local decision checks the compact
strip program against stock selection plus compaction and the composed
result against an independently fresh full program. The proof never sees
those controls. Independent static review of the mask changes found no
incorrect admission under the [fixed domain](description.md).

At **3840×2160**, standing_wave 672–689, pixels mode, cold 18-position
book (not the full-shot share): 18/18 local and resolved colour and
sample alphas matched fresh. 15,475 / 583,200 cells vs 466,288 in the
box-only auto arm, which had 14 old-budget refusals. Every candidate
still prepared all active draws: all three incremental alternatives
and fresh built 194,570 segments on revision. Cold 774,662 outline units,
41,128 optional bytes inside 48,256 used bytes; 302,688 revision units.
This is a reduction in requested output, not an elapsed result.

### Reproduce the locality join

Use the [paired Worker driver](worker_rows.md), same 16 development shots
plus the separately named zoom edit and the exact C11 key streams. For
each pair generate rd-NAME.log without the option and mask-NAME.log with
`PQ_ROW_SUPPORT=1`; 1080, commands, full timelines. Both use the direct
assembler and the same mandatory witnesses. No ID service. All commands
must exit zero. In bash (`r` is the dedicated runtime):

```sh
p=perf/c11/pq_incremental
names=$(awk 'NR>1 {print $1}' "$p/description_inputs.tsv")
git show 91746e7e3:perf/c11/footprints.json.gz > "$r/footprints.json.gz"
python3 -I "$p/description_totals.py" "$r" rd $names --direct \
    --positions "$r/rd.csv.gz" > "$r/rd.tsv"
python3 -I "$p/description_totals.py" "$r" mask $names --direct --masks \
    --positions "$r/mask.csv.gz" > "$r/mask.tsv"
python3 -I "$p/row_support.py" "$r"
```

The final reducer checks original and edit package hashes, both ordered
IR key arrays, positions and the original policy against C11. It excludes
adjacent holds and separately tracks the cases where only N1 changes.
Fewer writes than touched cells would be a contradiction; as many or
more is **not** a proof that the right cells were written. C11 measured
transparent CPU RGBA float bits, not final video, sample alphas or IDs.
Its probes are not input to the policy.

### The price of a recovered hit

Standing_wave 1080: **355,141 vs 2,333,766 cells** (9,396,000 fresh).
C11 measured 298,370 touched, so the new proof removes 97.2% of the
excess, not 97.2% of the remaining work. The maximum local patch is 494
cells. The 1,160 changed non-holds split into 1,159 local and one
all-changed fallback. **147 extra hits now need the old colour source.**
Of the 1,978,625 writes saved, 853,944 come from positions already local.
The other 1,124,681 come from converting exactly 147 all-selected misses
to 66,019 local writes instead of 1,190,700 fresh. If a consumer cannot
obtain those additional sources cheaply it can still take the first
saving. File-part boundaries decide the marginal decode cost.

The seed stores 3,606 masks plus directories in 720,228 optional bytes,
1,582,084 total. This takes 31,967,014 additional outline units on seed,
9,228,284 on revision, 17,550 directory reads and 56,433 mask-row reads.
The probes increase from 199,727 to 276,435. Warm segments barely move:
11,147,219 vs 11,157,526; 650 local plans still prepare every active
draw. So despite the avoided writes, **do not infer a speedup**. The
camera_pixels edit still refuses all 45 changed non-holds, with 257,529
extra cold units. The same 672–689 wave positions as the 4K challenge,
within the full 1080 timeline, cost 6,073 vs 45,100 cells.

### Whole set: keep this optional

[Joined rows](row_support.tsv) from 8c76432ff. Across the 16 ordinary
development pairs **every one of the 990 smaller updates belongs to
standing_wave**. No update got larger. All projected IR key arrays,
package hashes, previous routes and counts matched 91746e7e3. Fresh
command checks passed and the three other control arms retained their
earlier costs. The total drops from 5,377,891 to 3,399,266 headers
and output cells of 67,424,400 dense. C11 measured 1,650,794 touched.
This closes 53.1% of the gap. Add 117,352,800 cells to both alternatives
and the dense baseline to charge producing the original once. The
separate zoom edit is still at 2,057,456 for 137,012 touched.

The comparison is much less attractive on CPU. 108,943,074 additional
cold outline units and 10,227,274 on revision. 37,975,910 segments remain
from 37,999,141; 3,485,929 draw-row sweeps from 3,574,711. Subset bridge
bytes **increase** from 82,961,016 to 87,522,072 as dense misses become
full-selection patches. Cold proof alone on physics costs 31,617,357
units without avoiding a single write. Of 12,776 optional masks written
on the 16 shots, some are later overwritten: 483 probes on flask and
314 on physics found their entire optional directory unavailable. The
ordinary witnesses still fit. `cold_bytes` reports the union of arena
bytes used, `extra_bytes` counts optional material written including later
overwrites; do not add them. `lost` counts lookups, not lost records.
No holds are counted as changed-cell opportunities.

Use the unmodified direct producer as the timing comparator. For a
separate pressure case, compare the optional arm on the wave with cold
and revision costs, including any extra decoded inputs. No blanket
deployment or workload-name selection follows from one winning edit.
The delivery integration at private 81b121ca5 used **6bf4d6202**, not
this optional row policy.
