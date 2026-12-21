# Can the scene benchmark represent full chapter deliveries?

This audit covers existing Manim chapter files, **not** Palladion
timings. Its two questions concern compressed payload volume and real
revision scope. It cannot infer draw cost, lossless reuse, picture
quality or speed from an H.264 file.

[Closed-part replay](ripple.md) goes one step further: it decodes
twelve revision pairs and reconstructs one full chapter as lossless
video with the revised narration and presentation clock.

**Two consequences for benchmark selection.** The calibrated video
byte budget missed the other 104 chapters by 33.49%, even knowing their
lengths. Keep chemistry and physics separate. And include revisions that
move intact passages in time, alongside changes at fixed positions.
Matching at the wrong frame number misses substantial repeated work in a
minority of the real edits.

## Selection and predictions before collection

Use all numbered development chapters in the local index marked
platform-public by the ledger, math (calculus AB/BC, linear algebra,
real analysis) and science (AP Physics 1/2 and Chemistry). Exclude
the entire AMC 10 series and A1 projects. Use the local artifact named
by the last judge event, retaining escalations separately; publication
does not prove the served copy still matches. Never choose a repair
merely because that directory exists. Pair a judged repair with
the original in that workspace, not with every prior attempt. These
are production revisions, not a sample of future interactive edits.

- Predict total **compressed video packet bytes** from positions at
  the pooled rate of the published math chapters with earlier scene
  coverage (membership by project in [the census](population.jsonl)).
  Test on the published math chapters outside that set and separately
  on physics 1, physics 2 and chemistry. Report signed total error and
  chapter-mean absolute relative error per series, not per frame.
  Compare the observed maximum over any 30 adjacent display positions
  to the within-chapter average per 30. That is a local burst, not
  wall-clock I/O, network throughput or exact one-second demand.
- Match whole keyframe groups in order, maximizing reused positions
  without repeating a group. Compare to requiring the same position.
  Report both counts, and the chapter median. Test whether a change
  of duration is enough to explain their difference. Keep AAC separate.
- Validate the group diagnostic against decoded video on one repair
  per available series: lowest SHA-256 of `c11-master-check-v1/PROJECT`
  among pairs, before seeing matches. Test every reported match,
  and separately count same-position decoded matches not captured by
  the group rule. Do not treat a successful small validation as proof
  on all files.

## File volume and bursts

Selection and questions frozen at `5561b95d3`, before collection.
Of 157 candidate chapters, 155 have a platform-public ledger entry;
the calculus BC and real analysis candidates do not. The 155 have
distinct file hashes. All are H.264 1920×1080, nominal 30 Hz, stereo
AAC at 44,100 Hz. Their 2,940,915 video packets correspond to 27.23 h
on that grid. This counts compressed video samples in MP4, **not**
decoded frames on every file. Count once per final chapter, not again
for earlier cuts.

Across 5,531,285,345 file bytes, video accounts for 3,120,390,328
and AAC for 2,305,201,081 (41.68%). The rest includes container
overhead. The median chapter's busiest 30-position window carries
5.49× the average video bytes per 30; the largest ratio is 26.71×
in `linalg-u5c01-eigen`. Slide by one position after sorting by PTS.
Maximum departure from the nominal video grid after subtracting each
first timestamp: 13.41 ms.

Training: 51 published math chapters (44 calculus AB, seven linear
algebra), 874,033,758 video bytes / 1,085,500 positions = 805.19
bytes per position. Predict each remaining chapter from its **known**
length. Total error is (predicted − observed) / observed; chapter error
is the mean of absolute relative errors, one vote per chapter.

| Outside calibration | Chapters | Total error | Chapter error |
|---|---:|---:|---:|
| Calculus AB | 1 | +32.15% | 32.15% |
| Linear algebra | 14 | −30.13% | 28.67% |
| Physics 1 | 18 | +1.17% | 17.27% |
| Physics 2 | 26 | −38.34% | 31.01% |
| Chemistry | 45 | −44.56% | 40.36% |
| All outside | 104 | −33.49% | 32.37% |

The 15 other math chapters together miss by −27.11%. The six
escalations were all Physics 1: dropping them gives −3.29% total
and 19.65% chapter error on the remaining twelve. These are related
lessons with different pipelines; neither compression nor topic is
isolated as a cause. The math calibration and evaluation chapters
share series. No independent studio-wide prediction is implied.

## Measured revision scope

On 56 original → repair pairs, 886,439 of 1,088,949 revised positions
(81.40%) belong to matching compressed groups at the same index.
Allowing shifts raises that to 938,258 (86.16%). The chapter median
moves from 87.97% to 89.44%. The matched groups in the selected
alignment account for 83.42% of revised video bytes. Excluding the
six escalations gives 790,536 → 824,345 of 942,086 positions.

Two judged repairs contribute **47,153 automatic matches**: identical
video group lists and AAC payloads. In `calcab-u1c02-reading-limits`
even the files are byte-identical; in
`ap1-u3c03-energy-conservation-power` the files differ. Keep both in
the preselected sample, but for edits that actually change video groups
use the 54 remaining pairs: **839,286 → 891,105 of 1,041,796**
positions (80.56% → 85.54%).

Only **seven** pairs gain matches. Of the 51,819 extra positions,
450 are in a chapter of unchanged length (an escalation). Conversely
a 30-position trim in the heat lesson gains nothing. In all 49
equal-length pairs the ordered AAC payloads match; they differ in
all seven length-changing pairs. AAC configuration, sample rate and
channel count stay the same in all 56 pairs. That says
nothing about presentation or audible gaps. Failing to update audio
when reusing a video sequence is not tested by frame matching.

### Matching and verification

Take consecutive packets in demux order from one keyframe flag up to
the next. Require distinct presentation timestamps and a contiguous
display span per group. Compare whole groups under matching decoder
configuration: SHA-256 of the ordered pairs of relative display index
and packet SHA-256, plus packet and byte counts. Absolute timestamps
and spacing are intentionally not in the match. The [archive](masters.jsonl.gz)
stores local integer labels for equal hashes within each chapter pair,
with the full group-list digest before compacting. The ordered match
maximizes the number of positions, then the number staying at their
old indices. The aligned baseline independently counts **all** matches
at the old indices, not just the subset in that optimal path.

Keyframe flags are not proof that groups decode independently.
For [the five prespecified pairs](master-checks.json) we decoded all
202,637 positions across both versions in software, comparing SHA-256
of 8-bit YUV420p planes in display order. All 88,817 matches in the
selected paths had identical pictures. Conversely 264 aligned pictures
matched outside the fixed-position group rule. Decoder output is one
raw frame per position, with timestamps renumbered only on the raw pipe,
not for group construction. Compression differences, timestamps,
stateful decoding, cache admission and changed edit decisions can
all matter. No decoder seeking, splice safety, edit latency or savings
are established by this check.

**Targeted follow-up, not an independent sample.** Also decode every
remaining pair with either a length change or an alignment gain. On
[these seven](master-followup.json) the same procedure checked
123,498 matches across 296,057 decoded positions with zero mismatches.
It found 2,238 more unchanged pictures than the fixed-position group
test at the same indices. The other 44 pairs have packet evidence only.

The strongest example is `calcab-u6c01-accumulation`. The repair adds
only ten net frames (19,987 → 19,997), yet just **39** are in identical
groups at their old indices. Even comparing decoded YUV directly at
the same index recovers only **1,098**. Matching intact groups where
they moved instead finds **17,409** positions, all checked against the
decoded pictures. Use this alongside the [retiming controls](../edits.md)
when evaluating a reuse strategy. One constant offset is not enough:
the aligned runs include shifts of −108, −109, −110 and −74 frames.

### Replay

FFmpeg and FFprobe 9.1, Linux x86-64. The first command needs no
media. The rest use the reference set as data only. Compare the SHA-256
of the uncompressed JSONL to `ARCHIVE` in [masters.py](masters.py).
Only the optional decode checks read full raw frames, streaming them
without staging movies on disk.

```sh
tools/env python3 -I -B perf/c11/panel/masters.py
tools/env python3 -I -B perf/c11/panel/masters.py --collect "$REF" > "$NEW_JSONL"
tools/env python3 -I -B perf/c11/panel/masters.py --decode "$REF" | diff -u perf/c11/panel/master-checks.json -
tools/env python3 -I -B perf/c11/panel/masters.py --followup "$REF" | diff -u perf/c11/panel/master-followup.json -
```
