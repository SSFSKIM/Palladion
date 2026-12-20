# Read the revision rectangle and its opening picks, not the frame

**Prefer CertifiedOnly for the labelled frame 51.** The independent
[CPU screen check](#frame-51-screen-receipt) passed. Still require
the all-step certificate at use; keep RegionOnly for occupied regions. This
is a private opt-in diagnostic, not a change to a producer, a preset
or an accepted output format. Source and analytical payload sizes,
except where a CPU control is identified. No native device result.
The [prior bundle](../2026-12-20-orbit-bundle.md) still uses a dense
readback. This target does not create its archival files.

## Where the bytes actually go

The real comparison is to a dense render of the same complete **edit**,
not an old frame, a crop from a second patch or another oracle made by
the new kernels. 1920×1080, default 120-position W-3d parent, position
51, eight distinct cameras, four samples, labelled sphere lowered
.125 m at all eight steps. Same pinned composite and output transfer
function. The [geometry proof](../2026-12-20-orbit-label.md) and its
prepared checks still apply. Full geometry is used for edge queries
outside that proof. Only the requested rectangle is an output.

| One successful attempt, no carry | RGBA B | linear B | opening ID B | total B |
|---|---:|---:|---:|---:|
| Prior dense diagnostic | 8,294,400 | 33,177,600 | 8,294,400 | 49,766,400 |
| Dense RGBA + picks, no linear (size control) | 8,294,400 | 0 | 8,294,400 | 16,588,800 |
| 176×296 audit | 208,384 | 833,536 | 208,384 | 1,250,304 |
| 176×296 lean | 208,384 | 0 | 208,384 | **416,768** |
| 13×5 clipped bottom-right audit | 260 | 1,040 | 260 | 1,560 |
| 51×11 clipped left lean | 2,244 | 0 | 2,244 | 4,488 |

These are **product bytes**, not heap reservations, PCIe measurements
or speedups. A like-for-like output shrinks by 39.8×. Eight 104-byte
judgement reports per attempt still exist. The layout check enumerates
all actual Readback slots, checks the two held root sizes and reports
own-slot bytes and the unit's readback reservation separately. Log
actual CPU-consumed bytes across retries as well as the accepted
logical count. Without the window option below the renderer still
generates dense Y10, resolves,
composite runs and the final device picture; none of those shrink
with these two output buffers. Wider uses, filters or full-output
consumers would need their own proof.

## Two graph roots, neither a copy of a full texture

[graph.inc](graph.inc) installs distinct forms and implementation
identities for the clipped box and audit policy in a fresh Keep-only
registry. The whole-frame output encoding fixture remains the oracle.
On both new roots `Executable::outputs` overrides the byte layout
**before** admission (`e4960e866:cpp/graph/src/instance.cpp:979–1039`).
The output is contiguous or refused: no split binding, shared cache
entry, dense frame root advertised as complete, or silently larger
transfer. These byte products are not L8 regional bands.

* The per-step fold still writes the same GPU RGBA32F picture.
  `csColor` in [orbit_transfer.slang](orbit_transfer.slang) loads
  absolute texels and writes tight, top-first RGBA8. In audit mode
  append four original linear words per pixel **after** the packed
  plane. The generator checks the quantizer text against the stock
  shader; driver codegen and equality still require native tests.
* The composite declares opening reads only at element zero on both
  ports (`cpp/graph/src/today.cpp:59–72`). Move exactly those two
  texture reads and the composite ID output write from `compose.0`
  into a separate `csPick` pass in that work. The old push no longer
  enables its ID write. The new pass reads the original opening
  textures, not whatever step's recycled Y10 happens to be live.
  The graph owns their lifetimes through the consumer. The nonzero
  overlay entity wins, else use the original view's sample-zero ID,
  as in `shaders/regions/compose.slang:148–153`. Same 8-step fold,
  no re-rasterized pick. The extra pass can extend texture lifetimes.
* Both kernels dispatch 8×8 groups over a cut of **local rows**.
  Skip group tails before reading. For each valid local (u,v), use
  (x+u,y+firstRow+v) on the source and (firstRow+v)w+u at destination.
  1080p source row pitches are 30,720 B logical linear float4 and
  7,680 B logical R32Uint, not assumptions about physical texture
  layout. At (1296,632) the corresponding linear-array offset is
  19,435,776 B or 4,858,944 B for uint. Each compact 32-bit row is
  704 B, **not** 768. The 256-byte rule is for a whole-level texture
  copy, absent here. Signed request starts and oversized lengths clip
  in 64 bits; an empty intersection is refused before submission.
* The unit marks frame-local roots `kept` (`instance.cpp:2933–2942`);
  `holdReadback` cannot retain them (`cpp/gpu/src/core.cpp:2938–2945`).
  Consume each span synchronously on its last writer's segment thread
  into pre-sized private result storage. No mapped pointer escapes.
  A duplicate, missing, split or wrong-length component fails. Neither
  component is exposed to the caller as an accepted answer before the
  wait, incident checks, judgements and retry loop succeed. Reuse an
  opening copy only when that exact product is carried; otherwise
  discard it and require another write. A failed attempt can cost
  bytes even when none is delivered.

## The larger transfer was an input

The graph fixture at this pin replays the legacy Tier 0 overlay (Y5).
Leaving its capture dense would move **273,715,200 B** before a
416,768 B result. Both regional paths avoid that dense input and the
legacy `FrameRenderer::read` of a throwaway target.

**RegionOnly**: [native.inc](native.inc) uses the actual
`StepCapture` and `copyBufferToBuffer` offsets. RHI Y5 already has
all eight planes at step zero. For each row of step k, transfer
16w bytes from 16((kH+y+j)W+x) to 16(kh+j)w. Opening IDs come from
a separate buffer: 4w bytes from 4((y+j)W+x) to 128wh+4jw. No
texture pitch is involved. Map the private buffer only after
`render` returns from successful `finish` (`cpp/render/frame/src/frame.cpp:735–796`),
consume before destruction, never keep a legacy target pointer. The
transfer costs 2,664 buffer copies and **6,876,672 B** of readback
plus the graph stream upload. Replay initializes the full device
overlay, zero outside the requested box, so this is not a dense
picture supplier. The clipped left edge intersects the panel and
guards against treating every overlay as empty.

**CertifiedOnly**: skip even that donor, without assuming a blank
opening implies a blank exposure. Build the real full Tier 0 lists
and Hybrid64 strip buffers from the edited snapshot on one worker.
At each step require command count zero for every intersected 64×4
wide tile. Count is word 1 of each four-word directory entry
(`cpp/render/tier0/src/strips.cpp:651–666`). At frame 51 that means
columns 20…22 and strip rows 158…231, **1,776** counts across the
shutter, in addition to list and strip construction. No command
means zero colour, unit transmittance and zero entity, hence four
zero Y5 words (`shaders/tier0/tier0_resolve_common.slang:227–234,293–338`).
The absent-input path initializes the same zero record and view ID
fallback. Use a separate private description with the same scene3
and view including all cards, one empty screen step, Fold::Whole and
a different key. No legacy device is opened in this arm. Any occupied
tile rejects this shortcut; one CPU negative moves the panel into the
box only on step seven. This does not certify global success/failure
semantics of a skipped overlay renderer or any nonlocal consumer.

## Frame 51 screen receipt

**PASS — CPU only**, reported by Palladion-advisor :331 (2026-12-20).
[screen.cpp](screen.cpp) at `f38384245284b19dfcf60ef50273107712bb048b`,
directly linked against warm `f17d2faf126d46140eae87dd47b8ba4d6432747f`
on palladion-eng3. Verified against comparison pin `e4960e866`:
same W-3d source blob `0b65e0c8f` and Tier 0 tree `376059536`.
Reported flags: `clang++-20 -O3 -DNDEBUG -std=c++23 -ffp-contract=off -fno-fast-math`.
This exercised the standalone TU with `--mirror`, not the CMake
target, regenerated native fixture or a device.

The first launch failed creating the typesetting pool under the
1 GiB limit. Its eight 256 MiB stacks reserve address space even
when mostly untouched (`rust/palladion_typeset/src/lib.rs:382–398`).
Running the test with `taskset -c` on one allowed CPU passed without
raising limits. Tier 0's own single worker does not set typesetter
parallelism.

```text
pose=0 total_commands=525 tested=222 occupied=0 patch_commands=0
pose=1 total_commands=525 tested=222 occupied=0 patch_commands=0
pose=2 total_commands=525 tested=222 occupied=0 patch_commands=0
pose=3 total_commands=525 tested=222 occupied=0 patch_commands=0
pose=4 total_commands=525 tested=222 occupied=0 patch_commands=0
pose=5 total_commands=525 tested=222 occupied=0 patch_commands=0
pose=6 total_commands=525 tested=222 occupied=0 patch_commands=0
pose=7 total_commands=527 tested=222 occupied=0 patch_commands=0
OK f51 empty=1776 late_occupied=66 mirror=1
```

The CPU mirror found bitwise zero RGBA and all four sample alphas,
and entity zero, throughout all 416,768 pixel-poses. The left panel
had a pick on every step. A panel copy added only to the last list
occupied 66 intersecting tiles and gave entity 23 at (1340,650).
This supports omitting the screen donor for this edit, not skipping
the 3D cards, lists used for certification, or the final pick check.
No GPU parity, savings in elapsed time or full-render outcome inferred.

## Checks available on a separately authorized lane

1. Advisor :326 reports **1d36787f4** standalone passed on Linux,
   C++20 -O2. This covers synthetic transfers only. At that pin or here, [control.cpp](control.cpp) +
   [rect.h](rect.h) need only a serial C++20 compiler. No SDK or file
   inputs. Check signed clipping, extreme lengths, one-pixel and
   ragged cases, chunk overhang, real row offsets and counts, channel,
   ID and linear corruption, carry, duplicate/truncated writes and
   overwritten producer storage. Intended command in this directory:
   `c++ -std=c++20 -O1 control.cpp -o "$TMPDIR/orbit-control" && "$TMPDIR/orbit-control"`.
2. For just the no-command certificate include [screen.cmake](screen.cmake)
   once after perf/tools/w3d at **e4960e866**. Only build
   `pld-orbit-screen` and run `bin/pld-orbit-screen`. [screen.cpp](screen.cpp)
   needs W-3d (including its real typesetter) and the CPU Tier 0 overlay
   library, no renderer, shader generation or device. It uses the original
   snapshot: the edit copies frame size and screen sections unchanged,
   and Tier 0 reads only those and the paths. Check all 8 full directories
   by tile intersection, panel positive, last-step-only translated panel
   negative. Optional `--mirror` also resolves on one CPU worker, checking
   all 416,768 pixel-poses for zero colour, sample alpha and entity and
   requiring nonzero picks on the controls. This is not the GPU comparison.
3. For graph checks place this directory beside the original private
   `2026-12-20-orbit-label.cpp` and `2026-12-20-orbit-bundle.{py,inc}`
   files. Include [transfer.cmake](transfer.cmake) once after
   `pld-view3d-pixels` in a private **e4960e866** comparison. Build
   only `pld-orbit-transfer` (not in the default suite). [build.py](build.py)
   pins the exact source blobs, reuses 81efdcad7's generator, and
   emits an independent test TU in the build directory. CPU filters
   `OrbitLabel.*:OrbitLabelFiles.*:OrbitTransferLayout.*` check actual
   preparation, donor round-trip, the late-panel refusal and graph
   instantiation on both trace classes. No trace pixels count as evidence.
4. Native comparator (source only, no device queued): `OrbitTransferNative.CompareWithFull`
   renders the independent dense fresh edit and compares absolute
   crops by walking the full oracle in raster order, including all
   linear bits in audit mode and exact opening IDs in both modes.
   Require both donor paths on the label, a clipped bottom/right
   query and a left-clipped panel query; corrupt the final ID and
   require a mismatch. The oracle intentionally pays full readback.
   `OrbitTransferNative.RegionOnly` and `OrbitTransferNative.CertifiedOnly`
   isolate the two lean suppliers without it. Require real pass, not
   skip, and match their RGBA and opening hashes. No timing under
   validation.

## Occupied donor: replace the row commands, not the acceptance check

Separate optional build switch `-DPLD_ORBIT_GATHER=ON`. With it,
`RegionOnly` substitutes one [RHI dispatch](orbit_donor.slang) for
2,664 copy commands. Actual Y5 buffers already have Storage and
CopySrc usage (`cpp/render/tier0/src/gpu_resolve.cpp:267–273`).
Read them in their capture callback; write directly to a single
Storage | Readback buffer. Group extent 22×37×8, one record per
thread and the ID only at z=0. No CPU float conversion. The uniform
adds 32 upload bytes and the pipeline, bind group and arguments all
cost work. [Ownership](gather.inc) spans recording and completion;
the source remains borrowed, the compact buffer is private.

With the switch on, `CompareWithFull` deliberately records **both**
paths from the very same buffers, waits for the same submission,
and compares every Y5 and ID byte before replaying the gather.
This doubles donor bytes to 13,753,344 for the f51 comparison;
neither isolated supplier pays twice. The test includes actual
nonempty edge coverage. The standalone control also checks the two
address formulae on synthetic, pose-distinct words. No timing,
throughput claim or implicit switch for a failed gather.

## Compute only the requested window without changing the camera

Separate `-DPLD_ORBIT_WINDOW=ON` option. Prefer this to shortening
a resolve dispatch on a full-size recycled output: recycling relies on
a whole initial write (`cpp/graph/include/palladion/graph/exec.h:411–422`).
Use the **graph grid** for local products and **own texture extents**
for the full-size attachments (`cpp/graph/src/instance.cpp:1000–1018,
1777–1778`). Test only the guarded Strips edit. Do not lower a fresh
176×296 camera, shrink the viewport, publish a partial image, or shift
clip-space positions. Different implementation IDs name the parent and
origin. The original full oracle and both clipped controls stay intact.

* [window.inc](window.inc) keeps 1920×1080 preparation, hardware
  viewport, four multisample attachments, absolute scissor, depth
  plane, card sampling and MSAA tests. The graph now owns a complete
  176×296 raster. Its pool sizer comes from the pinned view source
  with the camera check against the parent, and the render estimates
  still include all target pixels. All other per-pixel sizing, including
  the largest tail's borrowed scratch limit, uses the local extent.
* [window.py](window.py) generates private copies through the original
  binder. Step size.xy, size.z and band.y retain their meanings.
  Size.w, band.x and band.zw name local width, height and origin.
  At buildWrite translate only the cell of the requested count and
  head exchange. The stored depth still uses the absolute pixel centre.
  Both resolve paths index local lists and local output; only the three
  reads of opaque draw, colour and depth add the origin back. Tickets,
  queue offset after max(2wh,20480) words, Y10 including sample records,
  opening IDs, donor replay, fold and packing all use local coordinates.
  No change to layer sorting or transfer arithmetic is intended.
* [window_check.inc](window_check.inc) checks actual slot sizes, all
  view cuts and fold extents. The trace layout test also requests the
  step stream alone from each actual CPU callback and checks its bytes.
  `CompareWithFull` adds both local suppliers, with and without linear
  bits. Compare to the same Strips donor, including the six accepted pool
  counts per pose, and to the independent full fresh crop. Require a
  real tail. `WindowOnly` isolates the lean no-donor arm.

Per full attempt this targets **416,768 instead of 16,588,800 pixel
visits each** for shallow resolve and composition. The 64-byte fold
slot is 3,334,144 instead of 132,710,400 B; the fixed two list planes
are 416,768 instead of 16,588,800 B per view before queue storage.
No discount for applied geometry, full attachment clears, full
preparation or CPU certification. Fewer default nodes per attempt
may mean **more retries**. Compare the recorded attempts, peak charge
and consumed bytes, not just the successful dispatch shape. No window
build, shader, trace, parity or timing result yet.
