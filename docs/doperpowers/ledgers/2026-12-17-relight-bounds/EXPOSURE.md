# Exposure and light power: when a second view cannot identify an edit

**SCALE1** [private CPU probe](exposure.h) `83c29d6d0`, modes
`build exposure` then `exposure`. Distinct from the [fixed camera
calibration problem](FIT.md). No selection experiment. Keep the
well-separated FIT1 pair, f51 object poses, sampled 320×180 rows,
eight left endpoints and four spatial lanes. Freeze every set on the
opening view before constructing the reverse camera 120 frames away.
These are exact consistency checks in a **finite diagnostic**. A match
doesn't certify intent, identify a unique physical rig or approve a
result. A mismatch rejects that hypothesis for these inputs only.

## Where the scale enters

At this pin, `cpp/render/tier1/src/tier1.cpp` lines 1162, 1228–1240
and 1259–1266 compute g = 1/(1.2 × 2^EV100) and multiply the environment,
directional colour × illuminance and emission by g. They do **not**
multiply background or base colour by g. The view transform works on
already exposed scene light. The common lighting scale disappears
*before* half storage and compositing:

    (EV, key, fill, sky, emission)
    → (EV + k, 2^k key, 2^k fill, 2^k sky, 2^k emission).

For fixed material, geometry and exposure-independent visibility, all
four pre-exposed inputs are identical. Neither more poses nor a new
camera with that same scale ambiguity can distinguish the two rigs.
Even pre-view scene-linear S in this renderer has already lost
the scale. A radiometric measurement *before* applying g would be
a different observation. Multiplying only the two lamps is **not**
this symmetry in W3d, which also has a sky and a luminous sphere.

Use EV100 = 0 for the target and try each coordinate in {−1,0,+1},
where the four source coordinates denote log2 multipliers about
(3.3, .45, W3d sky, W3d sphere). This makes 243 joint hypotheses,
not an assumption that the lamps or other sources scale together.
Use float32 snapshot values and pre-exposed float32 inputs after
double multiplication. Integer EV steps avoid mistaking rounding of
a noninteger EV for an absolute measurement. Separately repeat the
doubling comparison at the W3d nominal EV of −log2(1.2), rounding
each EV independently. No tolerance used to manufacture a symmetry.

The fixed per-hit terms are two GGX weights, the environment response
and membership in the emissive draw. Recompute the exposed base and
both ordered light additions for each hypothesis. Keep the ordinary
half4 packing, lane order, shutter fold, AgX and sRGB diagnostic.
Track exact agreement both in S and on RGB8, skipping a hypothesis
only when rejected under all remaining observation masks. A known
source fixes its coordinate to zero. For **known but withheld**
emission, remove all target pixels containing any fragment of the
sphere. This masks observations, not the emitter in the render.

## Calibration controls

An auxiliary constant opaque patch models one separate fully covered
pixel, not an extra mesh in the W3d hit list. Upper and lower EVs
are tested through the appropriate pack and view, including clipping.

- **Display-referred .18 grey:** `cpp/eval/src/frame_snapshot.cpp`
  lines 854–859 clear emission. `shaders/tier1/tier1_geometry.slang`
  lines 100–104 use premultiplied base colour without lighting.
  `tier1_list.slang` lines 48–69 direct it to O, not S or W. Here
  O is the rounded grey, W=0. Encode it without tone mapping. This
  patch can check display processing but has no camera gain signal.
- **Known scene emission .18 or 1024:** a black metal patch with the
  lamps behind it, no environment response, emission only. Here S
  contains the rounded exposed radiance, W=1, O=0. Apply the scene
  view. The high value tests saturation *in the view*, not overflow
  of the scene half. Only a distinguishable measurement can help.

On the reverse, replay each surviving physical assignment. Compare
carrying its fitted EV with the rig against setting EV to a separately
known zero for the new camera. Neither comparison supplies an extra
observation to the original fit. Count pixels with nonzero byte range
across the set and report the largest continuous 0–255 channel range.

## Results

[Run output](exposure.txt). The two observations (scene S and displayed
RGB8) each leave exactly **three** matches on the full first view:
all five coordinates −1, all zero, all +1. These are the same
pre-exposed input, not a numerical accident of the fit. Doubling every
source with EV +1 preserved every packed fragment on both captures,
including the repeat at nominal W3d EV for these inputs. By contrast,
doubling only the lamps with EV +1 changed all 4,413 opening pixels
and 4,311 of 4,312 reverse pixels. Environment and emission are not
free constants *after* exposure when EV changes.

| additional knowledge or measurement | matching RGB8 hypotheses on f51 |
|---|---:|
| none | 3 |
| known camera EV, or known sky level | 1 |
| known sphere emission, visible | 1 |
| known sphere emission, its 69 supported pixels withheld | 3 |
| independent display-referred grey | 3 |
| known .18 scene emission patch | 1 |
| known 1024 scene emission patch | 3 |

Withheld support also leaves three matches in S. The three known
mid-emission red codes before rounding are 151.39, 119.19 and 87.35
at EV −1,0,+1 respectively. The display patch is 117.66 throughout:
exposure never reached it. The bright scene patch *did* see exposure,
with S red 1707, 853.5 and 426.75. The diagnostic view maps all three
to 250.57. This patch can distinguish scale before the film but not in
RGB8. Distinguish a missing gain signal from a saturated observation.

**Blind cut.** Keeping the three unanchored rigs with their respective
EVs produces zero spread on f171. Locking that camera to EV 0 instead
makes the same physical alternatives disagree by >1 code on **all
4,312** sampled active pixels, maximum range 65.77. With known sphere
emission withheld at fit time, even carrying EV forward leaves 24
pixels differing by >1 on the cut, peak range 52.62. These are all
24 pixels with sphere support. The sphere doesn't illuminate other
objects in this direct-light model. In a transport model with indirect
emission those pixels would not bound its support.

The training capture cost 2,009,775 candidate faces, 229,615 hits and
316,166 references. After 459,230 cosine tests (415,737 lit) the joint
consistency check used 44,367 packed pixel evaluations including
targets and 3,169,235 lane-reference visits. The reverse capture cost
2,018,589 faces, 224,822 hits and 303,863 references. Each three-way
range check there used another 449,644 cosine tests, 911,589 reference
visits and 12,936 pixel evaluations. Separate symmetry controls are
itemized under `verify`. These are work counts, not timings.

**Decision:** retain camera calibration or a known, visible, unsaturated
scene-referred anchor if the task requires physical intensities. A
display patch, additional matched angles or a tiny residual cannot
replace it. Without one, report the common-scale ambiguity and state
which exposure will travel across the cut. These controls use the
private CPU lighting arithmetic and the diagnostic AgX transform,
not a native rendering or a policy change.
