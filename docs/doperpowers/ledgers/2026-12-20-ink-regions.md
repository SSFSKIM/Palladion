# A persistent ink change in a moving illustration

**Question:** if every picture misses, can an editor keep most of a
lossless intermediate without reading back the old pictures to find
what changed? This is about two immutable revisions in private scratch,
not a new cache, video codec, or production sink.

## Trial boundary

Source `5fd1e8cfadc2baabd121126d1d5abb594886f980`, direct child of
`b7cc909b2`. Under the advisor's Linux guest guard (one pinned CPU,
nice 18, 1 GiB ceiling, 600 s, short absolute private `TMPDIR`):

```sh
tools/env ninja -C build/release -j1 pq-ink-regions palladiond
tools/env python3 -Bu cpp/media/tests/delivery/ink_regions.py
```

Use the real illustration's four consecutive flight frames [198,202),
60 Hz, eight authored instants per picture. Replace the wing disc and
band orange (#FF692D) with turquoise (#00CED1) on a staged copy. No
painted rectangle on decoded pixels or old trajectory inventory.
Require four distinct CPU frame keys in each window with no intersection.
The SDK's build-only daemon has a private socket and cache root; the
trial verifies both packages with `pld-ir`. After sealing the candidate
it rebuilds each package on the same staged script path, requiring
matching package hash, file SHA-256 and ordered frame keys.

## What constitutes a reusable region

Each 1920×1080 picture has 15 × 9 regions of 128×120 pixels. Each
contains exactly 2 × 30 entire Hybrid64 strip headers. This matters:
the original command order, coverage-base offsets, sample pattern and
4×4 complex classification still apply. A cropped scene rendered from
scratch would need a different proof at its new edges.

Cold discovery scans the eight poses' actual command headers and paint
references. Mark a region whenever a command using one of the four
target fills reaches it, even when hidden. The edit selector is known
on the cold path. This is not evidence that an arbitrary edit arriving
later can discover support at this cost. The old index retains a
commitment to the full evaluated snapshot and the union of marked
regions per destination. No cross-time matching.

At repair the new snapshot must differ by exactly the ink substitution
in this restricted fixture. First expand its own display lists and
resources. Then normalize only the matching opaque, non-stroked fills
in the private snapshot buffer, exactly four per step. Compare the
complete normalized buffer hash with the cold commitment. It includes
geometry and resource hashes, opacity, order, view and background.
Changed alpha, a moved draw or an unrelated edit is not admitted.
The display lists already own the **edited** colour. Every pose still
builds full strips. Resolve only the selected headers as a 128-wide
stack; keep all eight binary16 components for the ordered shutter run
test. Decode the actual signed background to the uploaded half precision.
Output is colour only; no pick or ID reuse.

## Accounting

* Both whole pictures and regions use independent Zstandard level 1
  records with checksums and content size. These are matched controls,
  not the daemon's level-3 cache wire. Each region submits 61,440 B
  versus 8,294,400 B per whole picture. Report the call count too:
  cold has 540 records against four.
* Count both versions' backing, not just the patch file. The 5,168 B
  region index per version includes positions, frame keys, snapshot
  commitments, support and offset/size pairs. Each whole index is
  200 B. Keep the old payload, **including** superseded records.
  A new index can reference either backing. No compaction is free.
* The repair process reads one old directory and no old colour payload.
  That does not mean no reads. Charge the full snapshot normalization
  hash, discovery, expanded geometry, rebuilt strip program and selected
  header copies. Discovery fields charge the inspected RGB or RGBA
  tuple, two header words per header and one command word plus a paint
  membership byte per scanned command. These are logical operand prices,
  not hardware traffic. Program sizes are not memory bandwidth.
* Cold packing gathers all pixels into tile order. Repair natively
  produces that order. Full playback still reads all selected compressed
  records, decompresses 33,177,600 B per version and scatters the same
  number of bytes to row-major pictures. Reads use exact `pread`
  extents, not claims about disk blocks or filesystem readahead. Count
  the separate verifier's sealing passes and stale-control reads too.
* Each version's independent dense rendering supplies the whole-picture
  control. Check directory shape, frame order, exact extents, compressed
  record count and size, and rejoined RGBA against that fresh rendering.
  Require a valid obsolete record at its real tile location to fail the
  pixel comparison. Both test arms share Tier 0 and the colour fold.
* Any later ordinary full-window RGBA video encode still needs four
  submissions and 33,177,600 logical bytes. No timing, device, stock
  encoder speedup or production artifact follows from this comparison.
