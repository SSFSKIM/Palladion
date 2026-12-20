# One subpixel square in five path coordinate systems

**The normal support loses visible ink on Vulkan.** The path and
inverse draw transform cancel, giving the same square at five pixel
centres. The ordinary result varies from invisible to the correct
grey. Launching the original coverage shader from an expanded
card-plane rectangle makes all five agree on this affine witness.

Validated NVIDIA L4, driver 615.71.10. C12 operator's pass receipt
`20261220-043312-c12-s3-card-4d56408-1439`, head `4d56408ce`
(`af304ddb8` merged with `69178c77a`, tree `0ed5931af`).
At that pin, `cpp/render/view3d/tests/pixels.cpp:1542–1548`
passes a null trace to the native movers test. Lines 976–1007
assert every output byte and pick for both arms. The passing test
establishes the table by equality assertions, not a pixel dump.
The sample masks are separate predictions from the CPU fixture
in `tests/prepare_test.cpp:217–259`, not captured device invocations.

| Path basis | Predicted ordinary sample mask | Ordinary grey / ID | Plane grey / ID |
|---|---:|---:|---:|
| Identity | 0 | 0 / 0 | 96 / 42 |
| Double X | 9 | 69 / 43 | 96 / 43 |
| Double Y | 6 | 69 / 0 | 96 / 44 |
| Diagonal basis | 15 | 96 / 45 | 96 / 45 |
| X shear by 32 | 6 | 69 / 0 | 96 / 46 |

320×180, x = 152, 156, 160, 164, 168 at y = 90. Every alpha is
255; all other pixels black with ID zero. Square area (22/64)² =
121/1024. With white over black, sRGB encoding half and all that
area predicts 68.75 and 96.47 levels. A grey output does not itself
prove sample-zero eligibility.

The remedy here is **test-only**: post-transform hulls expanded by
one screen pixel via the inverse affine plane map, same curve
shading, separate implementation identity. It declines perspective,
animation, out-of-domain clipping and non-display material. No
inference of speed, Metal parity or general picking semantics.
