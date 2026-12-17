# Indexed meshes: isolated comparison

The private control combines the frozen view, the loop's residency
interface and N2's indexed draw form. The default still pulls a uint32
from the same packed suffix. The alternate registration declares
`kPassIndexPinned` for the opaque and transparent mesh passes; its
vertex ID **is** that uint32. No first vertex offset, primitive
restart, sorting, remapping, instancing, or card change. This is a
test-store client, not the real loop's allocation or eviction policy.

## What a pass means

- Mesh tests: the same resource requested with the two capabilities
  gets distinct allocations with identical bytes. Index limits apply
  even on a hit, using packed corners for flat shading. The wrong
  fetch mode refuses before a recording.
- Record tests: 13 mesh draws and one glyph batch per view. Check all
  104 indexed draws on the first attempt, then 65 after a cut at step
  three with stored views or 104 after restarting the recycled fold.
  Pins belong to the recording issuing each draw. Test the opening
  pick separately from the lifetime of a carried view.
- `ViewControlTrace.IndexedMeshes`: alternate fetches on one store on
  both trace device classes. Compare work, initial reservation and the
  failed view's reported node demand and retry reservation within each
  pair. Both link-count policies use the same cut. No shader executes.
- `ViewControl.IndexedMeshes`: the **separate** hardware-only selector
  `check.sh BIN OUT indexed` requires validated kernels and exact
  display-linear words, RGBA8 and entity IDs on the moving shot, not
  a visual tolerance. No claim about throughput follows even on a pass.

Acceptance for promotion still needs actual hardware parity, then
a separately controlled finished-frame comparison. A vertex reuse
model alone cannot choose a default. Keep both schedules in contention.
