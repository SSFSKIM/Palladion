# How much of a finished video does an edit encode again?

**Making one hold longer costs one chunk, in all 32 videos.** The cuts
are found again right after it: 6,110 of 36,312 frames are encoded
again, and none of them is new. With fixed cuts it would be 33,912.

**An ordinary edit costs 1.23 times its new frames.** 17,139 of 35,913
frames are new and 21,163 are encoded. Most of the surplus is in edits
that touch many short moments. A few changed frames in every chunk
encode the whole video.

`palladion master` keeps a finished video in chunks and encodes only
the ones whose frames changed (C7, `cpp/media/include/palladion/media/chunks.h`).
A chunk is found again by its frames' keys, wherever it stands. This
runs that cut rule, the shipped code, over real edits, on a CPU. It
counts frames and measures no time.

## The edits

- **Same length:** the ordinary edit of each of the library's 26
  development timelines (math, illustration, 3D and mixed; the native cut
  where there is one). They were chosen as probes, not drawn from what
  authors change.
- **Other arguments:** the six [native revisions](native-panel.md). Four
  change the length. All are under ten seconds.
- **A longer hold:** in each of those 32 originals, the frame before the
  first beat past a tenth of the video shown 10 frames longer. Ten frames
  is what one of the owner's chapter repairs added. Nothing else changes,
  so no frame is new and nearly every frame moves. This one is made from
  the keys and beats, not by building a scene.

`encoded` counts the frames of every chunk the original does not have.
`changed` compares the same position. `novel` counts frames whose key is
nowhere in the original: the least any scheme could draw. The control,
`fixed`, cuts every eight seconds from the start.

## Results

Record: [`chunk-edits.json.gz`](chunk-edits.json.gz), built at
`dfa809949` on Linux x86-64, on C7's branch `c7/shards` (`b6a12cd70`)
before it landed. One shutter step. 32 videos, 19 source projects.

| Change | Cuts | Frames | New | Encoded | Of them drawn | Drawn, and in the original |
|---|---|---:|---:|---:|---:|---:|
| The edit | shipped | 35,913 | 17,139 | 21,163 | 15,554 | 3,145 |
| The edit | fixed | 35,913 | 17,139 | 22,430 | 16,487 | 4,072 |
| A longer hold | shipped | 36,312 | 0 | 6,110 | 4,231 | 4,231 |
| A longer hold | fixed | 36,312 | 0 | 33,912 | 22,247 | 22,247 |

"Drawn" leaves out a frame equal to the one before it in its chunk.

- **16 of 32 edits encode the whole video.** Eleven of those videos
  last eleven seconds or less and have one or two chunks. In the other
  five the edit changes nearly every moment (a ball's colour, a curve's
  width).
- **Small edits are where the cuts matter.** Six edits renew a quarter of
  their video or less: 1,241 new frames of 11,002, and 3,243 encoded.
  `mvt` is nearly exact (460 new, 461 encoded). `squeeze` is the bad case:
  its halo returns nine times, so 215 new frames encode 1,397 of 1,933.
- **Fixed cuts would encode less after four edits,** by 10 to 150
  frames: `gears`, `thin_film`, `flask` and `foundation_seams`. An edit
  that keeps the length gains nothing from cuts that are found again. A
  longer hold does, every time.

## What this says about the frame cache

With chunks kept, the frame cache can only save draws inside chunks that
are encoded anyway, and only of frames the original already had. That is
**at most 3,145 draws after the edit, for 23,498 frames written** while
making the originals. If one edit follows, writing a frame has to cost
less than 13% of drawing one to pay, with reading free. On the 4K cube,
[writing 241 frames](cube4k/README.md) added 3.886 s to files that took
3.762 s in all; the write has been made asynchronous since and is not
timed again. So the default stands on this panel: an encode reads the
cache and writes it only when asked. The cache could save the most in a
video of one chunk (`illustration`: 197 of 286 draws) and after a
scattered edit (`squeeze`: 1,172 of 1,880).

## Limits

- Frames, not seconds. Opening an encoder, reading and joining chunks,
  the sound and Python are not counted.
- The edits are ours. How often authors make each kind is unknown.
- One hold per video, near its start. Several changes at once, a removed
  beat and speech that shifts by fractions of a frame are not tried.
- Keys under one shutter step. At eight, a moving neighbour can change a
  still frame's key at a cut.

## Replay

```sh
tools/env python3 -B -m perf.c11.chunk_edits
# Again from the scenes, with release tools; writes a new file only:
tools/env cmake --build --preset release --target palladion palladiond pld-ir pld-chunk-ranges
tools/env python3 -B -m perf.c11.chunk_edits --build "$NEW_RECORD.gz"
```
