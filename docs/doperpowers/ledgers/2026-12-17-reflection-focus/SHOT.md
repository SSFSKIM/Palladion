# Does pupil-dependent shading matter on W3d?

**FOCUS2**: apply [the lens convention](README.md) to the existing
[W3d GGX crop](../2026-12-17-shot-ggx/README.md) rather than a sharp
diagnostic material. CPU [probe](shot.cpp), `af3663368`, modes
`build shot` then `shot`. [Output](shot.txt). No cards or overlays,
float vertices, double projection and shading. All 13 mesh draws,
original roughness (.35–.90), sun and motion. Eight existing shutter
times starting at frame 17, left endpoints over half a frame.
The lens is an experiment; no corresponding renderer option assumed.

At 1920×1080 take every fourth pixel in each axis of the original
192×144 torus crop from (768,336), at pixel centres only. Lens radius
.025 m, focus at 2 m to induce large blur, or on the shot target
at √60.25 m. Keep the same 64 golden-angle pupil points at every
pose. For each pupil origin o, translate the camera and every relative
mesh origin and project toward that pixel's original focus point.
Collect BVH candidates in the translated camera at the new ray's
projected pixel. The camera basis is parallel to the original, **not**
rotated to look at the target. Sort actual hits, accumulate through
the first opaque surface and average premultiplied light and alpha
over all points and poses before applying the film.

- **Fresh** uses the true direction to this pupil point, common to
  the whole ray. **Eye only** replaces that view vector by the one
  from each hit to the pinhole, retaining the exact same hit, normal,
  facing, mask and weight, even when no pinhole ray could see it.
  This isolates a shading error; it is **not** an implemented cache.
- **No lens** uses just the eight pinhole rays, including their actual
  intersections. Its error includes differences in which surfaces
  are hit, normals, view directions and compositing, not just occlusion.
- **Same stack** requires the ordered visible list of draw IDs and
  facing to agree with the centre ray for all tested pupil points
  of each pose. This does not require the same triangle or normal,
  nor agreement between different times.

## Results

Maximum sampled circle-of-confusion radii 16.03 and 1.64 pixels,
respectively, at f = 1483.64 px. Eye-only is a small component on
this shot. Count a pixel as changed when any RGB8 component changes;
the other errors are continuous 0–255 codes across all three channels.

| F (m) | arm | RMS | peak | changed / 1728 | >1 rounded |
|---:|---|---:|---:|---:|---:|
| 2 | eye only | .0462 | .259 | 113 | 0 |
| 2 | no lens | 12.484 | 87.468 | 1684 | 1462 |
| 7.762 | eye only | .0047 | .063 | 8 | 0 |
| 7.762 | no lens | 1.057 | 24.005 | 193 | 81 |

At F = 2, 580 sites retained the same stack, including the peak
eye-only miss at (820,384). At F = 7.762, 1,526 retained it; their
peak eye-only miss was .026. The maximum change in unit view direction
was <.0043 on either screen. Before averaging, individual ray colours
could differ by .849 and .788, respectively. Both no-lens peaks hit
(780,364). These points sample one crop, not full-frame bounds.

### Is the small residual an integration artefact?

Per focus case take eight sites each ranked by eye-only, no-lens
and maximum single-ray eye-only error plus eight by a fixed hash.
Reject sites within four pixels on both axes of any previous pick.
Recheck all 32 with direct ray/triangle intersection instead of
projective interpolation and 64, 377 and 1,597 pupil points per time.
On these sites the two intersections agreed within 3.1e−12 codes
at equal 64 points. At zero aperture the two eye calculations agreed
within 2e−12 on all pinhole controls. Both intersections share
candidate collection, sorting and film.

At 1,597 points, eye-only peaks .261 / .056, no-lens 87.94 / 23.56.
The dense **fresh outputs** still differ by up to .396 / .307 from
377 points; these are not converged full-image colours. But the
corresponding change in the **paired signed eye-only difference** is
at most .00154 / .00075, including .00104 / .00056 or less at the
worst eye-only sites. This is the quantity needed to assign priority.
No independent refinement in time, no assertion of byte equivalence.

### Work and conclusion

Per focus the screen used 884,736 pupil rays against 13,824 pinhole
rays. At F = 2 the former tested 18,106,780 candidates and shaded
2,433,186 visible contributions per lighting arm, vs 282,343 tests
and 38,087 contributions for pinhole. At F = 7.762, 18,131,582 and
2,439,421 for the pupil. Audit adds 521,728 pupil and 768 pinhole
rays per focus. Both lighting arms share geometry work in this test.
Freezing the eye does **not** save those samples here: it actually
requires a view direction per hit rather than per ray. A pre-shaded
gather would still have to find all those surfaces, discover which
shading can be reused, and pay for representation and sampling.

**For this W3d crop prioritize where each pupil ray lands and what
it sees.** The sharp-reflection counterexample remains a separate
quality requirement for an experiment that claims to handle glossy
materials generally. This control does not justify rebuilding a
directional radiance field for W3d, nor does it justify dropping lens
visibility or changing existing render keys. No native timing.
