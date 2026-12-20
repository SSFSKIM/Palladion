# When the patch covers the whole preview

[Substitute](beam_substitute.cpp) tests transport on **already verified**
BPR1 files for the 180 × 90 preview at (896,344), first frame 200.
The sealing runner binds the grid, settings and revision. A BPR1 file
by itself has no frame number and cannot supply that binding.

For each file, `substitute PATCH NEW_OUTPUT` creates a new file. The
selected wire is identified by its existing magic; there is no new
wrapper or dictionary. The trial writes raw bytes. zstd level 3 is
a separate size and round-trip comparison, not required for playback.

- Fewer than 16,200 site blocks for either exposure: preserve the original
  BPR1 bytes. No omitted history is recoverable without a donor. This
  path does not validate the body a second time.
- Complete counts: require **both** blocks at every expected address,
  strict x-major order, exact grid and exact end of stream. Decode the
  two blocks into the same site and run the existing cold encoder over
  all sixteen poses. A count-matched different window is an error.
- On inversion, split each complete site into two independently
  predicted blocks. Reconstruct and compare **all** original bytes,
  including the two counts, gaps, presence and geometry, before writing.
  The earlier edit and the full reference play no part in either pass.
  After sealing, check the emitted full bytes independently against
  the corresponding fresh file. Exact inversion alone does not prove
  the patch contained the right scene.

## What the comparison measures

The window receipt at
`fba7efefe:docs/doperpowers/ledgers/2026-12-20-classroom-joint/window.counts`
reports both exposures present everywhere on both links. Subtracting
the canonical *fresh* size from the patch predicts the following net
byte reductions if full substitution reconstructs the fresh bytes:

| Lane | 35 → 105 | 105 → 70 |
|---|---:|---:|
| Packed stock | 226,573 | 235,082 |
| Type tags | 59,376 | 61,256 |
| Owner | 6,245 | 5,233 |
| Geometry | 0 | 0 |
| Headers, addresses and modes | −16,211 | −16,211 |
| Total | 275,983 | 285,360 |

These differences combine cross-exposure prediction with different
mask, owner and repeated-tag representations. Geometry is equal in
size **here**; cold predictors can share exact fans across exposures,
so this is not a format invariant. Do not assume the smaller raw file
also produces the smaller zstd frame.

The transcode keeps one decoded site, its edge allocations and codec
state in addition to the input and growing output buffers. The inverse
compares a site at a time without a second whole reconstructed patch.
The zstd trials also allocate a compressed buffer, codec contexts and
a separate decompression audit buffer. They are not part of the
transcode scratch. None of this saves the cost of producing BPR1 in
this experiment. A sender that already knows both complete domains
can instead encode cold bodies directly as it joins the exposures.
