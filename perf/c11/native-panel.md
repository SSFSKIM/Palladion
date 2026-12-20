# Native revisions: what actually changes on screen?

This is a separate **development** panel, not a remeasurement of
the [historical translations](library/README.md), six independent
productions or a claim about rendering speed. All six come from the
same in-tree example collection. They share techniques and assets.
The question is how to measure the work after an edit when even the
number of pictures can change.

**Four of six edits changed duration.** Cropping both versions to a
common length would drop 103 original positions and 24 edited ones.
Of the 1,419 positions actually requested by the edits, 1,362 have a
key not found in their own original. Only 1,276 have an overlay not
found there. Reordering a chart accounts for 85 of that 86-position
gap. These counts describe the chosen edits, not a production mix.

## Inputs and reproduction

[Recording](native-v1.json.gz), Linux x86-64 release, measurement pin
`59806bc03` on the native examples at `35b4648a5` (#568). Scripts stay in
`examples/`. The [driver](native_panel.py) stages each original and its
declared inputs in a private directory, then passes revision arguments
only to the staged `build()` call. It keeps a source identity for each
version. No change to the SDK, example sources or historical shot IDs.

```sh
# Replay the frozen inputs and differences without building.
tools/env python3 -B -m perf.c11.native_panel

# Re-record at the measurement pin, in a release checkout with
# pld-ir, palladion, palladiond and pld-picture-pairs built.
tools/env python3 -B -m perf.c11.native_panel --build "$NEW_GZIP_PATH"
```

The recording retains package hashes, the solve (root, intervals as
[start, end, label] in frames and cues in Flicks), ordered one-step CPU
frame keys and per-position picture digests. Equal interval indices
across builds need not designate the same event; compare the authored
actions. A label is not a unique identifier. All sequences are silent
at 30 Hz. These are fixed authored schedules, not speech alignment.

[Picture probe](picture_pairs.cpp): evaluate each position of each
version, join the key back to `pld-ir keys`, and hash the **entire
1920×1080 transparent Tier 0 CPU overlay** (BLAKE3 over the in-memory
RGBA float bytes). Refuse a 3D draw or card. One content key yielding
two overlay digests invalidates a comparison. This is an exact-byte
diagnostic within the recorded build, not a perceptual judgment or
proof of correct animation. It excludes the background, IDs, device
resolve, compression and audio. Never substitute it for device render
keys, an encoder reference or approval of the motion.

## How to read a revision

- Compare positions only over the common length, in order. Report
  unmatched tails separately, even when a new tail displays old content.
  This is not an assertion that an insertion happened at the end.
- Separately ask how many positions in the **entire edit** use content
  absent anywhere in the original, then count distinct such values.
  This separates repeated draws from distinct work under perfect
  retention. No actual cache hit or storage policy follows.
- The reveal comparison varies only the metric on the revised
  `like_terms` scene. It is neither a seventh original nor part of the
  main edit totals. There is no authored revision parameter for
  `one_stroke`, so it is outside this set.

## Observations at the recorded pin

Positions are zero-based; ranges exclude the end. "Changed" means
different at the same index in the overlap. "New" means absent at
**every** index of that shot's original. Counts in the last column
are distinct *within* each edit, summed without deduplicating across
shots. A repeated picture may occupy many positions.

| Example | Original → edit | Changed keys / overlays | New positions, keys / overlays | New distinct keys / overlays |
|---|---:|---:|---:|---:|
| live_tangent | 207 → 177 | 177 / 177 | 177 / 177 | 139 / 139 |
| line_pencil | 240 → 180 | 180 / 180 | 180 / 180 | 91 / 91 |
| like_terms | 269 → 256 | 256 / 255 | 256 / 255 | 190 / 188 |
| ranked_dice | 274 → 298 | 233 / 233 | 257 / 172 | 182 / 172 |
| matrix_slot | 220 → 220 | 204 / 204 | 204 / 204 | 161 / 161 |
| birthday | 288 → 288 | 288 / 288 | 288 / 288 | 133 / 133 |
| Six pairs | 1,498 → 1,419 | 1,338 / 1,337 | 1,362 / 1,276 | 896 / 884 |

- **Live tangent.** Duration 4 → 3 s, coefficient .75 → .55, camera
  follow .09 → .14. The saved comparison takes its value at 60 rather
  than 120, before the revised sweep ends at 90. **Line pencil** moves
  the common point (4, 6) → (3, 5) and shortens both moves from 2.5 to
  1.5 s. Both edits change even the starting overlay. The SDK has
  independent [tangent](../../python/palladion/timeline/tests/test_live_tangent.py)
  and [incidence](../../python/palladion/chart/tests/test_line_pencil.py)
  checks; the digest comparison is not a substitute.
- **Like terms.** Change x/y to A/B and shorten the sort from 1.65 to
  1.2 s. The first overlay is unchanged even though its key differs.
  The sort ends at 103 instead of 116. In the *separate* metric control,
  `arc_length` → `proportion` on that revised sequence leaves the solve
  unchanged and changes both keys and overlays **only at [1, 33)**.
  A calibration set with only the main revisions would miss this case
  with a long reusable suffix.
- **Matrix slot.** Change the three values 108, 5, 4 → 14, 72, 9 and
  the shift .52 → .33. Although the solve has 51 intervals vs 47,
  the three transform starts remain 15, 98 and 172. The first
  changed overlay is at 16. **Birthday** changes the four group sizes
  from 10, 22, 23, 40 to 5, 20, 25, 50. Both versions have 133 distinct
  overlays and 145 runs, but share no overlay.

### Ranked dice: same image at a different position, different key

Change the roll sequence 2, 3, 4 → 2, 4, 3. The first transition
lengthens, and the overlays differ from position 41. No
same-index key change hides equal pixels. But the edited ranges
**[127, 172)** and **[258, 298)** revisit ten old overlays under keys
absent from the original, including all 24 new tail positions.

Two examples from the holds, confirmed with `pld-ir keys --steps 1`
and `pld-ir snapshot` on the matching packages. Digests abbreviated:

| Original → edit position | CPU RGBA digest | Frame key original → edit | Overlay section original → edit |
|---|---|---|---|
| 238 → 131 | 693d9a66 | 4437da4a → 9dca5d68 | 779c8515 → c2ece6e2 |
| 107 → 262 | 36916187 | dd0626b1 → fe6c3d0b | 88c41da1 → b20e767a |

The view and Tier 1 hashes agree. Ignoring only the non-semantic
entity index, the 25 draws in each pair have the same contents
**as a multiset**, not in paint order. The first pair permutes draws
12–23 and the second 16–23 inclusive. The frame key correctly sees
different ordered inputs. Identical CPU overlays on these holds do
not license sorting the draws: bars and labels can cross in motion.
