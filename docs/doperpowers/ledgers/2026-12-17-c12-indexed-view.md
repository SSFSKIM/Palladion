# Indexed mesh fetch: first native view comparison

**Keep indexed fetch for the paired performance comparison.** It matched
ordinary vertex pulling on the NVIDIA control. No speed ranking, Metal
result, public change or default follows.

Private branch `trial/n4-index-arm`, commit
`80a7c5245752d6da66b453ac3e1327e24b3c9067`. The integration runner
reported gate exit 0 for `build n4-view3d-indexed`, run
`20261217-033603-c12-s3-view-80a7c52-171677`. Device line:
“vulkan: device NVIDIA L4, driver NVIDIA 615.71.10, api Vulkan 1.4.351”.
One passing test, `ViewControl.IndexedMeshes`. The log did not print
a validation tag. At the tested pin, `cpp/render/view3d/tests/pixels.cpp`
lines 1502–1521 require the hardware executor, kernel execution, device
API validation and a clean error check. The separate logging change
`3b9d4e5f6` uses the test kit's device-reported tag for future runs.

W-3d frame 17 at 320×180, moving objects, fixed camera and card planes,
no screen overlay. Each of four pairs used the same device and test
store. Both granted and requested link counters were exercised. The
test compares all raw display-linear words, RGBA8 bytes and opening
entity IDs, work counts, initial reservation, forced node demand and
retry reservation **within** each fetch pair. A nonempty pick is required.

- Stored views: first fit, 87,524,608 B unit reservation, 92,180,736 B
  charge. Each first attempt drew eight views, 112 draws, 7,948,224
  triangles and streamed 515,964 B.
- Recycled views: the same first-attempt work, with an intentional node
  overflow at segment three, demand 174,222 records. Charge 49,189,120 B
  then 56,108,288 B on the clean replay. The stored and recycled cases
  differ in injected pressure; this is **not** a schedule comparison.

The opaque pool and forecast studies are on a separate branch. This run
did not test either change or the full frame loop's residency policy.
