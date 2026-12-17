# Item 6: further figures from what the run kept (M1 for V10 and C3, 2026-12-17)

Computed by `fp6_extra.py` on eng2 from the kept site table, samples and byte model; the raw fp.jsonl was already
deleted, so nothing here reads it. Counts are measured (census mirror); byte figures are fitted, emitter at 872d3d50a,
each named by its baseline. The README's item 6 section states the conclusions; this page is the computed output.

Model checks in section 4: 106 flagged, all at 2 sites with NaN/inf points; the 6 samples are exact with NaN counted
equal; the other 100 are unmeasured, same evident cause (`become_diff.compare` used `allclose`/`array_equal` without
`equal_nan`).

## 1-2. Path node marginal bytes (fitted, emitter 872d3d50a; a site's first node by (a), the rest by (b))
- per scene p99, raw key: 53,818,044 bytes, `c2-2-proof-d2-white-holes-d1-762584d9-20261103-072027-fcc1|S16_Telescope.py|S16_Telescope`; dominating site `ar S16_Telescope.py:95` 53,766,672 bytes (99.9%), 80,730 entries, 2,583,360 CE points, 238 calls; sites in the scene 2 (of 1,710 scenes with a site)
- per scene max, raw key: 177,082,847 bytes, `linalg-u2c03-basis|repair/scenes.py|S14_Payoff`; dominating site `ar repair/scenes.py:1392` 88,541,424 bytes (50.0%), 189,145 entries, 3,023,967 CE points, 182 calls; sites in the scene 2 (of 1,710 scenes with a site)
- per site max, raw key: 160,447,904 bytes, `ap2-u14c02-boundaries-polarization-em-waves|repair/scenes.py|S11_WhatWiggles` site `ar repair/scenes.py:955`, 82,012 entries, 11,187,512 CE points, 1,348 calls
- per scene p99, translation key: 27,145,105 bytes, `calcab-u8c06-washer-method|scenes.py|S01_Hook`; dominating site `ar scenes.py:85` 17,569,671 bytes (64.7%), 37,520 entries, 600,320 CE points, 175 calls; sites in the scene 2 (of 1,710 scenes with a site)
- per scene max, translation key: 175,377,856 bytes, `linalg-u2c03-basis|repair/scenes.py|S14_Payoff`; dominating site `ar repair/scenes.py:1392` 87,704,912 bytes (50.0%), 187,252 entries, 2,997,718 CE points, 182 calls; sites in the scene 2 (of 1,710 scenes with a site)
- per site max, translation key: 118,861,370 bytes, `ap2-u14c02-boundaries-polarization-em-waves|repair/scenes.py|S11_WhatWiggles` site `ar repair/scenes.py:955`, 14,807 entries, 9,293,628 CE points, 1,348 calls

## 5. Distinct member entries per site (median / p90 / max), measured (census mirror)
- raw: 302 / 2,835 / 189,145; family entries 177 / 763 / 11,366
- float32: 294 / 2,630 / 189,145; family entries 170 / 721 / 11,366
- translation: 71 / 984 / 187,252; family entries 71 / 493 / 6,825
- similarity: 44 / 522 / 187,335; family entries 55 / 396 / 7,483

## 3. What the site table can say about scenes and sites
- scenes with any site 1,710 [2,381]; with an always_redraw site 1,710 [2,381]; with an author become-in-updater site 31 [54]; with only author sites 0 [0]
- picked 1,928 [2,614]; with a fingerprint line 1,926 [2,611]; with a line but no become at any attributed site 216 [230]; site scenes outside the pick: 0
- sites: always_redraw 5,688, author become-in-updater 40

## 4. The failing model checks (the kept samples: up to 3 a site)
- `c2-2-proof-d2-white-holes-d0-fbb87060-20261102-091950-85a8|S20_PileUp.py|S20_PileUp` site `ar S20_PileUp.py:103` (1172 calls) call 101 frame 750 kind a: member 0 ParametricFunction of 324 points; equal with NaN as equal: True; NaN at the same places: True; NaN coordinates 8 (rows [316, 317, 318, 319, 320, 321, 322, 323]), infinite 0, infinities at the same places True; max finite |diff| 0 units (0 px)
- `c2-2-proof-d2-white-holes-d0-fbb87060-20261102-091950-85a8|S20_PileUp.py|S20_PileUp` site `ar S20_PileUp.py:103` (1172 calls) call 106 frame 755 kind a: member 0 ParametricFunction of 320 points; equal with NaN as equal: True; NaN at the same places: True; NaN coordinates 4 (rows [316, 317, 318, 319]), infinite 0, infinities at the same places True; max finite |diff| 0 units (0 px)
- `c2-2-proof-d2-white-holes-d0-fbb87060-20261102-091950-85a8|S20_PileUp.py|S20_PileUp` site `ar S20_PileUp.py:103` (1172 calls) call 107 frame 756 kind a: member 0 ParametricFunction of 320 points; equal with NaN as equal: True; NaN at the same places: True; NaN coordinates 4 (rows [316, 317, 318, 319]), infinite 0, infinities at the same places True; max finite |diff| 0 units (0 px)
- `ap2-u13c03-lenses|scenes.py|S06_ObjectApproaches` site `ar scenes.py:509` (609 calls) call 458 frame 595 kind b: member 3 VMobject of 8 points; equal with NaN as equal: True; NaN at the same places: True; NaN coordinates 1 (rows [4]), infinite 3, infinities at the same places True; max finite |diff| 0 units (0 px)
- `ap2-u13c03-lenses|scenes.py|S06_ObjectApproaches` site `ar scenes.py:509` (609 calls) call 459 frame 596 kind b: member 3 VMobject of 8 points; equal with NaN as equal: True; NaN at the same places: True; NaN coordinates 1 (rows [4]), infinite 3, infinities at the same places True; max finite |diff| 0 units (0 px)
- `ap2-u13c03-lenses|scenes.py|S06_ObjectApproaches` site `ar scenes.py:509` (609 calls) call 460 frame 597 kind b: member 3 VMobject of 8 points; equal with NaN as equal: True; NaN at the same places: True; NaN coordinates 1 (rows [4]), infinite 3, infinities at the same places True; max finite |diff| 0 units (0 px)

## 6. The growth lift's divergent corpus (float64 samples, the top 50 sites by calls)
- sites 50, scenes 45 [57], sampled calls 148 (3 a site at most, each with its receiver, output and result families), calls at those sites 413,006
- members per sampled call (receiver + output + result) 15 / 71 / 123; CE points per sampled call 272 / 2,272 / 3,992; float64 point bytes 2,642,256
- the revised (b)'s failing conditions in the samples: {'root pointedness': 52, 'family length': 79, 'member point count': 61}
