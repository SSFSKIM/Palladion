# Which moving edges warrant a different resolve?

**Keep the area-and-time correction as a selective CPU candidate.
Do not change the preset.** Correct coverage by visible lighting
region before film, not by object ID, and preserve the ordinary path
where a competitor can be in front. This matters even when every
ray agrees. These controls do not measure GPU time or demonstrate
whole-frame improvement.

## A moving bar, including its internal crease

W-3d mesh fixture, frames 50–52. Same opening plus seven later
samples at 2j/15 of the aperture; weights (1,2,…,2)/15. Compare
four spatial rays per pose with a signed area integral over moving
edges, including changes between faces. Shade the represented lit
regions at the existing j=4 pose, including floor uncovered between
sample times. The reference clips front triangles and integrates
light at 192 shutter midpoints. Errors below are in continuous RGB
levels on the 0–255 scale after film.

1. [Spatial control](2026-12-20-boundary-light.counts#L142),
   source `448966de6`: an isolated, scene-specific test admitted
   9,061 of 20,337 discovered 1080p pixel-frames. Fixed RMS 1.3603,
   reconstructing missing lighting at each pose .6546. At (652,1048)
   in frame 51 all 32 rays missed the top. But at (694,996) in frame
   52 the old spatial error partially cancelled a temporal error.
   Correcting space alone made it worse by 4.03 levels.
2. [Temporal control](2026-12-20-edge-time.counts), `425cd1295`:
   integrate the signed swept areas between matching edges, including
   the unsampled tail. On the same 9,061 sites, one light per active
   region plus swept areas reduced RMS .6579 → .1718. A coarse single
   diagonal lost (.8678); simply holding the tail left .6468.
3. [Visibility and lighting](2026-12-20-packet-time.counts#L191),
   `469cdf7db`: exclude other draws over whole pixel groups and the
   shutter using swept bounds before applying the correction. On
   19,376 admitted sites the same light budget left 34 pixels off by
   more than one rounded level; each lacked light for newly exposed
   floor. Paying for missing light eliminated those misses. Remaining
   adjacent-frame peaks were on **changes in eligibility**.
4. [Refine only refused groups](2026-12-20-refined-time.counts#L141),
   `cb090e2b7`: a masked second traversal gave the same decisions
   as per-pixel exclusion, using 20,050 bounding-box visits including
   the first traversal rather than 557,563. These are work counts;
   splitting, projection, edge integration and lighting are additional.
   At 1080p 19,492 of 20,337 sites passed. On this cohort fixed →
   corrected RMS **1.416 → .0456**, peak **24.595 → .2103**, pixels
   off by more than one rounded level **4,626 → 0**. On the original
   20,585 adjacent pairs peak fell 1.517 → 1.037. At 320 pixels wide
   on 738 original pairs it fell 7.346 → .368. Including newly
   auditable pairs changes the population. 84 attempted pairs at
   1080p and eight at 320 remain unscored. The residual peak at
   (649,1049) includes a pixel not cut at any of the eight instants.

The last figure is **not** a promise of perfect continuity. A boundary
can traverse a pixel entirely between poses. Opening visibility and
picking remain separate requirements. Rejecting an ambiguous group is
necessary; using a large group as the final rejection unit can itself
cause a flash.

## What transfers, and what fails

- [Changing contour identity](2026-12-20-sphere-transfer.counts),
  `396f3ce65`, three positive sites at width 320, not a census.
  Rebuild the contour and first moments at each pose. A quad switches
  the visible edge between j=2 and j=3; do not assume the bar's
  persistent correspondence. At frame 32 (181,148) four rays gave
  RGB (238,210,177); region centroids and the 192-pose reference both
  rounded to (242,217,185). At (173,138) both candidates still rounded
  green one level too high. At frame 31 (190,122) a wave was in front:
  reject rather than shade the ball.
- [Varying light](2026-12-20-region-light.counts), `9640db7b8`:
  identical anchor inputs can conceal a moving highlight. At 1080p
  the moving glossy test had 37.97 RMS with one shade. At the same
  eight poses, centre lighting recovered that motion but still missed
  1,613 sites by over one continuous level on a bevel. This is a
  **spatial** comparison at common times, not an M192 result.
- [Bevel integration](2026-12-20-bevel-light.counts), `b139f0d6c`:
  two samples following the normal variation reduced the 1080p peak
  from 10.50 to .452 at 54,944 top shades. But at width 320 that
  pair left a 14.14 peak. Integrating perspective-weighted sections
  along this one-dimensional normal field reached .0072 and .0161
  peaks at 221,856 and 21,612 top shades respectively. The choice
  depends on projected normal variation, not resolution alone. No
  general material selector follows from this fixture.
