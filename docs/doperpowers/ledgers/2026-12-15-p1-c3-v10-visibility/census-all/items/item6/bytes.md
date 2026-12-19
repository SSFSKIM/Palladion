## Bytes (fitted from each site's totals by the emitter's refits)

Emitter: python/palladion and cpp/ir archived from origin/main 872d3d50a6e22505c8aa800b9dfabfdac5ef9ea4. Each refit is fixed + per CE point, least squares over all 1,205 distinct sampled entries.

**Budget fit (b), Path node marginal bytes with the paint and provenance line already in the scene: 270.53 + 12.3585/CE point** (relative error median 0.56%, p90 4.06%, max 6.51%). Its error tail, the 89 entries above its p90, is the container's 64-byte alignment, not the slope: 50 have PathData resource bytes an exact multiple of 64 (no padding; residual -32 bytes) and 39 sit 8 to 16 bytes past a boundary (residual +16 to +64); by CE points 16 points 50, 12 points 28, 32 points 6, 56 points 3, 92 points 2.

(a) first use, Path node marginal bytes where the paint or provenance line is new in the scene: 601.07 + 12.3127/CE point (median 0.36%, p90 0.78%, max 2.23%), that is (b) plus a per-scene term of 330.5 bytes, paid once per scene for each new paint or provenance line (11.0% of the sampled distinct entries, 132 of 1205). A site's Path node marginal bytes below count its first node as first use and the rest by (b).

PathData resource bytes (the path's resource alone): 57.07 + 12.3127/CE point (median 1.53%, p90 2.23%, max 3.79%).

| per site (median / p90 / max) | raw | float32 | translation | similarity |
|---|---|---|---|---|
| PathData resource bytes | 121,791 / 1,549,574 / 142,428,904 | 116,712 / 1,451,575 / 120,366,491 | 22,221 / 430,191 / 115,274,689 | 16,690 / 336,052 / 54,922,005 |
| Path node marginal bytes | 211,816 / 2,280,074 / 160,447,904 | 202,548 / 2,073,266 / 133,244,336 | 47,568 / 779,857 / 118,861,370 | 28,895 / 528,512 / 87,760,586 |

| per scene (median / p90 / max) | raw | float32 | translation | similarity |
|---|---|---|---|---|
| PathData resource bytes | 739,276 / 6,184,846 / 163,845,304 | 681,975 / 5,738,023 / 120,366,491 | 158,034 / 2,354,432 / 115,274,689 | 127,072 / 2,182,919 / 95,266,359 |
| Path node marginal bytes | 1,155,909 / 9,027,619 / 177,082,847 | 1,110,496 / 8,356,620 / 177,082,847 | 296,382 / 3,538,543 / 175,377,856 | 195,111 / 2,782,524 / 175,517,841 |

Totals over all sites: PathData resource bytes raw 5,375,877,152, float32 4,646,959,494, translation 2,480,442,331, similarity 2,110,151,477; Path node marginal bytes raw 7,446,024,809, float32 6,478,277,024, translation 3,239,646,925, similarity 2,614,889,475.

Container overhead of one PathData resource per distinct entry (raw key; the 48-byte table entry and the padding to 64), estimated from each site's mean entry: per site median 19.5%, p90 39.6%; weighted per entry median 19.5%, p90 39.6%. Measured exactly on the sampled entries: per entry median 15.8%, p90 40.9%; per site median 10.8%, p90 40.2%. Anchors (CE curves) per sampled entry: median 5, p10 1, p90 26, max 81. Packed counterfactual on the sampled sites (one resource a site, an 8-byte offset per entry): packed over per-entry container bytes, median 0.925, p90 0.977; totals 685,376 against 757,744. Distinct content hashes per site are the distinct raw member entries above (one per distinct entry).

Share of first-use nodes among the sampled distinct entries (paint or provenance new in the scene): 11.0% (132 of 1205).
