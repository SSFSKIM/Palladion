# Where the sphere edit stops being local

**Use the finished opaque RGB patch with a verified prior lossless
picture for a still. For archival video compare a larger, fresh
slice-shaped gather against decoding the old cut.** Neither path
exists end to end. Today's hardware encoder already reads zero frame
bytes back to the CPU. Don't add a CPU patch round trip there.

Arithmetic and source only. Producer: `bb5c93afc:docs/doperpowers/ledgers/2026-12-20-orbit-edit.md`.
Stock paths at `60a36a37b`; private bank at `27458b5e6`. W-3d frame
51 is a worked geometry model, **not** a captured pair of rendered
files. 1920×1080, four lanes, eight poses, half shutter, 60 Hz,
cards and overlay removed on both sides. Move the opaque emissive
sphere down .125 m. Use the supplied half-open rectangle

    P = [1296,1504) × [704,928), 26 × 28 tiles of 8 × 8.

These 46,592 positions (2.247%) **might** change. They are not a
count of changed packed pixels. All costs below start *after* exact
per-pixel reconstruction, including formerly hidden surfaces, and
exclude proving the bounds. No timings or actual compressed sizes
for this edit.

## Crossing the device boundary

| Payload | Dense bytes | P bytes | What must already be true |
|---|---:|---:|---|
| Linear float4 | 33,177,600 | 745,472 | Still needs the identical terminal transform |
| RGBA8 | 8,294,400 | 186,368 | Exact packed output including alpha |
| RGB8 | 6,220,800 | 139,776 | Alpha reconstructible, not merely ignored |
| NV12 | 3,110,400 | 69,888 | Exact conversion profile, **not** an RGBA donor |

For arbitrary final RGB values inside this certified rectangle,
139,776 is the worst-case fixed-width RGB payload with no further
information: 24 bits per pixel. Not a lower bound on this scene or
on compressed deltas. The current sRGB composite writes literal
alpha 255 (`shaders/frame/composite_common.slang:135–139`). Read
the **quantized target** with integer texel coordinates, not the
linear picture re-evaluated on CPU. A proposed 4-pixel gather writes
three complete 32-bit words per quartet, 52 quartets per row × 224
rows, no read/modify/write or per-tile address stream. A simpler
baseline writes one RGBA word per pixel. Require all 256 UNORM code
values to round-trip on the backend, including channel order. One
miss, variable alpha or another output contract kills RGB-only.

Today's `FrameRenderer::read` copies the **entire** target and
repackages CPU rows (`cpp/render/frame/src/frame.cpp:322–328,842–868`).
The target is sampleable, but `rhi.h:520–522` has no source rectangle
and requires 256-byte row pitch. Even copying a separate 208×224
RGBA texture that way would cost 1,024×224 = 229,376 B of buffer
space, not 832×224. The replacement GPU layer's texture copy is also
whole-level (`cpp/gpu/include/palladion/gpu/gpu.h:1041–1044`).
A compute gather straight to storage/readback bytes is a design;
`cpp/media/src/readback.cpp:43–45` already uses this kind of buffer
for NV12. Wait for a successful writer, reject failed or invalidated
results, pin the source until read, and charge actual held allocations.
A scissor does not make a dense attachment or readback smaller.

### Which exterior is legal?

Use the union of the old and new influence for **each pose and lane**,
not the new silhouette, nor a static screen box at one time. Check
actual view/projection, clipping, derivative and coverage guards and
the unchanged exterior inputs. Don't repeat the mesh-culling guard
as output damage. The original W-3d has a card following this sphere
(`perf/tools/w3d/src/w3d.cpp:340–342,383`); restoring it invalidates
this demonstration. A shadow, reflection, exposure driven by image
statistics, or changed draw order can reach unrelated pixels. Reject
a missing proof; redraw full. Recompute IDs separately when requested.

Take output support **after** every reachable operation:

* The stock fixed tone/view transform, overlay correlation and sRGB
  rounding are pointwise in screen space under unchanged settings
  (`shaders/frame/composite_{3d,common}.slang`). They are not linear;
  don't patch pre-shutter averages or substitute a different LUT.
  Changing transform, exposure, coordinates of a noise pattern or
  its temporal phase requires a new proof. A radius-r output filter
  expands damage by r; recomputing the expanded output may require
  **another** input halo. Unknown/global reach means full.
* `shaders/media/convert.slang` averages each 2×2 chroma block; a
  one-pixel change can change chroma shared with three clean pixels.
  Round outward on the absolute grid; `csBuffer` writes whole 4×2
  groups. For P these coincide with its bounds: 46,592 Y and 23,296
  interleaved UV bytes, UV sample box [648,752)×[352,464). The two
  shader paths don't even accumulate in the same order; retain the
  exact backend profile ([counterexample](2026-12-17-dual-readback.md)).
  For a radius-9 output filter, y=937 exclusive would enter another
  72-line slice row, even though most pixels are still outside P.
* For HEVC, zero CPU frame traffic does not mean an area-sized encode.
  A GPU surface needs its entire correct exterior; the NVENC slot from
  16 positions earlier is **not** the old revision's frame 51.
  Without that exterior, decode of a lossy previous export is not
  an exact substitute. A full conversion touches 8,294,400 source
  and 3,110,400 active destination bytes; NVENC pitch 2,048 reserves
  3,317,760 B. One 60 Hz nominal two-second group starting at zero
  includes 51; no local packet reuse follows from this rectangle.
  Keep [restart and close controls](2026-12-20-revision-close.md).

## No decoded seed: charge the file

For a still, first export a **whole** successful picture and retain
its provenance, not a GPU attachment or permanent decoded array.
Bind the previous revision's exact render key, epoch, preset, absolute
position and sample schedule, dimensions, output/color layout and a
trusted digest. Separately bind the new key and the proof of unchanged
exterior to that exact source. The old key is expected to differ from
the new one. A matching filename, timestamp or checksum supplied only
by the candidate file proves neither identity nor unchanged exterior.

* Raw `.rgba` already exists with a BLAKE3 in the render manifest
  (`cpp/daemon/jobs/src/jobs.cpp:525–578`). Read/check 8,294,400 B;
  8,108,032 B are exterior. Replace 224 spans of 832 B in a **new**
  stream, compute new whole digest, write 8,294,400 B. Never mutate
  a prior file: repeated frames may be hard links. No need to hold a
  second dense allocation. Dense CPU restitch instead can overwrite
  the just-decoded private buffer; preserving a shared raw image by
  copying it first adds 16,588,800 logical read + write bytes.
* Stock `FrameCache` takes one checked zstd frame with a 128 B
  header. Read its full bounded compressed size, decode all 8,294,400
  B, **enable** digest verification (off by default), require the
  expected external digest too, patch, then recompress and hash the
  whole new raw frame if caching it. No independently writable 8×8
  records. `cpp/render/delegate/src/frame_cache.cpp:96–185` checks
  key, sizes, layout, header and zstd frame; a stale but well-formed
  donor must also fail the provenance comparison. Charge the first
  compression, write, retained bytes, eviction and missed lookup.
* With no optional cache, stock PNG **itself** suffices for this
  format-specific design. It has a single IDAT with zero row filters
  and stored DEFLATE blocks (`cpp/daemon/jobs/src/png.cpp:40–81`).
  Scan and authenticate the full old file while producing a private
  new one. For filtered byte j the absolute file offset is
  **48 + j + 5 floor(j/65535)**. The replacement in row y starts
  at j=7681y+5185 and lasts 832 bytes. Rows **716,733,844,861**
  cross block headers after respectively **159, 652, 16, 509** bytes.
  Thus 228 spans, including two splits *inside a pixel*. A single
  flat write per row would overwrite DEFLATE headers. Preserve all
  framing, reconstruct RGBA before substitution, recompute Adler-32
  over the entire filtered stream and IDAT CRC over type and new
  data (Adler at file offset 8,296,158). Refuse noncanonical inputs;
  authenticate original, close, independently compare decoded bytes
  and the canonical output against fresh controls before publication.
  This differs from the [tested cold PNG path](2026-12-17-frame-file.md);
  no patch writer was run.

For PNG-only, full+patch GPU payload is 8,480,768 B (8,434,176
with opaque RGB patch) vs 16,588,800 for two full RGBA downloads.
But cold write + old scan + revised write are **24,888,534 B**
vs 16,592,356 for two fresh writes; checking both closed files adds
16,592,356 on **either** arm. No credit for avoided file bytes.
If the donor fails late, discard the private output, charge all
attempted traffic and restart full. Never accept an uninitialized
exterior or publish before the donor check.

## Exact FFV1 histories, not individual changed tiles

`--sink readback` currently transfers **full RGBA per position** and
feeds FFmpeg BGRA FFV1 level 3 in Matroska. No forced slice geometry,
Rice profile or six-frame resets (`jobs.cpp:819–825`,
`cpp/media/src/readback.cpp:93–142,169–191`). Existing lossless video
can supply raw pixels by decoding, with actual seek/reset dependencies
charged; it cannot be assumed to accept the bank's slices. A fallback
without an interval contract is whole-stream decode, patch and full
encode. New video still costs all output bytes and final verification.

The private [bank evidence](2026-12-17-ffv1-grid.md) instead uses
fixed v3 Rice/CRC profiles, six-position cuts, square mini-encoders
of 16/4/1 histories. `cpp/media/tests/sparse/packet_bank.c:122–140,
278–351` requires the same ascending active ordinals from cut start
to end and **every** cell in each active rectangle every position.
For P alone, 64×4 gather cells span columns [20,24) and rows [176,232):
224 cells, 57,344 pixels. These are not FFV1 slices.

| Grid | Per-slice shape | Ordinal columns × rows | Histories | Cells/phase | RGBA / NV12 B per phase | Mini-packets per six |
|---|---|---|---:|---:|---:|---:|
| 100 | 192×108 | [6,8) × [6,9) | 6 | 486 | 497,664 / 186,624 | 18 |
| 225 | 128×72 | [10,12) × [9,13) | 8 | 288 | 294,912 / 110,592 | 12 |
| 450 | 64×72 | [20,24) × [9,13) | 16 | 288 | 294,912 / 110,592 | 6 |

For an isolated change at 51, assert the other five unchanged first.
225 and 450 cover [1280,1536)×[648,936) identically. 450 has twice
the relocations (96 vs 48) but one 4×4 group rather than two 2×2.
Neither grid can source the extra 27,136 pixels at 51 from undefined
storage. In [48,54) compare:

* **Fresh gather, no old decode:** supply **1,769,472 RGBA** or
  **663,552 NV12** bytes, including 48–50 before the edit to recreate
  entropy state, and 52–53 after it. Those five phases must actually
  be regenerated or otherwise available. Only an independent reset
  ends the obligation; copying unaffected *prefix* packets alone
  doesn't initialize the mini-encoder. Grid 100 needs 2,985,984 /
  1,119,744. Charge a full cold six: 49,766,400 / 18,662,400. Thus
  original + revision raw supplier bytes at 225 or 450 are
  51,535,872 / 19,325,952 vs 99,532,800 / 37,324,800 dense twice.
* **Old decode + P:** read the exact previous compressed seed,
  decode [48,54) from its verified reset, supply each phase's cells
  from that decode except for the 186,368 / 69,888 new bytes at
  51. This can stream one decoded picture at a time. With ordinary
  full decoding, charge **49,766,400 / 18,662,400** logical decoded
  bytes to avoid **1,583,104 / 593,664** GPU supplier bytes. Still
  feed the same 1,769,472 / 663,552 to the bank. No old slice-only
  decoder assumed. A raw PNG of 51 alone cannot supply phases 48–50
  and 52–53. NV12 here is an exact plane experiment, not an RGBA master.

Both require verified seed headers, matching configuration, key/phase,
complete mask proof and capacity **before** relying on the old slices.
Split and validate lengths, relocate only live residuals with destination
prefix and new length/CRC, keep clean histories, write all packets,
cues and absolute PTS. Check old whole digest including unused bytes;
check new closed file, continuous and reset decodes, seeks, exact
channels, timestamps, count and fresh ordered payload control. Reject
stale mask, damaged trailer, changed profile, failed late open or
partial advance; discard and restart, not a mid-cut switch. Actual
file traffic includes the whole movie, not just this cut. No inference
of compressed byte fraction from area. The synthetic 13-picture BGRA
cold sizes at 225 and 450 were 12,741,895 and 12,828,963 B; on a
different 29-position all-zero control seed they were 365,198 and
718,441 B. Neither estimates W-3d. The mini bank sets a local 1/30
time base; [60 Hz mux tests](2026-12-17-ffv1-rates.md) do not certify
every grid/profile here. Use global rounded boundaries (800 to 900 ms
for this cut), not repeated 17 ms steps. No audio saving.

## If the sphere is changed throughout the cut

Don't extrapolate P to the other five exposures. For the **same**
offset throughout [48,54), project both balls at all eight instants
per frame using the producer's camera axes and
`perf/tools/w3d/src/w3d.cpp:92–99,357–405`. For frame i and step k:

    t=(i+k/16)/60, θ=(90t−35) degrees, L=√60.25
    r=2.6 cos θ, q=2.6 sin θ, z=.9+.3 sin(2πt)−{0,.125}
    b=(2r+7.5(1.2−z))/L, d=(7.5(7.5−r)+2(3.2−z))/L
    lo,hi = c + (540/tan 20°) (v d ± R√(v²+d²−R²))/(d²−R²)

The last line solves tangency |v−ud|=R√(1+u²) in normalized image
coordinates u, for (v,c)=(q,960) or (b,540), R=.31 m. Take extrema,
add four pixels each side, round outward to 8. Keep the supplied
slightly wider #51 instead. Conditional on the producer's guard
assumptions, **not** a validation of native floating-point bounds,
nor a claim that its triangle omissions apply at other positions.

| i | x | y | Potential pixels |
|---:|---|---|---:|
| 48 | [1264,1448) | [728,936) | 38,272 |
| 49 | [1272,1456) | [720,928) | 38,272 |
| 50 | [1288,1464) | [712,920) | 36,608 |
| 51 | [1296,1504) | [704,928) | 46,592 |
| 52 | [1304,1488) | [696,896) | 36,800 |
| 53 | [1312,1496) | [688,888) | 36,800 |

The per-phase sum is 233,344 pixels (933,376 RGBA bytes with an old
decoded supplier). For a bank, union the intersected ordinals, not
the bounding rectangle: x<1280 occurs only at y≥720. Relative to
the P-only table, add column 9 at 225 or 19 at 450 in rows 10,11,12.
No additions at 100.

| Grid | Histories | Six RGBA / NV12 bytes | Six mini-packets |
|---|---:|---:|---:|
| 100 | 6 | 2,985,984 / 1,119,744 | 18 |
| 225 | 11 | 2,433,024 / 912,384 | 30 |
| 450 | 19 | 2,101,248 / 787,968 | 24 |

450 saves 331,776 RGBA bytes over 225 here. But **one more actual
ordinal** at 450 gives 16+4 instead of 16+1+1+1: 12 mini-packets,
2,211,840 RGBA bytes (+110,592). This is the hull control, not a
reason to transfer a dummy history. Local padding with a discarded
20th residual would cost those extra codec bytes without extra
readback, but `group_take` currently pads only the 81-slot case.
Do not publish a filler slice. Compare the actual cold file, clean
packet traffic, held memory, proof, exterior generation and finished
file checks before choosing. For the one-frame still, no FFV1
history machinery is justified at all.
