# How much of a finished video does an edit encode again?

**Making one hold ten frames longer costs one chunk in 30 of 32 videos,
and two in the others:** 6,345 of 36,312 frames, none of them new. Cuts
every eight seconds would encode 33,912.

**An ordinary edit encodes 1.21 times its new frames.** 17,139 of 35,913
frames are new and 20,756 are encoded. One edit makes 1,317 of the
3,617 extra frames: a halo that returns nine times, a few frames each.

`palladion master` keeps a finished video in chunks (C7,
`cpp/media/include/palladion/media/chunks.h`). A chunk is an ordered
run of frame keys under one preset, encoder setting and render epoch.
A frame's key is its description's digest (#735). Where frames are
equally good to cut at, the lowest key decides, which is chance. With
the keys used before, the same rule encoded 21,163 frames after the
edits and 6,110 after the holds: read these totals to within 5%.
One the store already has is taken wherever it stands, and the rest are
encoded. An edit can also move a cut, and then a chunk is encoded again
although all its frames are old: `linearity_native` has one of 180
frames. This
study runs that cut rule, the shipped code, on a CPU. It counts frames
and measures no time.

## The changes

- **Same length:** the ordinary edit of each of the 26 development
  timelines the library had at `ee693b418` (math, illustration, 3D and
  mixed). The record has nine of them, the [native
  cuts](library/native-cuts.md), under the names that end in `_native`.
  They were chosen as probes, not drawn from what
  authors change.
- **Other arguments:** the six [native revisions](native-panel.md). Four
  change the length. All are under ten seconds.
- **A longer hold:** in each of those 32 originals, the frame before the
  first beat past a tenth of the video, shown ten frames longer. Ten
  frames is what one of the owner's chapter repairs added. No frame is
  new, and all after it move. It is made from keys and beats, not by
  building a scene. In 25 videos the hold falls in the first quarter; in
  `classroom` it falls at nine tenths.

A frame is *new* when its key is nowhere in the original. The control,
*fixed*, cuts every eight seconds from the start.

## Results

[Record](chunk-edits.json.gz), Linux x86-64, 2026-12-22, at `ee693b418`:
the tree of the forty-fifth landing before it landed. One shutter step. 19 source projects.

| Change | Cuts | Frames | New | Encoded | Of them drawn | Drawn, and in the original |
|---|---|---:|---:|---:|---:|---:|
| The edit | shipped | 35,913 | 17,139 | 20,756 | 15,402 | 2,994 |
| The edit | fixed | 35,913 | 17,139 | 22,430 | 16,487 | 4,072 |
| A longer hold | shipped | 36,312 | 0 | 6,345 | 4,320 | 4,320 |
| A longer hold | fixed | 36,312 | 0 | 33,912 | 22,247 | 22,247 |

*Drawn* leaves out a frame equal to the one before it in its chunk, as
today's renderer does.

- **15 of 32 edits encode the whole video.** Ten of those videos last
  eleven seconds or less and have one or two chunks. In the other five
  the edit changes nearly every moment (a ball's colour, a curve's
  width).
- **Small edits are where the cuts matter.** Six edits renew a quarter of
  their video or less: 1,241 new frames of 11,002, and 3,144 encoded.
  `mvt_native` is nearly exact (460 new, 461 encoded). `squeeze` is the
  bad case: 215 new frames encode 1,532 of 1,933.
- **Fixed cuts sometimes win.** After an edit that keeps the length they
  encode 29 to 150 frames less in `linearity_native`, `four_shapes` and
  `foundation_seams`. After a longer hold the shipped cuts encode less
  in 29 videos and the same in two. In `classroom`, one chunk of ten
  seconds changed near its end, fixed cuts encode 70 frames, not 310.

## What a frame cache could add

With chunks kept, the frame cache can only save draws inside chunks that
are encoded anyway, and only of frames the original already had: at most
2,994 draws after these edits. To have them, an encode of the originals
that writes the cache stores 22,969 frames, each distinct key once.

As a model, not a measurement: if every draw costs the same, reads are
free and one edit follows, a write has to cost less than 13% of a draw
to pay. That is consistent with today's default, where an encode reads
the cache and writes it only when asked. It doesn't settle it: the
write became asynchronous after the [last timing](cube4k/README.md) and
hasn't been timed since. The cache could save the most in a video of two
chunks (`vertex_form`: 223 of 319 draws) and after a scattered edit
(`squeeze`: 1,310 of 1,525).

## Limits

- Frames, not seconds. Opening an encoder, reading and joining chunks,
  the sound and Python are not counted.
- How often authors make each kind of change is unknown.
- One hold per video. Several changes at once, a removed beat and speech
  that shifts by fractions of a frame are not tried.
- One shutter step. At eight, a moving neighbour can change a still
  frame's key at a cut.

## Replay

```sh
tools/env python3 -B -m perf.c11.chunk_edits
# Check every recorded plan against the shipped rule, from the record alone:
tools/env cmake --build --preset release --target pld-chunk-ranges
tools/env python3 -B -m pytest -q perf/c11/test_chunk_edits.py
# Again from the scenes the library has now, which is more than these; writes a new file only:
tools/env cmake --build --preset release --target palladion palladiond pld-ir pld-scene pld-chunk-ranges
tools/env python3 -B -m perf.c11.chunk_edits --build "$NEW_RECORD.gz"
```
