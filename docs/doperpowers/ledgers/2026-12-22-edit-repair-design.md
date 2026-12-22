# Edit repair: redraw only what an edit changed

Draft for palladion-e4, then Palladion-advisor, then the owner. Nothing here is built into the product.

**Proposal.** When an author edits a shot and renders it again, start each expensive frame from the previous version's stored frame and redraw only the area the edit could have changed. The result must equal a full draw byte for byte. Start with 3D objects under an unchanged camera. Whatever the engine cannot bound is drawn in full, as today.

**Evidence.** One scene (W-3d, frame 317), one object's emission edited, 4K, 8 shutter steps, L4. Median ms to a finished frame in host memory:

| Area redrawn | 0.03% | 2% | 25% | 50% | object off-screen |
|---|---|---|---|---|---|
| Full draw | 203.5 | 204.0 | 206.1 | 189.6 | 206.2 |
| Repair | 36.7 | 38.6 | 54.0 | 85.4 | 15.5 |

This excludes loading the old frame from disk. About 15 ms of the small cases is a host copy that pin 5087c020d should remove (not run yet). #641 makes the full draw about 25% faster, so the comparison must be repeated with it.

## 1. Which edits qualify

The engine compares the two frame descriptions itself:

1. **Everything global must be equal:** camera, exposure, background, lights, environment, size, preset, render epoch, presence of a 3D view, and number of shutter steps. A request for entity ids is always a full draw.
2. **Match the draws** in order by content hash. What is left over on either side was changed, added, removed or reordered.
3. **Redraw** the union of the leftover draws' screen bounds, old and new, over every shutter step, rounded out to 16×16 tiles.

Outside that area both versions run the same draws in the same order on the same inputs. Depth ties compare order only, so renumbering is safe.

| Edit | First version |
|---|---|
| Colour or material of a mesh; a mesh moved, resized, re-animated, added or removed | Repaired |
| Text and drawings on cards in the 3D scene | Once the card producer states its bounds, including #635's wider support |
| 2D overlay over an expensive 3D frame | After N5: today a 2D draw can affect others anywhere in its four-row strip |
| Expression surfaces | Full draw until they have bounds |
| Camera, light, environment, preset | Full draw |
| Timing | A frame that only moved in time keeps its render key, so the cache already serves it. The rest follow the rows above |
| Anything in a 2D-only frame | Full draw: it is cheap enough that `auto` never caches it |

**Step count is a trap.** `build_today` uses one step when nothing moves. Summing eight equal steps can round differently from using one, so an edit that makes a still frame move is a full draw unless equality is proved. So far only an emission edit and moving the object out of view have been tested; the other mesh edits rest on the same argument.

## 2. Where the old frames come from

**The existing frame cache:** lossless RGBA8, verified on load, returned as a private copy that can be patched directly. The one new store is a small index: per shot, preset and position, the last render key, a hash of the globals, and about 32 bytes per draw. If anything is missing, draw in full. A **lossy master is never a source:** the result would differ, and errors would build up over edits.

| 30 s at 60 fps, 1,800 frames | 1080p | 4K |
|---|---|---|
| Uncompressed | 14.9 GB | 59.7 GB |
| Flat 2D, at K9's 30 KB a frame | about 54 MB | not measured |
| 3D shots | **to measure** | **to measure** |

Eviction belongs to C7. Until then this needs a disk cap: keep only a shot's latest version, and drop the frames that save the least draw time per byte first.

## 3. Where it plugs in

**In the frame loop, after a position is described and before anything is instantiated:** cache hit, else repair, else full draw. `auto` chooses by measured cost, in S15's unit, with the load included.

- **Keys:** the result is stored under the new frame's own render key. Repair enters no key.
- **Renderer:** the area is a request on the output, passed down through `input_region` and `needed`. N3 would have to grant `needed` to an output root; today only recycled products get it.
- **Encoder:** the patched frame is treated as a cache hit, so S15's conversion makes NV12 or the surface. A preview gains directly. A master re-encodes only its changed chunks, as C7 plans.
- **Failure:** patch only after the whole attempt fits and is known clean.
- **Setting:** `repair: auto | never`; the job record names each repaired frame and its source.

## 4. How wrong pixels are caught

1. **Before release, compare every frame.** An edit corpus covers each repaired row above on both backends, against full draws. Controls with bounds made too small must fail.
2. **On every repair, a guard ring.** Redraw 8 extra pixels around the area and compare them with the old frame. A mismatch means a full draw and a named error. This catches a bound that is slightly short, but not a separate stale patch such as a forgotten shadow.
3. **When idle, redraw a sample in full,** at least one frame per edit. A mismatch turns repair off for that process and removes every entry derived from a repaired one.

Thirty samples find a fault present in 10% of frames 96% of the time, but one in 1% of frames only 26% of the time. The corpus therefore carries most of the weight.

## 5. Future lighting

Each producer states how far a change can reach; no statement means a full draw, so new effects are safe by default.

- **Blur, bloom, depth of field:** grow the area by the largest radius.
- **Direct-light shadows:** add the old and new shadow bounds.
- **Reflections, unbounded occlusion, indirect light:** full draw.

More global lighting means fewer edits qualify, while each full draw costs more. Repair does not replace reuse inside the lighting.

## Before it goes to the owner

1. **Timing:** 5087c020d, then again with #641 in both arms.
2. **How often it helps, a CPU count.** Apply colour, position, size, text and timing edits to the examples, the owner's converted scenes, and 3D and mixed shots. Record per frame: cache hit (same or another position), repairable area (as a rectangle and as tiles), or full draw. **Weight by draw time,** since a count over mostly 2D scenes would look good and save nothing.
3. **Storage:** cache entry sizes and load times for 317, 321 and two flat 2D scenes at both sizes.

**Suggested bar:** build it if typical edits to 3D shots save at least a quarter of their draw time, loads included. It cannot enter the product before the loop's M3.

**The owner decides:** whether repaired frames may go into a final master (I recommend yes, once its sample has passed), and the disk cap per project.

**Sources:** loop plan S10 and S15, `today.cpp` (`build_today`), `regions/src/composite.cpp` (`tier0_rows`), `tier1_list.slang` (`inFront`) and `frame_cache.h`, all at 9bde7d1da; `2026-12-22-view3d-code-donor.md` at 5087c020d; gate run `20261222-005452-edit-pairs-8a9ec57`; `2026-12-05-p1-c1-k9-report.md`. The attachment point, donor choice and idle sampling are palladion-e4's (chat e810b5c8:2423).
