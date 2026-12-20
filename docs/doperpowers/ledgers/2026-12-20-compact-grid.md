# Stop generating blank pixels: compact resolve through a closed file

**Private CPU falsifier, not a renderer setting.** The [cubic trial](2026-12-20-cubic-shutter.md)
bounded where an overlay can change. This comparison asks whether
blank and held sites can be left out of the producer's raster altogether
and still supply the ordered consumer and a lossless export.

## The two producers

`a213d1239`, [grid_test.cpp](../../../cpp/render/regions/tests/grid_test.cpp),
release `pld_motion_composite_test` with `GTEST_FILTER=CompactGrid.*`
and the same `PLD_CUBIC_PDL` as the cubic trial. 15 outputs from all
120 W-math archive positions, **not** the resource-backed benchmark
or authored shutter times. At `33dec334b` both tests failed: no sparse
directory and 16,588,800 sites on each side in group zero. Both passed
at `a213d1239`. Fresh is a separate PDL replay with full-size stock
strips and CPU resolve. The other arm traverses the live descriptions,
serializes them, runs the ordinary overlay adapter and builds full
strips too. It does **not** avoid path conversion or flattening.

Each nonempty 64×4 header has an eight-bit mask from the inclusive
command X ranges. Remove demands outside the changing set on steps
1…7, never on opening. Pack surviving headers into a 64-pixel-wide
raster, one header per four rows. Column offsets, payload bases, paints,
local sample positions and the 4×4 complexity bits survive that move;
the CPU resolver does not use the old GPU dispatch lists. An address
word holds the aligned pixel base and eight demand bits. A cached
product without proof is dense, not empty. The fold reconstructs
ordered four-word records including absences and repetitions. Only
the private consumer may see that compact product. No published Y5,
other reader or reuse across edits is implied.

[Counts](2026-12-20-compact-grid.counts), sums over 15 groups:

| Work or data | Full | Compact |
|---|---:|---:|
| Sites passed to the stock CPU resolve | 248,832,000 | 15,811,584 |
| Packed records written, 16 bytes each | 3,981,312,000 B | 252,985,344 B |
| Extra address directory | 0 | 3,888,000 B |
| Packed records read by colour gather | 248,832,000 | 4,858,720 |

61,764 actual pages resolved, 93.65% fewer sites. These are logical
operations, not traffic counters or a claim about proportional time.
The compact side still visits headers, tests command spans, creates
strip and packing scratch, and the CPU mirror writes float planes and
entities before half packing. The independent oracle is extra work in
the diagnostic. The archive has no dense hits. In the old small hit
control alone the unused site counter included the existing product;
the page writer charges only new resolves and checks that difference.

Every reconstructed half, linear RGB word, RGBA8 pixel and opening pick
matched. CPU scalar no-view arithmetic follows the shaders' operation
order with CPU transfer functions, over linear (2⁻¹⁰, ⅛, ¼), not the
archive's original backdrop. Blanks finish at RGBA (3,99,137,255).
The small controls include a held coloured shape, a pick surviving
rounded-zero colour, a corner present at step 3 only, and a dense hit
of that step. Removing the corner or declaring the hit blank loses
the flash. Dropping the held shape loses its opening pick. Ignoring a
point-only run boundary changes red **4 to 5** on actual resolved
half records, confirming the scalar counterexample.

## Three distinct file comparisons

Use `PLD_GRID_EXPORT=1` only in a new, empty, private
`TMPDIR` named `c12-advisor-stream.XXXXXXXX`. Test inputs and generated
files are ephemeral. Output is 1920×1080 at 60/1 for the diagnostic.

1. **Dense pipe compatibility.** At `a213d1239`, comparison of
   `grid.rgba` with `fresh.rgba` passed (124,416,000 bytes each).
   FFmpeg 9.1 from the locked install, one thread and one filter
   thread, RGBA rawvideo, BT.709 primaries and IEC 61966-2-1 transfer,
   FFV1 level 3 BGRA Matroska, as in
   [readback](../../../cpp/media/src/readback.cpp#L165). Closed size
   816,679 B. With passthrough frame sync the full RGBA decode compared
   byte-for-byte with fresh. This does not exercise the GPU sink.
2. **First export without an earlier file.** Regenerate the same raw
   pair at `a213d1239`. Both the raw comparison and the
   [unpruned masks](2026-12-20-compact-grid.history) matched the
   earlier run. Each bit covers 64×72, ordinal 449 printed leftmost;
   proof is from all eight *reference* header sets, never just change.
   The separate consumer at `bfd2d63da:cpp/media/tests/delivery/blank_first.c`
   uses `history.txt grid.rgba fresh.rgba`. It tests a **different**
   profile: 450 FFV1 slices and resets every six positions. No CLI
   file supplied here. Active unions 99, 100, 106 for cuts of 6, 6, 3.
   Both candidates read 26,892,288 B via 105,048 reads at 1,459
   occupied positions, but still require a dense input file here.
   A writable canvas restored five regions, wrote 35,278,848 B and
   supplied 124,416,000 B to the codec. The template arm supplied
   **44,568,576 B**, including 16,699,392 B cold calibration and
   1,512 active slice-positions grouped into 126 calls. Both matched
   fresh ordered packet and cut commitments and picture hashes under
   continuous and reset decodes. Each file closed at 1,306,923 B.
   A valid background-only file passed its own truth and was refused
   for the math frames. Fewer input bytes did not make the private
   profile's file smaller than the CLI's.
3. **No dense candidate handoff.** `355fc779d` and delivery
   `d0a4a13ea:cpp/media/tests/delivery/blank_first.c`, same two CPU
   tests passed. The candidate did not create `grid.rgba` or use the
   unpruned reference masks. Instead the producer unions the low bits
   of the post-pruning page addresses of all eight logical inputs.
   For a dense-only hit it demands the step wherever the consumer
   needs it. In-band oracle checks still visit **all** pixels; the
   candidate finishes only the marked pages and supplies the background
   elsewhere. Opening colour and pick are distinct even if rounding
   makes the former all zeros.

   Each of 15 positions has 8,100 bytes of directory (one per 64×4
   tile), then 128 bytes per marked 8×4 page in increasing tile, bit
   and page-local row-major order, RGBA8. 29,511 pages plus 121,500 B
   of directories give **3,898,908 B** total, 96.87% less than the
   full 124,416,000 B. No movie bytes or compression included.
   This is a fixed test wire, not a new product format. In particular
   the reader knows the per-position counts for this archive, checks
   them against the wire and derives all locations from the directory.
   Background, dimensions, sample count and rate are fixed out of band.
   A general stream would have to supply those and frame lengths.

   Both consumers read 3,898,908 B in 15 reads apiece, derived 1,459
   occupied regions and closed before opening the independent full
   raw oracle. Both matched fresh on the private profile under the
   same dual decode, domain, ordered payload and cut checks as above;
   the all-blank negative failed as required. Each closed math file
   was 1,306,923 B. No stock CLI comparison was made in this run.

   | Private consumer | Work after receipt | Codec input B |
   |---|---|---:|
   | Reuse one writable canvas | 2,530 page restores, zero copy-on-write events, 12,395,648 B of canvas writes including initialization | 124,416,000 |
   | First-export template | 1,519,704 B peak buffered cut, 1,953,792 B peak active strips, 24,091,776 B of locally filled background | 44,568,576 |

   SHA-256 for this test (little-endian Linux, release):

   - `grid.pages`: `70c24bdf10162cb18f61938bc863b1b88647d52c70eb27801d95e11756778fd2`
   - `fresh.rgba`: `f0bdc6b3c1ed41fe82f7be69ef917741053c8655ab068e24f21ec96319e90fff`

For either private comparison compile only the named delivery TU,
in its own source tree at its stated pin, with `cc -std=c11 -O1
-Wall -Wextra`, using the include, library and rpath of the same
locked FFmpeg prefix and linking avformat, avcodec and avutil.
Run in a new empty directory with absolute paths. For (2) supply the
15 history lines only, without CTest prefixes. For (3) pass
`--pages grid.pages fresh.rgba`. Require both the general pass and
the pages pass for (3). The warm test binaries and source pins are
not the inputs; regenerate files from the exact paired fixture.
The comparison counts include neither a GPU transfer nor an elapsed
measurement. A file digest is not a substitute for a decoded picture
check, and the outputs of different profiles need not have identical
packetization or container bytes.

## Decision

**Take the compact handoff and ordinary canvas to the real workload
first.** The smaller handoff does not require a special codec. The
template arm eliminates 64.18% of codec input on this sample including
calibration, but retains local reconstruction and two complete decodes.
Here even the private profile's dense control is 60% larger on disk
than the earlier single-threaded CLI output. Keep that profile separate
until the reduction in codec work pays for the other costs on real
exports. Don't subtract measured or projected savings at adjacent
stages from each other.

Neither the sparse page raster nor the delivery wire satisfies a
request for a published dense product. In particular, N4's overlay
module intentionally keeps its contraction behaviour. It cannot simply
be declared an ordered fused form: [registry](../../../cpp/graph/src/registry.cpp#L241)
requires no-contraction modules on the replaced groups too. Nor can
a product be shrunk in the late `sizes` callback after resolution.
An unchanged dense producer with a sparse reader is a separate,
weaker comparator. The timed resource workload still needs the
package-bound support comparison, not another replay of these frames.
