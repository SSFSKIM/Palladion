# Item 6: the redraw fingerprint run (a run of the mirror)

Scenes with a fingerprint line: 1,926 [2,611]; crashed or no line: 2. Sites: 5,728; redraw calls: 4,681,905; members hashed: 25,503,373; hook time: hashing 1,728 s, checks 1,041 s.

## Per scene (median / p90 / max)

| measure | raw | float32 | translation | similarity |
|---|---|---|---|---|
| distinct member entries | 1,049 / 11,136 / 378,290 | 1,015 / 9,980 / 378,290 | 363 / 3,779 / 374,456 | 201 / 1,974 / 374,665 |
| distinct family entries | 460 / 2,280 / 18,916 | 447 / 2,109 / 18,916 | 262 / 1,401 / 10,569 | 213 / 1,214 / 8,237 |
| CE points over the distinct entries | 34,688 / 412,864 / 13,267,628 | 32,616 / 388,780 / 9,505,632 | 7,008 / 152,128 / 9,293,628 | 6,144 / 138,204 / 6,623,524 |

Frames with a redraw: 509 / 1,444 / 4,670; redraw calls: 1,350 / 5,679 / 51,281; sites: 2 / 6 / 18; members per frame (each scene's median, then its max): 8 / 44 / 2,090, 27 / 146 / 4,180.

## Per site (median / p90 / max)

| measure | raw | float32 | translation | similarity |
|---|---|---|---|---|
| distinct member entries | 302 / 2,835 / 189,145 | 294 / 2,630 / 189,145 | 71 / 984 / 187,252 | 44 / 522 / 187,335 |
| distinct family entries | 177 / 763 / 11,366 | 170 / 721 / 11,366 | 71 / 493 / 6,825 | 55 / 396 / 7,483 |
| CE points over the distinct entries | 7,360 / 110,592 / 11,187,512 | 7,168 / 101,372 / 9,505,632 | 1,120 / 25,684 / 9,293,628 | 1,056 / 22,896 / 4,452,000 |

Calls a site: 557 / 1,625 / 45,213; frames a site: 494 / 1,397 / 4,670; members a call (each site's median): 2 / 14 / 1,045.

Totals over all scenes: entries raw 9,605,068, float32 8,497,817, translation 3,508,061, similarity 2,321,229; CE points over the distinct entries raw 392,092,386, float32 338,024,079, translation 185,193,929, similarity 160,621,061.

## Entries against frames, the top 50 scenes by raw entries

| scene | fps | frames | calls | raw | float32 | translation | similarity | CE points raw | CE points translation |
|---|---|---|---|---|---|---|---|---|---|
| `linalg-u2c03-basis|repair/scenes.py|S14_Payoff` | 30 | 181 | 364 | 378,290 | 378,290 | 374,456 | 374,665 | 6,047,934 | 5,993,900 |
| `ap2-u14c02-boundaries-polarization-em-waves|repair/scenes.py|S08_SoundThroughSlot` | 30 | 924 | 3,372 | 204,886 | 22,702 | 829 | 3,170 | 6,663,444 | 133,620 |
| `ap2-u14c02-boundaries-polarization-em-waves|repair/scenes.py|S12_SpeedOfLight` | 30 | 1,191 | 1,227 | 157,261 | 133,109 | 12,516 | 1,481 | 2,896,708 | 2,003,568 |
| `linalg-u6c01-symmetric|repair/scenes.py|S07_Energy` | 30 | 848 | 864 | 156,317 | 148,289 | 148,888 | 93,170 | 2,501,072 | 2,382,208 |
| `ap2-u10c02-electric-field|scenes.py|S06_FieldMap` | 60 | 1,287 | 1,898 | 127,455 | 127,455 | 127,430 | 84,950 | 1,028,320 | 1,028,036 |
| `whitehole-a1-u1c01-where-white-holes-come-from|repair/scenes.py|S14_Payoff` | 60 | 2,196 | 4,446 | 117,809 | 38,944 | 7,683 | 7,953 | 3,769,888 | 245,856 |
| `ap2-u11c01-current-resistance-ohm|repair/scenes.py|S05_ThePush` | 30 | 1,105 | 3,212 | 110,730 | 110,730 | 89 | 346 | 3,543,644 | 2,108 |
| `pilot-holdb-u3c01-kinetic-energy-work-k1|scenes.py|S13_WhereItGoes` | 30 | 1,427 | 24,408 | 104,706 | 104,706 | 2,091 | 2,610 | 3,312,032 | 51,104 |
| `ap1-u1c01-vectors-1d-motion|repair/scenes.py|S15_Payoff` | 60 | 3,630 | 10,311 | 101,227 | 83,873 | 48 | 172 | 1,129,836 | 564 |
| `ap2-u10c02-electric-field|scenes.py|S11_Payoff` | 60 | 1,182 | 2,372 | 95,958 | 95,939 | 95,810 | 76,164 | 767,664 | 765,904 |
| `ap1-u1c03-frames-projectiles|repair/scenes.py|S02_Frames` | 60 | 3,255 | 8,950 | 94,735 | 8,431 | 1,827 | 1,397 | 795,752 | 96,568 |
| `pilot-r1b-u3c01-kinetic-energy-work-k2|scenes.py|S01_Hook` | 60 | 2,546 | 16,473 | 90,919 | 61,783 | 12,594 | 7,559 | 404,972 | 90,868 |
| `calcab-u8c06-washer-method|scenes.py|S01_Hook` | 15 | 279 | 281 | 90,168 | 90,168 | 57,968 | 61,272 | 1,442,688 | 927,488 |
| `pilot-spot55b-u3c01-kinetic-energy-work-k1|scenes.py|S13_WhereItGoes` | 60 | 2,833 | 20,562 | 87,959 | 87,754 | 4,923 | 7,958 | 2,873,776 | 194,972 |
| `whitehole-a1-u1c01-where-white-holes-come-from|repair/scenes.py|S01_Hook` | 60 | 1,922 | 3,868 | 87,827 | 87,813 | 3,580 | 7,835 | 2,810,464 | 114,560 |
| `ap2-u14c02-boundaries-polarization-em-waves|repair/scenes.py|S11_WhatWiggles` | 30 | 1,308 | 1,348 | 82,012 | 58,288 | 14,807 | 4,111 | 11,187,512 | 9,293,628 |
| `c2-2-proof-d2-white-holes-d1-762584d9-20261103-072027-fcc1|S16_Telescope.py|S16_Telescope` | 15 | 402 | 430 | 80,839 | 80,839 | 1,062 | 5,985 | 2,585,104 | 32,240 |
| `linalg-u2c03-basis|repair/scenes.py|S01_Hook` | 15 | 76 | 76 | 79,420 | 79,419 | 78,610 | 78,660 | 1,269,732 | 1,258,221 |
| `pilot-spot55b-u3c01-kinetic-energy-work-k2|scenes.py|S12_WhereFrictionEnergyGoes` | 30 | 1,357 | 6,350 | 78,720 | 78,476 | 2,082 | 3,503 | 2,336,012 | 35,020 |
| `pilot-r1b-u3c01-kinetic-energy-work-k2|scenes.py|S12_Payoff` | 60 | 2,156 | 17,009 | 78,694 | 49,363 | 12,465 | 7,782 | 356,852 | 90,936 |
| `ap2-u11c01-current-resistance-ohm|repair/scenes.py|S04_DriftCount` | 15 | 894 | 1,773 | 76,522 | 76,522 | 479 | 1,221 | 2,434,368 | 14,384 |
| `pilot-holda-u3c01-kinetic-energy-work-k2|scenes.py|S12_ThermalEnergy` | 30 | 1,773 | 9,169 | 71,861 | 71,834 | 447 | 1,561 | 2,294,160 | 11,668 |
| `ap2-u12c01-magnetic-fields-moving-charges|repair/scenes.py|S14_HallEffect` | 30 | 2,349 | 27,564 | 69,501 | 69,501 | 3,299 | 3,650 | 2,781,372 | 36,376 |
| `regress-c416-581d9246-eval23-4wqm8h|S02_SineIsHeight.py|S02_SineIsHeight` | 60 | 1,864 | 16,595 | 61,708 | 61,684 | 33,061 | 9,586 | 1,398,080 | 443,060 |
| `ap2-u11c01-current-resistance-ohm|repair/scenes.py|S13_Payoff` | 30 | 1,300 | 2,660 | 57,252 | 57,252 | 62 | 606 | 1,831,904 | 1,944 |
| `ap2-u11c01-current-resistance-ohm|repair/scenes.py|S12_ShortCircuit` | 30 | 1,544 | 1,622 | 57,195 | 5,166 | 93 | 373 | 1,830,240 | 2,976 |
| `c2-2-proof-d2-white-holes-d1-d93432a3-20261102-201720-ea42|S04_Bounce.py|S04_Bounce` | 60 | 2,453 | 5,496 | 55,195 | 55,192 | 15,347 | 17,953 | 1,753,500 | 491,024 |
| `apchem-u6c02-calorimetry-phase-changes|scenes.py|S08_ThePlateau` | 60 | 3,212 | 14,080 | 53,079 | 53,039 | 50,602 | 40,187 | 665,140 | 600,292 |
| `ap2-u11c03-kirchhoff-rules|scenes.py|S09_Echo` | 30 | 1,120 | 3,459 | 53,040 | 1,770 | 9 | 245 | 1,697,280 | 288 |
| `ap1-u4c02-momentum-conservation-collisions|scenes.py|S06_CenterOfMass` | 60 | 4,670 | 24,550 | 50,951 | 50,940 | 5,074 | 4,041 | 1,514,348 | 143,716 |
| `apchem-u3c01-intermolecular-forces|scenes.py|S08_IonDipole` | 30 | 864 | 1,632 | 49,485 | 49,464 | 40,416 | 44,273 | 957,972 | 668,352 |
| `c2-2-proof-d2-white-holes-d0-fbb87060-20261102-091950-85a8|S21_TipOver.py|S21_TipOver` | 60 | 2,150 | 6,757 | 49,212 | 49,212 | 1,552 | 319 | 1,534,124 | 9,004 |
| `ap2-u11c01-current-resistance-ohm|repair/scenes.py|S11_Resistivity` | 15 | 875 | 6,434 | 49,120 | 28,266 | 393 | 423 | 1,598,916 | 10,648 |
| `regress-c46-57de830c-eval23-7y88z5|S02_CircleHeight.py|S02_CircleHeight` | 60 | 1,543 | 7,669 | 49,095 | 48,454 | 30,231 | 2,931 | 509,212 | 251,848 |
| `pilot-spot55b-u3c01-kinetic-energy-work-k1|scenes.py|S01_Hook` | 60 | 1,946 | 12,186 | 46,770 | 46,744 | 11,325 | 5,137 | 231,968 | 75,236 |
| `pilot-spot55b-u3c01-kinetic-energy-work-k1|scenes.py|S14_Closing` | 60 | 2,060 | 10,805 | 44,815 | 43,395 | 12,369 | 6,209 | 228,244 | 82,876 |
| `ap2-u14c03-superposition-standing-waves|scenes.py|S10_OpenPipe` | 30 | 1,493 | 1,524 | 39,939 | 12,382 | 924 | 768 | 2,052,612 | 991,620 |
| `pilot-spot55b-u3c01-kinetic-energy-work-k1|scenes.py|S06_AngledPull` | 60 | 1,962 | 18,161 | 37,251 | 37,248 | 4,931 | 4,564 | 1,837,108 | 251,952 |
| `pilot-spot55f-u3c01-kinetic-energy-work-k2|scenes.py|S05_Frames` | 30 | 1,192 | 5,968 | 36,274 | 3,686 | 113 | 294 | 179,304 | 1,784 |
| `ap2-u12c02-magnetism-currents|scenes.py|S08_AngleMatters` | 60 | 1,123 | 8,402 | 34,657 | 31,164 | 21,244 | 3,360 | 559,736 | 170,784 |
| `apchem-u3c01-intermolecular-forces|scenes.py|S14_ProteinFold` | 30 | 482 | 526 | 33,978 | 32,515 | 2,769 | 2,482 | 526,348 | 57,648 |
| `linalg-u2c03-basis|repair/scenes.py|S08_Coordinates` | 30 | 364 | 367 | 33,849 | 33,838 | 1,610 | 184 | 135,396 | 6,440 |
| `amc10-u3c05-counting-two-ways|scenes.py|S08_DodecaReveal` | 60 | 923 | 939 | 33,275 | 33,275 | 15,335 | 10,034 | 541,444 | 160,564 |
| `apchem-u4c02-physical-chemical-reaction-types|repair/scenes.py|S02_Melting` | 15 | 597 | 1,188 | 32,757 | 32,757 | 9,716 | 371 | 131,400 | 39,236 |
| `ap2-u9c02-heat-specific-heat-conduction|repair/scenes.py|S02_ThreeWays` | 15 | 766 | 2,404 | 32,578 | 22,584 | 15,091 | 16,458 | 1,747,784 | 910,716 |
| `c2-2-proof-d2-white-holes-d1-d93432a3-20261102-201720-ea42|S01_Hook.py|S01_Hook` | 60 | 3,176 | 3,639 | 30,777 | 30,531 | 8,470 | 10,547 | 984,836 | 271,012 |
| `c46val-higgs-mass-d0|S11_LightPushes.py|S11_LightPushes` | 60 | 1,647 | 3,462 | 30,277 | 5,103 | 266 | 296 | 302,024 | 138,836 |
| `ap2-u10c04-capacitors|scenes.py|S12_Deflection` | 30 | 1,260 | 7,800 | 30,033 | 29,914 | 11,857 | 9,303 | 4,371,660 | 3,648,340 |
| `ap2-u12c03-induction-faraday|scenes.py|S11_RodForce` | 30 | 1,309 | 7,543 | 29,921 | 29,921 | 1,477 | 1,460 | 1,207,740 | 22,772 |
| `ap2-u10c04-capacitors|scenes.py|S02_TwoSheets` | 30 | 1,027 | 4,214 | 29,839 | 29,839 | 4,453 | 2,660 | 263,640 | 26,372 |

## Structure and updaters

- Sites with a stable structure (tree, classes, child and curve counts unchanged over every call): 3,998 of 5,728; changing 1,730 (grows 630, shrinks 60, both 1,039).
- Scenes whose always_redraw sites are all stable: 728 [1,046] of 1,710 [2,381].
- Sites where a redrawn member carries updaters of its own: 132; scenes: 109 [143].
- become calls outside an attributed site: 1,098,942.

## become classes (calls)

- b 1,888,872, a 1,827,102, div 965,931, unchecked (match_*/stretch, refused) 0.
- Sites with any divergent call: 1,608; scenes: 940 [1,304].
- The revised (b)'s failing conditions (calls): family length 651,925, member point count 440,609, root pointedness 261,110, not all VMobject 1,104.
- Model checks: a 1,827,102 checked, 50 failed, b 1,888,872 checked, 56 failed. Differing attributes: points 106.
- Creation reads (a tracker read as a number inside always_redraw's first func() call): 1,080 scenes, 48,836 reads; scenes where that tracker is animated: 960.

- Per-site table (every site, its counts): `fp-out-sites.jsonl.zst`, 212,621 bytes zstd.
- divergent samples: 1,608 sites kept samples; the top 50 by calls written, 6,186,846 bytes as JSON, 506,071 zstd (`fp-out-divergent.jsonl.zst`).
- failing-check samples: 2 sites kept samples; the top 2 by calls written, 71,079 bytes as JSON, 11,828 zstd (`fp-out-failing-check.jsonl.zst`).

Hook errors (counted, never raised): none.

Crashed or no line: ap1-u1c03-frames-projectiles|repair/scenes.py|S03_Subscripts (late None, exit 0, ClearanceError: guard_fades: 1 placement defect(s) in the settled frame the view); leanval-u1c01-vectors-1d-motion|scenes.py|S11_SameSpeed (late None, exit 0, QuantityError: S11_SameSpeed: 1 place where the scene disagrees with the quantit)
