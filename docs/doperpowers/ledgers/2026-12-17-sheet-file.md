# The review sheet as a checked file

Private, CPU-only, synthetic. No change to jobs, picks, defaults, the renderer,
or the colour calculation. The starting point is **already reduced RGB**, in
the cells' callback order. No assumption that an asynchronous renderer can
discard the backing frame while a live consumer still needs it. An upstream
packed cell can be borrowed a row at a time here, or the CPU box filter
could target that row directly. An upstream full cell is still a separate
388,800 B for 480×270 if materialized.

## Contract and controls

* [Sheet job](../../../cpp/daemon/jobs/src/jobs.cpp#L641) blob `f42a5bbfc`:
  admitted dimensions only, four-pixel borders/gutters, holes filled with
  48, three channels. [Runner](../../../python/palladion/runner/__init__.py#L458)
  uses 12 cells, 4 columns, width 480; at 16:9 that is **1940×826**. No new
  frame selection. Reverse is a stress on moving content identities,
  not a proposed new frame order.
* [Stock writer](../../../cpp/daemon/jobs/src/png.cpp) blob `4517c1394`:
  one IDAT. Let P = 3WH, R = P + H (zero filters), Z = 6 + R +
  5 ceil(R/65535), F = Z + 57. Live vector **payload floor** at IEND
  P + R + Z + F, not capacity, RSS, or a measurement of the allocator.
  This excludes reallocation peaks. Even ignoring separate Adler/CRC
  passes it copies P into raw, R into z, Z into out, then submits F.
* [Driver](../../../cpp/media/tests/delivery/sheet.cpp) includes that exact
  source in one isolated TU. Compare the complete closed PNG to fresh
  stock, and separately walk all chunks and lengths, CRCs, final bits,
  complements, Adler, every filter, border and synthetic pixel. The latter
  is an independent stored-block decoder with a single-row expectation.
  At the cap use only that bounded audit, not a stock materialization
  whose growing vectors could exceed the lane. Charge F bytes per closed
  audit and another F plus the fresh encoder for differential tests; these
  are experiment checks after private publication, not an extra read the
  job does today.

## A transposition without a whole sheet

[Implementation](../../../cpp/media/tests/delivery/sheet.inc). Raw byte p
has fixed file offset 48 + p + 5 floor(p/65535). Assign each stored header
to the span containing its first raw byte. At a boundary the header can
precede a filter or split a pixel. Only the last nonempty block is final.
The length is known up front. A scanline sees successive spans in order,
so carry its raw Adler and its on-wire CRC (headers included), then combine
lines in order with **different lengths**. Prefix the CRC with IDAT and
the two zlib bytes, suffix with the Adler. No patch, output reread or
second image. The experiment uses system zlib for checksums/composition,
not compression. This is not a proposal to add a production dependency.

Each occupied cell band has ch live line states. Gather up to K prior cells
per bundle, using the last cell's rows directly. K is capped by both the
chosen byte budget and columns−1. At K=0, jump between row offsets with
pwrite. At K=columns−1, contiguous writes coalesce into 64 KiB chunks;
the last column still doesn't need a staged cell. The count called stage
is **one way**; add the same bytes to read it back. Scratch counts the
output buffer, row, line states, staged cells, new SHA book and one hash
state; excludes containers, allocator, stack scalars, plans, previous book,
input and oracle. The previous book has 32 B/donor plus trusted identity
and geometry metadata.

## Results

Private source `f1dcb1e9a`, [serial probe](../../../cpp/media/tests/delivery/probe.sh)
`--sheet` on the assigned Linux CPU lane. [Output](2026-12-17-sheet-file.txt):
29 full differential cases including R = 65,534 / 65,535 / 65,536 and
3 × 65,535, ragged rows, 1,024 cells, side limit, colour identities
moved across block cuts. All passed both audits. Additional 503-byte
write cap: 9,908 successful writes, exact stock. The single-cell
16,384×4,096 case (pixel cap) passed the independent full decode, F =
201,346,116, 3,073 writes, 180,249 B scratch vs 805,349,455 B modeled
stock floor. It assumes rows can be generated on demand, **not** that
an upstream 200,835,264 B packed cell would be free.

Default sheet, F = 4,808,579 bytes, stock floor **19,232,567 B**:

| held cells per bundle | counted scratch B | staged RGB B | writes | jumps |
|---:|---:|---:|---:|---:|
| 0 | 76,181 | 0 | 3,238 | 3,237 |
| 1 | 464,981 | 2,332,800 | 1,618 | 1,617 |
| 3 | 1,242,581 | 3,499,200 | 74 | 0 |

**Among the cell-streaming arms, prefer three held cells here.** At
28×16,384, holding one reduced 32,752 writes to 22. For eight
1920×1080 cells not even one fits the 2 MiB cap: both arms did 8,642
writes. Tiny 40×14 is a counterexample even on memory: stock 6,841 B
vs at least 65,953 B here. Keep the simple small writer or shrink the
I/O buffer. Stock can submit the entire PNG in one write. No claim
that checksum combination, staging, extra copies, I/O or callback
backpressure are faster without measuring them together.

### Separate the producer and file comparisons

For the producer comparison keep both the full RGB sheet and stock
PNG publication unchanged. Compare final PNG and actual JSON byte for
byte alongside transfer measurements. That isolates the new source
of RGB; this file probe's one-byte metadata marker cannot check JSON.

The **first file-only control** should keep that full sheet too. After
backend acceptance, stream its rows in order into one IDAT using running
Adler and CRC states. No live callback, transposition, per-line combine
or donor book is required. This removes 14,425,247 B of default vector
payload (R + Z + F) before writer scratch. With a 64 KiB buffer the
sheet plus buffer alone would be 4,872,856 B. This is a projection,
not a tested arm. Compare held cells against that simpler stream, not
just against stock: the remaining gain comes from avoiding the input
sheet, at the cost of writes during rendering and a longer-lived
private candidate.

### Old cell pulls

These are same-geometry, trusted-process experiments. The supplied
source ordinal is not proof. Bind a synthetic content identity to a
SHA-256 of its complete cell bytes during seed generation, verify it
as consumed on a single opened old inode, and reject late mismatches.
No dependency on old filters, headers or gaps: regenerate all of them.
This authenticates consumed pixels against the retained book, **not**
the integrity or decodability of unused donor bytes. A real book
would need exact render keys including epoch/preset and filter,
dimensions and format, a committed generation and a valid old layout.
The existing JSON is not such a book. No discovery or persistence
measurement. The synthetic plan is given; validate it before issuing
work in a real route. Missing proof means fresh, not a guessed match.

For at most one fresh cell per band, that callback can drive each
output line immediately. Pull the other columns in that line. Keep
one running digest per column, not a staged band. When at least half
the columns pull from a single old band and there are no off-band
donors in that output band, gather a window spanning as many rows
as fit into 64 KiB. Otherwise read exact split ranges. This trades
read amplification for calls. The trigger counts positions, not
unique coverage; repeated donors can waste reads. Negative budget
in the log denotes this arm.

| operation | fresh RGB B | exact old B / calls | pull old B / calls |
|---|---:|---:|---:|
| replace cell 7 | 388,800 | 4,276,800 / 3,036 | 4,677,195 / 75 |
| reverse 12 | 0 | 4,665,600 / 3,312 | 4,713,495 / 75 |
| repeat 5 sources into 11 positions | 0 | 4,276,800 / 3,036 | 4,468,127 / 73 |
| interleave all three bands | 0 | 4,665,600 / 3,312 | 4,665,600 / 3,312 |

All write the full F in 74 calls. The first two and last rows cost
1,242,581 B scratch with exact bundled reads or 137,821 B on pull,
excluding the previous 384-byte digest array. Both hash all 4,665,600
active bytes plus four identity bytes per cell, even on a pure reorder.
Repeat has 32 B less new book and 4,276,800 active bytes. Stock has
no such hashes. A warm revision saves **upstream work**, not output
bytes. Compare against a warm CPU frame cache, not just a rerender.

### Matched producer accounting, not a joint run

The independent CPU study
`c1bc00a41:docs/doperpowers/ledgers/2026-12-17-sheet-cells/README.md`
used different synthetic colours. Same jobs blob, same top-left RGB8,
270 rows of 1,440 B per cell with no pad. At 12 distinct 1080p positions
the cell-only transfer **is** the 4,665,600 B consumed here, once.
Add 141,720 B of gaps to reach P = 4,807,320 (5,820 B/row), 826 filters,
74 block headers, zlib framing and PNG framing to reach F. One live
mapped cell plus the three-cell path costs 1,631,381 B of counted
payload, not an additional sheet. Release a mapping only after its
last row is consumed. The synthetic writer fills staging or the output
line directly; a mapped source could require another copy.

* No full CPU reader: modeled 99,532,800 B RGBA → 4,665,600 cell B.
  A single approved edit needs only 388,800 new cell B on that path,
  **plus** the old reads above. Never count this against a cache hit
  already on CPU.
* Full CPU reader (including an accepting legacy cache writer):
  share the full fetch. The opaque companion models 74,649,600 packed
  B plus restoration of 99,532,800 RGBA B and 24,883,200 CPU box taps.
  Adding reduced readback to unchanged RGBA fetch costs 104,198,400 B.
  Old sheet cells cannot supply missing full frames or entity picks.
* At 4K, 64×4 cuts split all 129,600 boxes per frame. Combine 259,200
  unrounded contributions before packing. Early rounding missed 76,388
  boxes in the producer case. Twelve such positions **project** to
  398,131,200 B RGBA, 298,598,400 B full RGB or 4,665,600 B cell-only;
  the file layout doesn't depend on the source resolution.

## Failure boundary

[Current job](../../../cpp/daemon/jobs/src/jobs.cpp#L699) removes old
metadata before encoding, then publishes each file separately by
[rename](../../../cpp/ir/src/container.cpp#L227). The trial instead
prepares both temporaries, requires successful PNG close and backend
acceptance, removes old metadata, renames the PNG, then renames the
metadata marker. Same directory, exclusive private temporaries, one
publisher, one-byte metadata stand-in, no durability or atomic-pair
claim. Not a crash or concurrent-reader test.

Injected write failure after 66,922 B, close and backend failures after
all F bytes, incorrect mapping after 4,784,128 B and corrupted last cell
after 4,783,806 B preserved old PNG **and** marker and left no temporaries.
Injected PNG rename failure left the old PNG without metadata; injected
marker rename failure left the new, stock-exact PNG without metadata.
Neither paired stale metadata with new pixels. The probe aborts, not
retries; charge all failed work again if restarting. A stronger pair
contract would need a different reader-visible publication mechanism.
