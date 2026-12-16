# Whole-shot pressure on the direct producer

The [direct file proof](SCREEN.md) needs 18 FFV1 histories at once.
**Do not generalize that slot limit.** 101 of 299 affected parts on the
three available edits would overflow it. Keep 10×10 as the verified file
control; compare a wider bank with staging the excess, and compare grids
at the same *total bytes*, not the same slot count. Each slot carries an
encoder and persistent entropy state as well as its picture buffer.

## What ran

Private, serial CPU only, no device or codec. A fresh four-MiB support
book for each complete original. Check both package hashes and both
ordered projected IR streams against the frozen Worker comparison at
`39794df1d:perf/c11/pq_incremental/description_inputs.tsv` and corresponding
C11 key files. These three shots are the available subset, not a random
sample. Re-prove changed holds; the study doesn't elide holds inside
a selected part. Empty source and final parts have different meanings:
a clean part needs no positions, but every selected history runs from
its keyframe to the actual part end, even over unchanged positions.

At 10×10, reassemble every marked part using the same deferred producer
as in the file proof. Compare the full packed strip (including masks,
payloads, paint slots, commands and sample layout) to a fresh independent
complete expansion compacted to those cells. This checks preparation,
not that an omitted cell has matching pixels. That separate property
was exercised by the [earlier Worker replay](SCREEN.md) and the short
file comparison. The oracle uses the current description: this is not
a test of how the Worker evaluates the package. More than 18 histories
are permitted for this CPU comparison; it doesn't exercise a larger
encoder. No new acceptance policy.

For the two finer grids the screen only projects measured dirty **IDs**
onto aligned regular rectangles. It neither assembles their wider strip
programs nor submits packets. Slot and area arithmetic alone cannot
predict codec work or file size. The packed output may reach a texture
extent limit separately from any codec limit.

## Reproduction

On the assigned Linux CPU host in tools/env, release configured with
`PLD_PRIVATE_WORKER=ON`, build only `pq-bands`. Use `video` for the
hash-verified originals, edits and corresponding NAME.keys.gz files;
use a fresh `out` directory:

```sh
for s in physics illustration recap; do
  build/release/bin/pq-bands "$video/$s.pldn" "$video/$s-edit.pldn" > "$out/$s.csv" || exit 1
done
python3 -IB cpp/media/tests/sparse/bands.py "$out" "$video"
```

The first table totals work on affected positions only, aside from
`positions`. `fine` is the proof's dirty 64×4 cells, `wide` all cells
in replaced histories, `prepared` expanded draws, `visible` current
draws, `segments` flattened segments of the widened producer, `full`
those of the dense comparator, and `gathered` snapshot bytes for subsets.
The earlier short excerpt used its own book; a separate check compares
the footprint counts in this whole-shot book.

In the second table `cells` is input with all slots available; `charged`
substitutes the full picture for each position of an over-cap part.
`dense` charges every affected position. These are alternative raw-input
models, not benchmarks. `parked` instead counts extra cells to stage
temporarily if the excess histories are encoded in later batches. Keep
the last position alive and store the excess of all earlier positions;
`peak_parked` counts the largest single part's staged cells. Account both
a write and a read, delayed packet output, compressed buffer occupancy,
the simultaneously live last readback, encoder state and six deep pins.
A full batch finishes on a key interval. A short last part instead needs
new contexts for the `late_slots` in excess; a partial history cannot
be reassigned just because the producer finished a part. The staging
option is modeled only.

## Evidence

All six package hashes and 2,909 ordered keys per version matched. For
1,793 positions in 299 affected parts the widened strips matched complete
expansion. The 10×10 producer prepared 149,298 of 504,867 visible draws,
flattening 26,533,840 segments versus 55,430,772 if every affected
position were expanded in full. Same holds in both, no timings.
The full-shot book selected 17/18/17 slices in the physics excerpt;
the finer projections need 32/30/32 or 52/46/52, respectively.

Without a slot cap, the finest projection saves 37.4% of the 10×10
input cells but requires 93,335 vs 33,146 codec submissions. Even the
finest still exceeds the 902,261 fine demand cells. Tighter images
per slot do not imply lower total memory. At 10×10 and cap 18, staging
4,050 extra cells at peak would take 4,147,200 bytes RGBA or 1,555,200
NV12, plus the other costs above. This is an alternative to dense
fallback on 605 positions, not evidence of a faster encoder.

```text
shot	positions	affected	fine	wide	prepared	visible	segments	full	gathered
physics	1110	936	501163	1256796	43033	90714	16961650	23354111	10040432
illustration	360	90	42282	96714	10882	199530	1061605	12573196	1324388
recap	1439	767	358816	1331316	95383	214623	8510585	19503465	11105236
grid	cap	parts	peak	fallback_parts	fallback_positions	cells	charged	dense	parked	peak_parked	late_slots
10x10	18	299	28	101	605	2684826	6374052	14523300	274185	4050	10
10x10	24	299	28	60	359	2684826	4780458	14523300	95256	1620	4
10x10	32	299	28	0	0	2684826	2684826	14523300	0	0	0
15x15	18	299	46	275	1649	2008224	13420836	14523300	729612	5040	28
15x15	24	299	46	229	1373	2008224	11404692	14523300	448668	3960	22
15x15	32	299	46	91	545	2008224	5596452	14523300	165276	2520	14
15x15	48	299	46	0	0	2008224	2008224	14523300	0	0	0
30x15	18	299	79	291	1745	1680030	14142600	14523300	921942	5490	61
30x15	24	299	79	285	1709	1680030	13866552	14523300	764910	4950	55
30x15	32	299	79	270	1619	1680030	13185396	14523300	563184	4230	47
30x15	48	299	79	189	1133	1680030	9602280	14523300	230022	2790	31
30x15	64	299	79	62	371	1680030	4162536	14523300	79290	1350	15
30x15	96	299	79	0	0	1680030	1680030	14523300	0	0	0
```
