# One SDK clock for both layers

[Clock handoff](beam_time.h) carries two frames of Screen data for
the physical panel [918,934) × [344,434), not a rescaled viewport.
At each of 128 SDK steps the sender borrows 1,440 records in x-major
order, index `90*(x−918)+(y−344)`. Layer pairing is by **exact
absolute Flick**. An ordinal alone is insufficient: the old midpoint
view and left-edge Screen can have the same ordinal at different times.

The encoder stores the actual signed 64-bit `step_times` and guards
the frame and step order. The reader checks strict monotonicity and
rejects absent ticks, even if they lie between two valid samples or
belong to the next exposure. It does not invent a clock. The outer
runner still has to bind the SDK package, verify the step times and
check the previous eight-step sample against an independent full frame.

For a frame of length L, the SDK offset at fine step k is
`floor(k*L/128)`. Thus the previous eight left edges land at k=16j
even when L is not divisible by 128. Here L=11,760,000 Flicks, so
the step is exactly 91,875 Flicks. Midpoints for S=8,16,32,64 are
at k=(2j+1)·64/S. There is **no** 128-midpoint signal on this grid.
The 128 left edges include both the even and odd samples of the
fine grid; 64 midpoints are the odd subset. A comparison is a
sensitivity measure, not proof of continuous integration.

## Reading the bill

The BCK1 header costs 20 bytes and each of 256 poses has a 12-byte
frame/ordinal/tick/count stamp. Gaps are unchanged records within an
exposure; at the first pose predictors start blank. Packed words, owner
and transmission can change independently. A boundary replacement
keeps all ordered signed binary64 words. The writer decodes each
slab back into the retained predictor and compares all input bits.
This verifies transport of 368,640 records, distinct from the 23,040
records at the eight matched SDK times.

`timeEncode` counts changed sites per pose including first-pose
initialization; field counters overlap. Predictor capacity is sampled
after each slab. Packet growth can briefly hold both old and new
allocations. The reader intentionally materializes every record for
repeatable exact access by multiple estimators; `timeDecode decoded_B`
includes the reader object and vector capacities, not packet bytes,
allocator overhead or rendering workspaces.
