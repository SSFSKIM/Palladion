# One dense source and one compact override: private consumer trial

**Try the direct consumer; do not add a dense copy before it.** At 4K
a six-glyph edit sequence including the cold frame writes 143 MB of Y5
instead of 1.33 GB. Gathering an intermediate Y5 on the eight changed
positions alone adds 2.12 GB of logical reads and writes. A pan takes
the original dense path. This is a CPU-verified **byte model**, not
hardware performance, a graph contract, or a change to frame identity.

Source `656c9770c`; modelled node
`112eacf540aac56c8856cd983e91904d9a49cd16`. The same Tier 0 sources at
both pins. One Hybrid64 step, one full-frame native viewport, no filters
or backdrop dependence in the overlay, colour demand only. Workloads:
the real 60-position [paint animation](README.md) at 1080p and the three
[placement sequences](geometry.md) at both sizes. The 4K input is a
native extraction, not the 1080p input times two.

## Counts and residency

[Every position](transport.tsv) (ranges repeat **per position**), and
[totals](totals.tsv). Width is pixels, height of a tile is four. Upload
is CPU-written stream payload, not bus traffic. Writes mean the device
producer's output records, not encoder writes. Counts include **all**
empty tiles at cold start and on fallback, unlike the occupied-tile
baseline in the CPU studies.

| Height, edit | Width | Fresh upload B | Base only B | Base + recipe B | Fresh Y5 written B | Patched Y5 written B |
|---|---:|---:|---:|---:|---:|---:|
| 1080 paint | 64 | 33,248,160 | 1,855,204 | 592,892 | 1,990,656,000 | 47,919,104 |
| 1080 paint | 16 | 62,682,240 | 2,818,952 | 1,091,480 | 1,990,656,000 | 42,119,168 |
| 1080 one | 64 | 5,545,088 | 632,992 | same | 331,776,000 | 34,258,944 |
| 1080 six | 64 | 5,546,296 | 749,780 | same | 331,776,000 | 36,532,224 |
| 1080 pan | 64 | 5,484,392 | 5,484,392 | same | 331,776,000 | 331,776,000 |
| 2160 one | 64 | 13,550,408 | 1,540,380 | same | 1,327,104,000 | 136,499,200 |
| 2160 six | 64 | 13,552,024 | 1,747,436 | same | 1,327,104,000 | 143,183,872 |
| 2160 six | 16 | 33,149,944 | 4,019,456 | same | 1,327,104,000 | 141,049,856 |
| 2160 pan | 64 | 13,509,448 | 13,509,448 | same | 1,327,104,000 | 1,327,104,000 |

Prefer **64 for the first trial**. At 2160p six-glyph, 16 saves
2,134,016 record-write bytes but adds 2,272,020 upload bytes and 874,800
CPU header cells. For paint-only, 16 saves 5,799,936 write bytes at
498,588 extra recipe-arm upload bytes. Keep both options for measurement;
upload, GPU memory traffic and CPU work do not have interchangeable costs.
No cross-width mixing was tested.

* Fresh: `frame_data.cpp:finish/pack` concatenates four words per wide
  tile, commands, data and the two dispatch lists (one word **per tile**
  over both lists); add 48 B per paint. `node.cpp:sizes` reserves floors of
  4 B for words and 48 B for paints. No floor changes these rows. Uncut
  dispatch push blocks are 96 B per nonempty list, counted separately.
  No test poison, fixture readback or timing parameters. New consumer
  bindings and pass submission overhead are not stream payload.
* At 4K fresh 64: 32,400 headers, 518,400 header bytes and 129,600 list
  bytes every position. The six-glyph path still generates 291,600 **CPU**
  headers (nine full grids), but uploads only 34,957 across ten positions:
  32,400 cold, 2,557 overrides, zero on return. Of those overrides, 1,133
  have zero commands, including 422 over previously occupied tiles.
  `zero_tiles` counts all zero-command overrides, not just disocclusions.
  `resolved_tiles` equals uploaded header count for the base-only arm;
  multiply by 16 for header bytes. For paint + recipe, only the first
  patch uploads new headers; each edit still resolves its whole patch.
* **Base only:** keep immutable Y5 (16 B/pixel, 33,177,600 or 132,710,400 B)
  across positions 1–60 paint or 1–10 local. New strip inputs, rank and
  output are frame-local until that position's last reader. The 4K 64 six
  case needs up to 2,117,336 B on top of the base (2,064,384 patch output,
  rest inputs and directory). `peak_B` is the maximum requested live slot
  bytes for **one** frame in flight, including cold. It is not a heap
  allocation measurement: add concurrent per-frame transients, any old
  base still in flight at replacement, arena alignment, reservations and
  driver overhead. A new pin is not a free reuse of an in-flight output.
* **Base + recipe:** on the first paint-only edit, publish the compact
  words including lists plus directory as a second immutable derived
  product. Its identity covers epoch/preset and device, extent, width,
  sample pattern, ordered active coverage inputs, exact changed tile set
  and paint-slot remapping. No colours or live entities in it. The warm
  part of the paint case keeps 21,764 B (64) or 29,784 B (16) over
  positions 2–60. Then just six fresh paints = 288 B/position. The extra
  bytes replace that frame's upload rather than adding a second copy in
  the peak model. Publishing from a transient stream to a persistent
  buffer by copy would add a one-time read and write of that payload;
  the model assumes one upload to a keepable allocation. No later frame
  reads a Stream region left by another. The CPU index also needs 13,788 B
  at 64 plus the pinned strips (554,136 B) and draw inputs. The model
  checks the regenerated compact recipe byte-for-byte excluding paints;
  it does not measure savings in CPU assembly.
* Reuse needs a completed or correctly ordered live product on the same
  device with a valid content identity and budget lease. Wait for the
  producer serial and first-reader barrier; invalidate on loss, failure
  or overflow. A lost recipe but live base permits the base-only arm.
  Replace the base on a miss, global change or refusal. No chain and
  no dependency on playback direction. Under resource pressure or when
  estimated total cost including residency and the consumer is not below
  fresh, draw fresh; only keep that new complete source if the next use
  justifies its pin. The experiment uses structural refusals and work
  budgets, not a calibrated cost crossover. On the pan each old base is
  dispensable: nine camera changes, nine fresh choices before traversal.

## Private wire agreed with the output lead

Logical dimensions W,H. One dense resource and at most **one** strip.
For N changed wide tiles sorted by increasing original row-major ID,
pack one complete tile per four rows into a resource of width ww (64
or 16), height 4N. The payload at this boundary is packed Y5 `uint4`
per pixel, not the CPU's float planes. For the isolated fixed-background
final-colour trial it can instead be the identically addressed RGBA8Unorm
result after composition, **not** Y5 reinterpreted as colour. A frame
that replaces the base or equals it has no strip or rank table.

CPU writes a directory of `uint2(mask,before)` per 32 logical tiles,
LSB first; before is the count of set bits in all earlier blocks.
`transport.h:Rank` checks every lookup. For tile count T, cost is
8 ceil(T/32) B: 2,032 / 8,104 B at 1080p and 8,104 / 32,400 B at 4K
(64 / 16). Upload it per patch, or once with an immutable recipe.
The directory is a separate input to the consumer, never stale output.

```text
t = (y >> 2) * ceil(W / ww) + x / ww          // integer division
(mask, before) = rank[t >> 5]
bit = 1u << (t & 31)
if !(mask & bit): read dense(x,y)
else:
    k = before + countbits(mask & (bit - 1u))
    read strip(x % ww, 4*k + (y & 3))
```

Use original output coordinates for transformations and any position
dependent operations; ignore padded lanes. A dirty tile with no commands
has a **set** bit and a real payload: transparent overlay or converted
background for final colour. A 4×2 or 2×2 conversion cell starting on its
native aligned grid needs one lookup; if cropping changes alignment,
split crossing cells or decline. Preserve sample and arithmetic order.
Check 4N against actual maxTextureExtent before a texture path; check
byte-slot, index and dispatch limits too. Fall back, do not atlas. Largest
tested strip: 1,595 tiles = 6,380 rows. No ID resource from this wire.

### Who still touches the whole frame?

* A composite reading **every** pixel reads one Y5 record per pixel
  from base **or** override, not both: 132,710,400 B for one 4K step.
  A tile-cooperative reader needs 32,400 directory lookups at 64 wide
  (259,200 logical B before cache reuse, 8,104 distinct B); a 4×2
  converter needs 1,036,800 lookups if it does not share across cells.
  The composite or surface sink still writes its own complete output.
  Only the producer avoids a full read/copy/write on an edit. For an
  isolated 2D final-colour source, compute changed final tiles only if
  the backdrop, view transform and every other contributing input are
  fixed. The final conversion still visits the full destination. Mixed
  or moving backdrops require the overlay information or fresh work.
* A consumer requiring contiguous Y5 must gather **one** full read and
  write (265,420,800 B extra per changed 4K position if subsequently read
  as dense), plus another live full-sized slot. Copying the base then
  overwriting the patch is worse. Do not charge this to readers that
  can gather directly into the final cache or readback destination.
  A dense RGBA8 cache write/readback is 33,177,600 B at 4K (8,294,400 at
  1080p) plus its source reads and any host transfer. Either write the
  cache's required complete format directly or take the dense path;
  never publish a bare patch as a frame.
* Picks take a **fresh** opening ID path, not a colour hit. At this
  node pin the safe implementation on ID demand is full resolve with IDs:
  the normal fresh streams, full 16-byte Y5 writes plus 4-byte ID writes
  (another 33,177,600 B at 4K), before ID consumption or readback.
  A future alternative needs its own proven sample-zero ordinal base,
  overrides, current slot-to-entity mapping and zero-opacity invalidation;
  a dense ID consumer still costs one full ID plane. Test renumbering,
  the opacity flip and current opening order separately.

## One proof boundary, not a second frame identity

A shared pure decision should consume validated ordered overlay inputs
from either writer at the **same** realized device-placement boundary,
a pinned source and the complete request configuration. Return Fresh,
Same, Repaint(slots) or Redraw(tile IDs, ordered draw subset), with
separate ordinal eligibility. Neither writer rewrites a scene or render
key. Today these are two research cases (`proof.h:compare` and
`geometry.cpp:Planner::plan`), **not** a shipped unified function.

1. Compare epoch, device implementation, all sample settings, step,
   extent, camera and global influences first. Decline unknown effects,
   invalid inputs, incompatible grouping, membership/order uncertainty
   or unavailable holds. Stable content handles, not transient pointers
   across scenes. The 2D adapter's composed transforms, stroke outline,
   joins and camera-converted hidden draws are inputs; PDL conversions
   alone do not establish identity of a live scene.
2. Equal ordered effective geometry, fill rules and active slots allow
   binding fresh paints. Repaint every tile whose command list reads a
   changed slot, including unchanged paints above and below. An alpha
   crossing zero can alter joint Hybrid coverage and picking; take fresh.
   Do not charge every moving frame the clipped-subpath walk: it is a
   narrow witness, only worth trying on an eligible changed reveal.
3. Otherwise, for supported local placement only, use the old and new
   whole-draw tile bounds and include all current intersecting draws in
   order. See [the proof and limits](geometry.md); no proof from a
   previous pixel or command occupancy. The union includes clears.
   Unsupported geometry, a spent work budget or no expected benefit
   takes fresh. Decline rather than skip any required validation.

## Test-only seam at 112eacf54 (not implemented on device)

* New files and private registry only. Follow
  `cpp/render/overlay2d/tests/{frame_fixture.h,capture.h}` for registry
  setup and the capture control. Its registry callback can replace
  composite, but **cannot** make the existing overlay implementation
  produce arbitrary strip dimensions: `src/node.cpp:sizes` checks full
  extent, `ensure_overlay_form` fixes the dense form, and its record uses
  a single output address. Do not pass partial writes off as that form.
* In an isolated registry, declare a dense shared base producer and a
  frame-local override producer with its own byte form, and a test-only
  consumer reading both. Use prepared, immutable sections keyed by
  content. The stock `FrameData::make` enumerates only the current
  description, so it cannot silently fetch an earlier frame's section.
  Make a missing base a normal fresh path, not a late lookup in record.
  Make presence part of graph shape and N known before output layout.
  In `cpp/graph/include/palladion/graph/exec.h`, `outputs` precedes
  resolver and `sizes`; request exactly ww × 4N × 16 B for the byte
  component. Declare the CPU-written directory as a consumer Stream
  slot; for recipe reuse bind a declared shared input instead. No
  undeclared addresses or persistent aliases to streams.
* Use `transport.h:compact` for override strips. Populate a test Section
  following the private `frame_data.cpp:finish` (not exported): offsets in
  words in order tiles, commands, data, simple, complex; paint_base and
  out_base zero. Use the public pack, work counts and chunk ranges. Push
  the existing 96-byte ResolvePush with tiles_x=1, width=ww, height=4N
  and local list IDs. Dispatch ordinary simple and complex kernels with
  no IDs. `tier0_resolve_common.slang:site/store` is already local to
  this raster and each pixel depends only on its wide tile. No coverage
  kernel change is needed. Its CPU equivalent is checked here, not
  device execution.
* The test consumer selects the raw record before unpack, like
  `shaders/frame/composite_common.slang:overlayAt`; keep every later
  operation identical. A diagnostic gather can read back the assembled
  bytes and compare to dense capture; exclude that from performance.
  Match all four words against fresh on **each** backend before timed
  work. Check clear, eviction, reordered requests, interrupted producer,
  pan and zero-opacity controls. Trace devices validate wiring only.
  The test-only frame encode and prefill-ID shaders are not production
  sink traffic. For a cost verdict compare the real direct consumer to
  fresh including the fused 2D path, not just against dense Y5.

## Exact fixture and expected-output recipe

Inputs at `82ab68e8545b9bfdc17783a75630aa208350ff98`, original C11
translation and matching release binaries. Recreate with the same
asset/font environment as benchmark-audit. From that checkout, only
under an authorized CPU booking, `out` a new private scratch directory:

```bash
tools/env python3 -B - "$out" <<'PY'
import hashlib, json, subprocess, sys
from pathlib import Path
from perf.c11 import suite
out = Path(sys.argv[1])
shot, = suite.catalog(["mvt"])["shots"]
assert shot["input_sha256"] == "09b7613e1e1dc37ac134b8b0dcaa103272694242eef6d9b3357ed5de19af01fa"
with suite.private_build(shot) as (root, script, env):
    package, keys = suite._build(shot, script, root/"original", env)
    assert package["package_hash"] == "c9c371f780da731ca44ce2c1c959909a166c5f2352d4abbf547eafb40fb57c2a"
    for h, first in [(1080, 1139), (2160, 1198)]:
        w = h*16//9
        folder = out/f"mvt-{h}"
        folder.mkdir()
        frames = []
        for i in range(first, 1199):
            pdl = folder/f"{i}.pdl"
            subprocess.run([suite.BIN/"pld-overlay-pdl", root/"original/scene.pldn", "--frame", str(i),
                            "--size", f"{w}x{h}", "--shutter-steps", "1", "--out", pdl], env=env, check=True)
            frames.append(dict(position=i, frame_key=keys[i], pdl_sha256=hashlib.sha256(pdl.read_bytes()).hexdigest()))
        manifest = dict(extent=[w,h], name="mvt", input_sha256=shot["input_sha256"], package=package, frames=frames)
        (folder/"manifest.json").write_text(json.dumps(manifest,indent=2)+"\n")
PY
sha256sum "$out/mvt-1080/manifest.json" "$out"/mvt-{1080,2160}/1198.pdl
```

1080 manifest SHA256 `f4fc5349352e33d610823953bc21b7dfb2fe34bf80b59075332cabf15a80735e`;
1198 PDL SHA256s in [geometry.md](geometry.md). Do not silently substitute
a scaled capture. Extraction above combines the two independent original
extractions into one recipe; the measured checks were on the supplied
files, not a second package rebuild.

In this ledger's checkout use the [README compile function](README.md),
with `-pthread` on Linux and assertions enabled. Run:

```bash
for driver in study geometry; do
  cxx "$src/$driver.cpp" cpp/curve/src/flatten.cpp \
    cpp/render/tier0/src/{coverage,pattern,resolve,strips,thread_pool}.cpp \
    -pthread -o "$out/$driver"
done
"$out/study" --bytes "$out"/mvt-1080/*.pdl
"$out/geometry" "$out/mvt-1080/1198.pdl" --bytes
"$out/geometry" "$out/mvt-2160/1198.pdl" --bytes
```

The exact source positions, placement deltas and expected output are
defined by `study.cpp:Study::step/Patches::check` and
`geometry.cpp:trial/Run::step`. For fixture capture take `input` at the
base branch of `transport.h:Count::add`, and `b` plus `rank.blocks` at
its patch branch; an empty override means use the base. `oracle` is that
position's independent dense strip input; resolve it afresh, not from
the patch. A final-colour control composites with the actual PDL
background at each position and the same target transform on both
arms. The optional recipe arm only skips a repeated upload, not the
current paint table, rank lookup or any changed tile's resolve.

Untimed on palladion-cpu 2026-12-16 13:51:38–43Z, one thread, nice 15,
GCC 11.4, source blobs verified after a tool restart lost compiler
stdout. Guards at each launch; loads 37.21/36.15/36.15, probe pids
1087714/1089768/1091334, all returned 0. All 60 manifest hashes and
the native 4K hash checked. The CPU compact result matched the original
tile pack bit for bit for RGBA, four point alphas and ordinal; the
prior fresh checks remained active. This does not emulate GPU half
rounding, prove a shader or measure physical allocation, bandwidth or
end-to-end throughput.
