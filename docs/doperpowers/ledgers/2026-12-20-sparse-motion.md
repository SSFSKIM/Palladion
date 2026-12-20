# Test the motion boundary before optimizing the receiver

[Contact controls](2026-12-20-contact.counts) and [full repair
controls](2026-12-20-motion-repair.counts), Linux private
`pq-motion-test` at `7afdd8e6a`, five tests passed. Generated
256×144 art, ordinal-interleaved layers, eight poses. Compare
the ordinary unsplit CPU Hybrid64 path for every packed component,
opening owner and current label, linear word, split and display
code. These counts do not include package evaluation.

**A moving edge can change a stationary edge even without emitting
a command.** The number of draws touching each 4×4 area determines
its representation. Count pre-cull participation. When one static
edge meets a mover, read the alternate static mask, not the
ordinary area value. At `d03b33e44` the negative first failed at
(100,40), step 1. Promotion alone fixed that discrepancy. Tracking
the changed class as one bit per step in the row sweep also removed
the second full contact scan. The silent visit had 72 contacts
with no mobile span headers and 288 changed packed pixel-steps.
A pan and a broad fill refused reuse; count abandoned discovery
and charge the full cold start on return.

## Rebuild or retain the alternate?

Sequential visits 0,1,13,0,leave (not the later label-only edit).
Same 81,872 raster sites and 383,612 B payload in both arms.

| Strategy | Retained B at leave | Segments | Emitted source words | Largest named build/replay B |
|---|---:|---:|---:|---:|
| Keep static rows and alternatives | 377,950 | 3,732 | 104,144 | 490,710 |
| Regenerate selected ranks on demand | 157,934 | 4,780 | 96,306 | 412,338 |

Named estimate per visit is retained + exposure + max(workspace,
consumer scratch). Add the 294,912 B canvas separately. Excludes
allocator growth, oracle and caller. Fresh built 98,892 segments
and 1,128,002 words. Do not add the reported bucket and alternate
sizes to retained bytes; both are already included. Retaining rows
saves work on repeated selection. Rank union is attractive for
space, not a proven speed winner.

## Local restoration is conditional

Save the original underlay on first overwrite. A moving cell already
present at cold start has no known predecessor and owes one ordinary
restore. The wrong save at `d56884c4d` was detected at (48,24).
On the hot visits 1,13,0,leave,label, 207 local restores reduced
sites 35,760 → 32,448 and updates 79,484 → 52,160 B. Input reads
599,830 → 525,744 B exclude the local 16-byte records reused in the
fold. The receiver paid 15,230 B map I/O, 82,560 B pool growth and
105,984 B save and restore copies, up to 53,824 B additional space.
On the covered/silent/covered sequence there were 54 saves but no
local restores, so this would be a loss.

Review found that a byte-only comparison also missed much of the
work avoided by not folding old-only static cells. The corrected
counter checks actual delivered pictures and the saved run count.
On those same hot visits: 630,016 → 259,072 B of logical held
reads, 101,360 → 94,416 paint applications, 65,744 → 42,560 packed
comparisons, 16,303 → 12,991 run closures and 9,392 → 6,080 final
pixel conversions. Local state is not necessarily memory traffic;
do not add these numbers into one speed proxy. Keep ordinary restore
as the baseline for the authored illustration.
