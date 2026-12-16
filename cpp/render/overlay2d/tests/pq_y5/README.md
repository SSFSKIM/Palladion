# Private Y5 producer trial — base only

Is a shared dense 64×4 Hybrid64 overlay plus one frame-local compact strip
bitwise equal to fresh on this device? This is the raw-record gate, not
delivery or a performance run. No registration, key change, CI job or
default outside this diagnostic. Base `112eacf540aac56c8856cd983e91904d9a49cd16`;
wire and prior CPU counts at `2c38c9eb6` in
`docs/doperpowers/ledgers/2026-12-16-incremental-animation/transport.md`.

## Run

From the root of a private synced checkout inside `tools/env`, only during
the booking for that executor. The build script opts into the new target
through a project include in that checkout's release cache. Use a separate
checkout from production or other tests. No scene, blob, daemon, third-party
reference or other probe required. The install is the normal lock of this
pin; lavapipe additionally needs the cpu-vulkan extra. No unvalidated arm.

```bash
set -eu
d=cpp/render/overlay2d/tests/pq_y5
mkdir -p build
export PALLADION_RUNTIME_DIR="$(mktemp -d "$PWD/build/pq-rt.XXXXXX")"
bash "$d/check.sh" build                 # default PQ_BUILD_JOBS=4; honors PALLADION_BUILD_LOAD
bash "$d/check.sh" cpu
bash "$d/check.sh" trace-vulkan
bash "$d/check.sh" trace-apple
# Inside a named device booking only; select ONE of metal / vulkan / lavapipe.
bash "$d/check.sh" "$executor" "$PALLADION_RUNTIME_DIR/artifacts"
```

The test uses the existing battery runner, guard, shader generator,
production resolve pipelines, plan fragment, cost/cut logic and CPU strip
builder. One filter, no timing. The 451×49 procedural fixture is deliberately
ragged; no input upload beyond the checkout. Expect one completed
`PqOverlay.Device`, zero validation errors and on a kernel executor:
`checked 1060752 raw Y5 words, 7 patches, 11 clears`. A trace executor
checks recording and lifecycle only, not shader output. The first Linux
hand run passed CPU and both traces, then validated single-process lavapipe
(Mesa 25.3.6 LLVM 20.1.8, 2026-12-16 14:19:52 UTC), with that exact
word count. This is not Metal or physical Vulkan validation.

## What it exercises

* `plan.h` makes one conservative decision from valid, immutable display
  lists at fixed pattern and tolerance. A camera/global change declines
  before scanning. Other refusals include ID demand, zero-alpha crossing,
  an exhausted overlap budget or a strip taller than the device permits.
  The full picking path is outside this harness. No ID reuse.
* Paint changes gather the compact set of tiles referencing affected
  active slots and bind current paints. For geometry, include old and new
  bounds and all intersecting draws in original order. Unchanged controls
  can affect the tile's edge classification. Only here the old supports
  are recomputed and CPU strip headers still span the grid. See the
  CPU ledger's geometry proof for the coordinate guard.
* `runner.cpp` has a private immutable dense source and one shared graph
  product under the device derived budget. The strip has a separate
  Frame kind, byte form and explicit output extent before sizing.
  Its directory lives in the gather's own Stream slot. An override of
  tile t is stored at row 4k of a 64-wide strip. k is the number of
  earlier set bits, computed from one mask and prefix count per 32 tiles.
  Never lend a prior patch to a new position. Even zero-command overrides
  carry a transparent record. No retained recipe.
* Warm requests assert a shared read, no dense work, and exactly one
  override producer and one gather when needed. A deliberately insufficient
  reservation leaves an empty, unreadable publication; retry publishes
  again. Eviction forces republication. Moves straddle bit 31 and cropped
  edges, reverse order, return to base, leave the frame and expose old
  locations. The test also changes paint, opacity and camera.
* A second full build and dense CPU resolve check every pixel's RGBA,
  four point alphas and winning draw position. On device the reference is
  a forced fresh dense producer under a separate Keep resolver and direct
  copy into readback; the patch path runs `gather.slang` and compares
  every raw word including all four sample alphas. The test requires the
  oracle itself to change in both word pairs. The diagnostic readback
  and synchronous waits are not the intended final consumer.

Boundaries: no footage claims, arbitrary scene clips/filters, production
key changes, output fusion, payback estimate, or population of a pick
plane. If a native arm differs, preserve the first error and executor
report, not a retry into a pass.
