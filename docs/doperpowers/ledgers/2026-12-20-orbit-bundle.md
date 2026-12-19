# Native input for the labelled orbit file comparison

Use this to decide **whether the corrected 1080p frame can be handed
off as a tight 208,384-byte patch at all**, before comparing delivery
suppliers. Source only. The generated TU, CPU tests, device runs and
files have not been built or produced. No end-to-end result. The
4K mesh-only comparison stays independent.

## What crosses the boundary

The [driver](2026-12-20-orbit-bundle.inc) uses the default **120**-frame,
60 Hz W-3d workload, not a shorter replay. Its only revision is the
[paired sphere and label edit](2026-12-20-orbit-label.md) at 51.
One backend, validated hardware, 1920×1080, four samples × eight poses,
AgX, sRGB, pinned composite, whole fold, requested counts, Keep,
recycled views. Each arm starts with an empty capacity table.
The mesh store and shape cache are shared, not the resolved image.
Each 3D call uses the original moving cameras. The effective graph
preset key, description digest, arm, attempts, reservation and
submitted geometry go to the log. The two clipped implementations
have separate IDs. Nothing publishes them as full renders.

* The earlier test captured **320×180** overlay records; just changing
  the graph size would reject the replay. This target changes the
  shared extent, including capture, stream sizing and every replay.
  It renders the actual eight overlay sections once per position
  with the legacy Tier 0 pass on the matching adapter. It rejects
  a legacy 3D backdrop. Only the donor has the required empty-3D
  camera sentinel, zero exposure, zero environment and no lights
  (`cpp/ir/src/snapshot.cpp:200–256`). Direct screen paths use
  frame size, not that sentinel (`cpp/render/tier0/src/overlay.cpp:80–103`).
  Check direct placement, section hashes **and** entity ordinals
  across the snapshot round trip, and identical donor bytes from
  seed and edit at 51. Reuse the captured overlay for all arms.
* First run frame 51 alone. The CPU guard checks each arm's actual
  prepared geometry before graph instantiation. The old and fresh
  renders are Full. Strips retains the original indices of the five
  selected meshes, grid rows [192,512), columns [0,128); Scissor
  submits all meshes. Both clip opaque and build only, keep the
  full viewport and submit **all glyphs**, restoring uses 2…4 and
  pipeline 2 of `cpp/render/view3d/src/view.cpp:447–453`. Each
  successful pose costs 325 vs 14 draws, 223,296 vs 993,444 mesh
  triangles, plus two triangles per packed glyph. Retry bills include
  every attempt. Successful per-pose pool counts must agree between
  clipped arms, with fewer links than Full. A native mismatch or
  refusal rejects this comparison; no general failure policy follows.
* Gather from the Strips readback **before splicing and before the
  fresh oracle runs**. Row y=632…927 begins at byte 7680y+5184,
  length 704. No channel conversion, left padding or metadata.
  Require both composites with the old exterior to equal fresh
  linear bits, packed RGBA and opening entities. Require changed
  RGBA and deliberately restore the stale label band [632,704):
  that must break linear and packed parity.
* The optional whole comparison uses those results for position 51.
  At each of the other 119 positions, two separate Full submissions
  must agree on all three planes. Require exactly one changed packed
  position. Stage three files in a **new** directory, close, verify
  lengths, reread every position against BLAKE3 of the original
  readback bytes, then rename. Only use a successful, non-skipped
  test with all three outputs and matching run log; a directory or
  partial rename alone is not a receipt. No replacement of an old
  bundle or automatic cleanup on failure.

## Pins and selectors for an assigned comparison

[Private CMake include](2026-12-20-orbit-bundle.cmake), [generator](2026-12-20-orbit-bundle.py),
driver and `2026-12-20-orbit-label.cpp` together beside each other.
Include the CMake file once after `pld-view3d-pixels` in an isolated
comparison at **e4960e866**. The generator checks the exact git blobs
for that pin's `pixels.cpp` and `tests/orbit4.h` and the 1b1a861f3
label test. It reuses those sources in the build directory only:
no mutation of the 4K target, no new shaders. Build target
`pld-orbit-bundle`, excluded from the default build and test suite.
No host authority implied.

* CPU filters `OrbitLabel.*:OrbitLabelFiles.*`: both prepared supports,
  overlay donor round-trip and a coordinate-coded gather check.
* Native validation filter `OrbitLabelNative.Preflight`: four graph
  renders plus one overlay donor, no files. The alternative
  `OrbitLabelNative.DISABLED_Delivery` with disabled tests explicitly
  enabled **includes** this preflight. Select only that test for a
  whole pass. It requires `PLD_ORBIT_BUNDLE` naming a new absolute
  directory on the assigned scratch volume.
* Consumer at **280755395**: `orbit_inverse.c --revision OLD.rgba
  FRESH.rgba REGIONAL.rgba`, passing absolute paths from that bundle
  to a separate empty codec scratch directory. The first two files
  are 995,328,000 B each, sequential top-first tight RGBA8; the
  third is only the 176×296 edit. Keep the verified files immutable.
  The delivery peer owns the closed-file and wrong-history checks.
  No codec or publication step runs in this producer.

The full producer comparison alone stages **1,990,864,384 B** and
reads that much back from disk. Before retries, 242 native graph
readbacks of 24 B/pixel account for **12,043,468,800 B**, including
linear and picks. Each overlay capture copies another 273,715,200 B
of step records and opening IDs, apart from the legacy frame read,
CPU vectors and graph uploads. The small patch is a **file boundary**,
not a smaller device readback. Do not use this comparison as a speed
row or add its elapsed time to the private codec differential.
