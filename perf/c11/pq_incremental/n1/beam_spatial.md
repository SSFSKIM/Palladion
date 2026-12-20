# Does an adjacent pixel help more than another shutter step?

**Keep ordinary zstd over the existing file.** The spatial predictor
beat the temporal-only transform on all five files, but its zstd
frames were **8.6–14.3% larger** than simply compressing the original.
For PATCH1, prediction cut the transformed bytes from 598,670 to
294,319. After zstd the same comparison was 196,416 to 165,014,
still above the original's 149,859. All round trips were exact.

This is a size decision for one fully covered 180 × 90 window, two
edits and zstd 1.6.0 level 3. The two fresh files describe the same
revised records as the corresponding patches, not independent scenes.
No timing or partial-coverage result follows. Source `a65fd71c9`;
receipt `199d5fc2a:docs/doperpowers/ledgers/2026-12-20-classroom-joint/sheet.counts`.

[Spatial](beam_spatial.cpp) is a private transport experiment, not a
change to the resident store or the sender. On the same-host C++20
trial, link with `-lzstd` and run `spatial FILE` **after** the outer
runner verifies the file. Use a separate invocation for each full or
BPR1 packet. No prior edit, original donor, crop map, view, reference
or filename hint participates in coding. No output files are written.

## Three different comparisons

1. `spatialInput`: original file size and a single zstd frame over
   the **unchanged** bytes. This is the low-complexity alternative.
2. `spatialWire mode=time`: a different reversible layout with a
   temporal predictor, but no borrowing of adjacent records. It shares
   the address runs, byte planes, field residuals and fan syntax with
   the spatial alternative. It is not the original wire.
3. `spatialWire mode=xy`: same layout, also allowing the immediately
   adjacent pixel in either preceding axis direction at the same pose.
   Compare with (2) to isolate prediction and with (1) to decide if the
   added mechanism is useful. Compare compressed sizes with compressed
   sizes: extra prediction may remove raw bytes that zstd already
   compresses well.

Each reports uncompressed and zstd level 3 bytes including headers.
A round trip must decompress to identical bytes; both transforms then
rebuild the complete original file through its canonical encoder,
including counts, omissions, labels, all half bits, ordered fan and
signed binary64 bits. A file with a different but decodable spelling
is not accepted as a match. Full-file encoder log lines emitted during
inversion are not additional sends. `PASS spatial` applies to just the
named input. Both fresh files are comparison workloads, not part of
the cost of delivering two edits.

## Why the predictors can be reversed without a donor

A BPS1 stream carries its own full/patch discriminator and seven lane
lengths. Addresses are runs of consecutive x-major keys with equal
exposure presence. A missing exposure cannot supply any predictor.
All other inputs come from earlier positions in the same stream:

- Time starts from a blank record at the first supplied pose, then
  uses the immediately preceding supplied step if contiguous.
- Y uses the previous address only at the same X and exactly Y−1.
  X uses the last entry on this row only if exactly X−1.
- A default predictor per site minimizes the number of exceptions.
  Exceptions may choose independently to avoid resending a boundary,
  then minimize the raw and owner XOR bytes. A match includes type,
  order and all five words of each edge. An exception can copy a
  different predictor without changing any fields.

The geometry lane holds counts and the existing 16-bit tokens. Literal
doubles, raw half residuals and exception words are byte-shuffled in
their respective lanes, never rounded. The two extra spatial choices
turn independent site decoding into ordered decoding. This trial
materializes pages, not a bounded-memory random-access codec. The
reported lane capacity is only the encoder's seven lane vectors,
not process high water or the allocation of zstd.

## Cross-checks for the fixed 180 × 90 crop

For a full file, 180 address runs occupy 721 bytes (the first gap is
three bytes, the other 179 are two, and each combined length/presence
costs two). For either mode the selected time, Y and X counts sum to
259,200. The number of predictor candidates is 259,200 for time and
773,280 for XY: 16 steps times 16,200 sites plus 180 × 89 vertical and
179 × 90 horizontal neighbours. These are prediction attempts, not
sites saved. For a patch the selected counts must instead sum to eight
times the number of submitted exposures. The file size equals 36
header bytes plus all seven lane sizes; exception bytes equal twice
the exception count.
