# W3d mesh backdrop at the small overlay changes

Private CPU cross-check only. The 320×180 overlay census at
`9af172a26:cpp/render/frame/tests/frame_test.cpp` supplied these 32
sites with maximum absolute change ≤1/255 in a changing record.
This [probe](backdrop.cpp) uses the existing [shot model](../2026-12-17-shot-ggx/README.md)
at `e741e14c7`, modes `build backdrop` then `backdrop`. No replay of the
overlay, coverage weighting by the overlay, class split or final pixel.

Both rows y=173,174, zero-based:

- f=7+9i, x=25+23i, i=0…12, steps 4→5;
- f=22+36i, x=64+92i, i=0…2, steps 2→3.

The W3d source blob is the same on both pins
(`55da1ea0c2c92259df459bdbf7563c612a9e3ca3`). Use all eight left-end
poses at (f+k/16)/60 seconds and the four standard positions in
eighths of a pixel: (3,1), (7,3), (1,5), (5,7). One perspective ray
at each position. Sort by depth and retain contributions through
the first opaque hit. Shade covered faces at pixel centre and, as
a control, at actual lane hits using direct ray/triangle intersection.
The direct test shares scene and candidate collection. All 13 mesh
draws, no cards. Float vertices, double camera, interpolation, GGX,
opacity accumulation and AgX; no native rasterization, half packing
or native depth-tie model.

[Rows](backdrop.txt) list the first lane's signed draw IDs (negative
for back faces) and its backdrop RGB in continuous 0–255 sRGB codes.
For each site compare all pairs within those 32 rays (`any`), pairs
in the named transition at the same lane (`boundary`) and all pairs
across those two times including different lanes (`across`). The
six slash-separated entries are maximum absolute channel difference
in premultiplied scene light, opacity difference, continuous code
difference, rounded byte difference, control continuous code difference,
and any change in ordered draw/facing. `space` and `time` are continuous
code differences at fixed time or fixed lane, respectively. The last
row takes maxima **within** sites, not between different pixels.

## What the rays saw

**All 1,024 rays hit just draw 1, the opaque floor** (roughness .90).
No sampled stack or opacity change. All four lane values at a pose
agree to <2e−13 code with centre shading. This is not an absence of
camera travel: the changing view vector produces a small GGX drift.

* Across each whole exposure and all lanes, the largest range over
  the 32 sites is **.01311 code**, or 4.99e−5 in scene light, at
  f115 (301,173). One site's independently rounded backdrop changed
  a byte by one somewhere in its shutter: f106 (278,174), opening
  green 126.500586. It did not do so at the specified transition.
* For **just the indicated step pairs**, even allowing different
  lanes on the two sides, the largest range is .001875 code at
  f115 (301,173) for 4→5 and .001826 at f22 (64,173) for 2→3.
  No rounded backdrop bytes changed there.
* Direct lane-hit shading instead of centre shading gives a maximum
  .02052 code range over any site and <.01036 across the indicated
  pairs allowing different lanes. The largest centre-to-point
  discrepancy on the same ray is .00468. Both intersections agreed
  on every triangle, depth within 1.13e−13, normal within 1.12e−16;
  256 candidate collections and 3,164 triangle tests per method.

There is no large mesh lighting or coverage event here to accompany
the small overlay changes. This is **not** a bound on final pixels:
cards and native precision are absent, and the backdrop codes above
are per ray, not what a temporal tone map or overlay composite returns.
