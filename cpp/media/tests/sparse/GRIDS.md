# Choosing a slice grid for grouped lossless revisions

Keep **225** as the first challenger to the 100 control and include 450
where readback is expensive. Don't pick a production preset by work
counts. Going from 225 to 450 saves 16% of input cells, but only 1.9%
of segments and no strip rows. Estimated codec calls rise by 42%. The
earlier concern about a large allocation penalty per added context
was for one context per slice. The delivery study (`docs/doperpowers/ledgers/2026-12-17-ffv1-grid.md`)
on the separate delivery branch at `bdf3934f4` groups independent
histories into 16-, 4- and 1-slice packets.

## Whole shots: producer observed, codec calls modeled

At `d4f36b03e` run the [BANDS.md](BANDS.md) CPU commands, replacing
`bands.py` with `grids.py`. Same frozen three pairs, same charged
positions including holds, same limits. Every one of the 2,909 old
and new ordered keys matched, as did the six package SHA-256s.
All 5,379 widened packed programs (1,793 × 3) matched independent full
expansion compacted to the requested cells. Each part's slot-major
permutation inverted to the corresponding absolute screen coordinates.
Only changed geometry and the full oracle are shared between arms;
the costs below price each arm alone. The number of slots selected
and each part's true length determine the packet forecast. No estimate
of time, throughput, or file size from those counts.

| Across 299 affected parts | 10×10 | 15×15 | 30×15 |
|---|---:|---:|---:|
| Wide cells | 2,684,826 | 2,008,224 | 1,680,030 |
| Draws prepared | 149,298 | 123,447 | 115,259 |
| Gathered snapshot bytes | 22,470,056 | 19,333,820 | 18,181,144 |
| Flattened segments | 26,533,840 | 23,686,873 | 23,244,373 |
| Strip rows | 235,089 | 210,042 | 210,042 |
| Draw-row sweeps | 3,596,204 | 3,136,371 | 3,035,668 |
| Commands emitted before cell selection | 8,280,911 | 7,143,516 | 6,924,529 |
| Slice-positions | 33,146 | 55,784 | 93,335 |
| Modeled grouped calls | 5,864 | 7,349 | 10,424 |
| Actual-mask peak calls per position (model) | 6 | 7 | 10 |

Total grouped calls by input: physics 2,934 / 2,826 / 4,386;
illustration 312 / 402 / 474; recap 2,618 / 4,121 / 5,564. The
18-position physics stress excerpt predicts 42 / 60 / 90, **opposite**
the direction for 100 → 225 on its own complete pair. The peak width
doesn't predict peak calls either: 27 slots take six calls; 28 take four.

## Real file handoff

At `06aa1fef5` use [SCREEN.md](SCREEN.md)'s direct producer with
`PQ_BANK=1` added. The release build, trace-vulkan packed comparisons
and both validated Mesa 25.3.6 software Vulkan gtests passed. The old
binary with that environment produced only 25,272 cells, no 450 arm.
The original full pass runs once per layout; for the finer seeds, the
control decodes and re-encodes that 100-grid original. This extra seed
work is for the comparison, not a proposed cold path. The delivery
bank is pinned verbatim from `881f08cdc`, sized for the **whole-shot**
peaks. Each revision arm starts fresh on the same package, takes the
same 18 descriptions and receives no seed pixels or raw atlas file.

| Physics 612–629, six-position parts | 100 | 225 | 450 |
|---|---:|---:|---:|
| Histories per part | 17/18/17 | 32/30/32 | 52/46/52 |
| Replaced slice-positions | 312 | 564 | 900 |
| Actual encoder packets | 42 | 60 | 90 |
| Resident contexts / slots | 7/31 | 8/47 | 10/79 |
| Overlapping stationary draws | 771 | 671 | 476 |
| Probes | 10,196 | 13,774 | 18,776 |
| Flattened segments | 310,273 | 306,921 | 301,781 |
| Input cells | 25,272 | 20,304 | 16,200 |
| NV12 readback bytes | 9,704,448 | 7,796,736 | 6,220,800 |
| RGBA readback bytes | 25,878,528 | 20,791,296 | 16,588,800 |
| YUV seed bytes | 2,224,068 | 2,361,975 | 2,507,252 |
| YUV copied / replaced payload | 1,744,101 / 467,558 | 1,919,112 / 427,892 | 2,118,801 / 374,834 |
| YUV final bytes | 2,212,481 | 2,347,827 | 2,494,458 |
| BGRA seed bytes | 2,601,535 | 2,702,032 | 2,908,121 |
| BGRA copied / replaced payload | 1,972,334 / 598,523 | 2,124,329 / 546,811 | 2,383,461 / 494,785 |
| BGRA final bytes | 2,571,671 | 2,671,955 | 2,879,061 |

All six outputs matched dense, independently rendered raw SHA-256s
both continuously and with a decoder reset at every key, including
alpha. Tags, clocks, cuts and the seed's whole-file identity checked.
After the raw checks a whole-picture re-encode of each decoded result
matched every compressed packet, not the container bytes. Verification
is additional work. This measures neither native GPU time nor end-to-end
speed. No long-file correctness claim.

[Cold repeat census](repeats.jsonl): run
`a2dc04e7e:cpp/media/tests/delivery/repeats.py` on each verified
`100/worker-{seed,edit}.mkv` with layout argument nv12 or rgba. Every
grid here projects the same decoded bytes. Same-ordinal reuse from one
part earlier saves at most 72/1,800, 246/4,050, 540/8,100 slice-positions
on this original including the initial dense part; 72, 240, 534 on the
edit. Same-part spatial sharing is mostly solid colours. Neither number
says how much can be proved **before** rendering. Test a rolling
witness on full sequences before engineering around this excerpt.
