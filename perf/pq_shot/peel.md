# Stop merging at the first failed split

A separate exact-sample quality experiment. It cannot share a key with the
six-fragment approximation: the difference found in [the mask trial](finite.md)
is precisely what this method seeks to remove. No engine changes.

## Change representations just once

Keep the six masks and Q24 RGBA colours as long as the existing resolver can
represent the current sample partition. On the first overflow, take over **in**
the overflow branch instead of doing the nearest-colour or partial-coverage
merge. At this point every slot still represents one exact colour on its set.

* Opaque: every slot already lost all bits of M, the source mask. Seed the
  continuation with M and the source colour, and the six surviving
  (mask, colour) pairs. Applying M by filtering the six survivors cannot work:
  all those bits have already been cleared.
* Translucent, first failure on slot j: the occupied set at the **start** of
  the command, intersected with indices ≥j, is the pending set. Slots filled by
  earlier splits are not pending even when their index is larger. Leave all
  other slots alone. For a pending slot pass its miss through and send its hit
  through exactly one source-over. Charge all six slot inspections, the pending
  intersections, and the new blends including a conservative reblend on j.

The seeds are disjoint and exhaust the 64 samples. Process them immediately;
no larger per-pixel fragment array. For each nonempty seed, take a bit, apply
the suffix strictly after the failed command to that bit, and simultaneously
intersect the seed with each mask (or its complement) that agrees with the bit.
Every surviving bit saw the same operations from the same starting colour.
Accumulate that final value times the population, retire the bits and repeat;
at most 64 passes, exact sum then the ordinary rounding. No prefix replay.
This preserves colour at these sample points, **not continuous area**.

Labelled point tests stay separate. This probe carries the original four bits
per command but does not compute point alpha or picks. An implementation must
still update those once per command, not once per peeled class or only to first
failure. It also needs uniform participation at group staging barriers. The
real shader's staged chunks are not a random-access suffix: either load
suffix commands again directly and continue participating in group barriers,
or publish bounded tickets with sufficient state to finish off the main path.
An out-of-line full restart needs much less ticket state. A throughput comparison
must charge occupancy even on pixels that never overflow.

## Controls and meaning of the counts

[peel.cpp](peel.cpp) compares the original approximate branch, this continuation
and a restart that scans backward to the last set of opaque writes jointly
covering every lane, or the beginning. Restart peels from transparent over
just that suffix and must agree **before** rounding. A third control loops
over the 64 samples independently in paint order (one when all masks full).
It checks every interval against the resumed result, including non-overflows.
The point pattern and path arithmetic are shared, as in [the first study](README.md).
The scene inputs here use the original palette.

All counts are untimed, serial, CPU numerical work. Command reads count active
nonempty masks at each pixel, not wide-tile records or cache traffic. The prefix
includes the first failing command in both repair arms. `reverse` counts
the backward scan itself, `trimmed` the residual length before peeling, and
`spillLostPx` compares spill reads to reverse + restart reads ignoring their
other costs. `sumMaxReads32` adds the maximum extra spill reads over each group
of 32 contiguous horizontal pixels. This diagnoses dispersion, not hardware
cycles or a claim about real subgroup layout. The RGB diagnostic composites
the rounded Q24 result over the encoded background and rounds once to 8-bit.
Temporal error is the change in the signed error vector at fixed image
coordinates between adjacent frames, not a motion-compensated metric.

## Result

**Carry the exact mode to a real command-stream comparison only if the product
needs this quality.** On the 12-position moving parallax excerpt the six-slot
approximation changes 2,427 packed pixels out of 24,883,200, but a worst error
of 28 codes, including the temporal delta, isn't rounding noise. On W-math
there is no benefit. This is still the flat mask-only model: there is no
evidence yet of the frequency or visibility of this error on engine outputs.

Private `46dcbbe67`, GCC 11.4, same inputs as the first study, runner argument
`peel`. All 273,715,200 pixels matched in Q24, evaluated per constant interval.
On 16,642 spill pixels the continuation and opaque-bounded replay also matched
their unrounded sums. 807 cases entered through opaque failure; the rest
through translucent. Besides 234,436 extra active command reads, continuation
tested six slots per failure (99,852), considered 33,328 pending slots, redid
25,819 pending nonempty hits and processed 139,633 classes including those
needing no further reads. Restart read 976,403 commands including its reverse
scan and needed 140,546 classes. These are sums **after the same failed prefix**
(101,128 active commands). The no-repair control would have read 23,961
remaining active commands once and merged instead. Charge fresh geometry in
every case and output even on the unchanged positions: 1,094,860,800 RGBA8
bytes across the two inputs if materialized, not a file measurement.

Dispersion matters: of 777,600 horizontal groups of 32 in parallax, 11,075
include failures, none fully occupied by them. Even optimistic lockstep
execution on all 32 lanes at the group's longest read count would expose
5,845,536 lane slots for the 234,436 reads, before loop divergence. Don't
project a speedup from scalar counts. Compare a compacted restart first,
including real tile headers and the register cost of the in-line alternative.

An opaque overwrite after 64 one-bit opaque writes makes resumption read
3,776 records vs just two for reverse + replay. The mid-command witness
splits successfully into a newly occupied slot and then fails on another;
four original slots remain pending, not five. The post-failure arithmetic
also matched 1,000 seeded random 16-command stacks, all reaching overflow.

```
unique firstOpaque=1 pending=0 pendingHit=0 spillReads=3712 replayReads=4096 reverse=64
covered firstOpaque=1 pending=0 pendingHit=0 spillReads=3776 replayReads=1 reverse=1
middle firstOpaque=0 pending=4 pendingHit=4 spillReads=10 replayReads=60 reverse=6
randomFailedOver=1000
math frames=120 pixels=248832000 activeCmd=3281078 crossings=54249806 overflowPx=0 opaque=0 prefix=0 suffix=0 slotTests=0 pending=0 pendingHit=0
spillClasses=0 spillReads=0 spillOver=0 maxSpillReads=0 spillLostPx=0 reverse=0 trimmed=0 replayClasses=0 replayReads=0 replayOver=0
patched32=0 all32=0 sumMaxReads32=0 rgbChanged=0 worst=0 temporalChanged=0 worstTemporal=0
parallax frames=12 pixels=24883200 activeCmd=184184872 crossings=444123846 overflowPx=16642 opaque=807 prefix=101128 suffix=23961 slotTests=99852 pending=33328 pendingHit=25819
spillClasses=139633 spillReads=234436 spillOver=171106 maxSpillReads=465 spillLostPx=1561 reverse=97726 trimmed=97726 replayClasses=140546 replayReads=878677 replayOver=443290
patched32=11075 all32=0 sumMaxReads32=182673 rgbChanged=2427 worst=28 temporalChanged=3502 worstTemporal=28
peakKiB=92172
```
