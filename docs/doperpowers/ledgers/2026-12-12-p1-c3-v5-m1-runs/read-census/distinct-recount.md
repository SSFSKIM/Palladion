# The stage page's scene counts over distinct scenes (V10 for C3, 2026-12-14)

Distinct scenes are `copies.json`'s 432 kept scenes: of the 557 core files, each copy group keeps its latest copy. A copy is a repair/ or patch/ variant, or has the same class source. Each figure comes from its published script, run unchanged through `runpy`. That run first reproduces the published figure exactly over all records. Its per-scene set is then intersected with the kept set.

Where a figure pools evidence across scenes (run6_summary's matched and row-7 admissions, older_ok, reads5_summary's surface order), the script was also rerun on records filtered to the kept scenes. Every rerun gave the same distinct figure ("rerun agrees").

Scripts: distinct_recount.py (rows 1 to 33) and distinct_padding.py (row 34), both in `~/.local/share/palladion-c3/v10/census-reads/`, outside the repository. Rerunning the r2path rows needs `r2path.jsonl` (sha256 965931647e8a0380…) from `palladion-cpu:c1/c3-v10-suspension/`; the copy used here has been deleted.

Kinds: every row is **a run**, counted from a census run's records. The copy groups themselves are **a shape count** from the files (copies.py). Row 34 also uses a shape count: copies.py's copy rules applied to a different population.

**The kept-copy caveat.** In a few groups the latest copy (a repair/) no longer has the property while the older copy still does. In those groups the "distinct" figure follows the latest copy. These groups are apchem-u7c02 S01_Hook and S11_Payoff (and S05_QTravels for "carries rule 2"), and apchem-u7c06 S02, S03 and S07 for set_value. Counting a group when any of its copies has the property adds 1 to 3 to those rows; the note names each one ("any copy: N").

| # | figure as cited | source script and line | files form (reproduced?) | distinct form | population (files / distinct) | note |
|---|---|---|---|---|---|---|
| 1 | Run 3: 76 refused at K (13.6%) | run6_summary.py `run3_line`; run6-summary.out L5 (and reads5-summary.out K line, L1620) | 76 of 557 (yes) | 65 of 432 (15.0%) | 557 / 432 | a run (reads5.jsonl); rerun agrees |
| 2 | Run 3: 87 at K or R (15.6%) | run6-summary.out L7 | 87 of 557 (yes) | 74 of 432 (17.1%) | 557 / 432 | a run; rerun agrees |
| 3 | r25: 103 at K (18.5%) | run6_summary.py `line("census own")` over run6-r25.jsonl; run6-summary-r25.out L5 | 103 of 557 (yes) | 83 of 432 (19.2%) | 557 / 432 | a run; any copy: 85 |
| 4 | r25: 104 at K or R | run6-summary-r25.out L34 | 104 of 557 (yes) | 84 of 432 | 557 / 432 | a run; any copy: 86 |
| 5 | page list 143 (K) | run6-summary-r25.out L514 | 143 of 557 (yes) | 110 of 432 | 557 / 432 | a run; any copy: 112 |
| 6 | page list 146 (K or R) | run6-summary-r25.out L589 | 146 of 557 (yes) | 113 of 432 | 557 / 432 | a run; any copy: 115 |
| 7 | row 7 at O, C, A, F: 115 (K) | run6-summary-r25.out L622 ("page list, row 7 by this run") | 115 of 557 (yes) | 89 of 432 | 557 / 432 | a run; any copy: 91 |
| 8 | row 7 at O, C, A, F: 118 (K or R) | run6-summary-r25.out L662 | 118 of 557 (yes) | 92 of 432 | 557 / 432 | a run; any copy: 94 |
| 9 | every matched cell 104 (K) | run6-summary-r25.out L688 | 104 of 557 (yes) | 81 of 432 | 557 / 432 | a run; rerun on kept records agrees (matched admissions pooled); any copy: 83 |
| 10 | every matched cell 106 (K or R) | run6-summary-r25.out L701 | 106 of 557 (yes) | 83 of 432 | 557 / 432 | a run; any copy: 85 |
| 11 | (section 2) frozen page 111 at K (19.9%) | frozen_page_price.py; frozen-page-price.out L6 | 111 of 557 (yes) | 86 of 432 (19.9%) | 557 / 432 | a run; any copy: 88; agrees with frozen_distinct.py's form |
| 12 | (section 2) frozen page 113 at K or R | frozen-page-price.out L11 | 113 of 557 (yes) | 88 of 432 | 557 / 432 | a run; any copy: 90 |
| 13 | Section 7: 128 on every read the release makes (23.0%) | reads5_summary.py over reads5.jsonl, pick-reads.json; reads5-summary.out L817 | 128 of 557 (yes) | 99 of 432 (22.9%) | 557 / 432 | a run; rerun agrees |
| 14 | Section 7: r25's 214 on every read | reads5_summary.py over run6-r25.jsonl; bake-vs-x/reads5-summary-r25.out L830 | 214 of 557 (yes) | 155 of 432 (35.9%) | 557 / 432 | a run; any copy: 157 |
| 15 | X's 87 (lower bound) | bake_vs_x.py `xref`; bake-vs-x.out L90 | 87 of 557 (yes) | 74 of 432 | 557 / 432 | a run (X's rules over the decisive record; the stage page labels X "not a run" because it models X rather than running it); any copy: 75 |
| 16 | X's 152 (upper bound; 65 undecided) | bake-vs-x.out L90 | 152 of 557 (yes); undecided 65 (yes) | 122 of 432; undecided 48 | 557 / 432 | a run; the cited range "87 to 152" becomes 74 to 122 over distinct scenes |
| 17 | T2: 69 carry rule 2 (r25) | run6_summary.py census-own K refused sets; run6-summary-r25.out L33 (sum over sets with rule 2) | 69 of 557 (yes) | 53 of 432 | 557 / 432 | a run; any copy: 56; run 3's 27 → 22 |
| 18 | T2: 47 on rule 2 alone (r25) | run6-summary-r25.out L33 | 47 of 557 (yes) | 35 of 432 | 557 / 432 | a run; any copy: 37; run 3's 20 → 17 |
| 19 | T2: at most 25 undecided, of the 47 | r2path_summary.py over r2path.jsonl, r2-scenes.json; r2path-summary.out L40 (rerun byte-identical, sha256 95acb056…) | 25 of 47 (yes) | 22 of 35 | the 47 / 35 | a run; of the 69: 32 → 27 of 53 |
| 20 | T2: 28 when any undecided instance makes its key undecided | not printed by any script: the same verdicts, a key undecided on any non-surviving instance | 28 of 47 (yes) | 24 of 35 | the 47 / 35 | a run; the variant's logic reconstructed |
| 21 | T2: V1's tally 17 (19) and 6 C-phase only | not printed by any script: reconstructed from the record's key phases among the 25 (O or N only 17; plus mixed C and O 19; C only 6) | 17 / 19 / 6 of 25 (all match) | 15 / 16 / 6 of 22 | the 25 / 22 | a run; reconstructed, matches V1's tally on files |
| 22 | W1: 20 of the 22 whose every rule-2 read survives | r2path_summary.py verdicts; r2path-summary.out L34 (22) and r2path-scenes.md; the 2 are S01_Hook in scenes.py and repair/scenes.py (changed-copy key) | 20 of 22 (yes) | 12 of 13 | the 22 / 13 | a run; S01_Hook's two files are one distinct scene; any copy: 14 of 15 |
| 23 | T1: 6 on row 2b alone | run6-summary.out L6 | 6 of 557 (yes) | 6 of 432 | 557 / 432 | a run |
| 24 | T3: 17 carry rule 3 or row 4 (14 on rule 3 alone) | run6-summary.out L6 | 17; 14 of 557 (yes) | 16; 13 of 432 | 557 / 432 | a run |
| 25 | T4: 33 carry lines d or e (29 on them alone) | run6-summary.out L6 | 33; 29 of 557 (yes) | 26; 24 of 432 | 557 / 432 | a run |
| 26 | the surface: points 399 (S2: 44 alone) | reads5_summary.py surface block over reads5.jsonl; reads5-summary.out L2557 | 399; 44 of 557 (yes) | 311; 36 of 432 | 557 / 432 | a run (run 3; run 6's 399 in ptgeo-summary.out is the same set by count) |
| 27 | the surface: `become` 377 (S1: 41 alone) | reads5-summary.out L2556 | 377; 41 of 557 (yes) | 289; 32 of 432 | 557 / 432 | a run |
| 28 | the surface: `set_value` 221 (S3: 26 alone) | reads5-summary.out L2559 | 221; 26 of 557 (yes) | 179; 21 of 432 | 557 / 432 | a run; "alone", any copy: 24 |
| 29 | the surface: colour 17 (S4: none alone) | reads5-summary.out L2558 | 17; 0 of 557 (yes) | 12; 0 of 432 | 557 / 432 | a run |
| 30 | the surface: 80 use none of the four (12 of them refused at K); gates 477 | reads5-summary.out L2565, L2564 | 80; 477 of 557 (yes) | 61 (10 refused at K); 371 of 432 | 557 / 432 | a run |
| 31 | marginal scenes passing at K only, cumulative order: 36, 187, 177, 13 | reads5-summary.out L2561–2564 (differences of the "none" column 36/223/400/413) | 36, 187, 177, 13 (yes) | 28, 135, 144, 9 | 557 / 432 | a run; the rerun on kept records keeps the same order (points, become, set_value, colour); set_value's 144, any copy: 146 |
| 32 | "413 that the table does not refuse" (all four built, passing at K) | reads5-summary.out L2564 | 413 of 557 (yes) | 316 of 432 | 557 / 432 | a run; any copy: 318 |
| 33 | with all four built, 481 build | 413 + (80 − 12), from L2564–2565 | 481 of 557 (yes) | 367 of 432 (316 + 51) | 557 / 432 | a run; any copy: 369 |
| 34 | Phase 1 spec: the padding guard refuses 44 scenes in 28 of the owner's 330 videos | suspension/lists_summary.py over lists.jsonl, merged1.jsonl, mac72.jsonl ("wide", rerun in scratch); ledger 2026-12-08-p1-c3-parity-registration.md L220 | 44 of 4,576 (yes; 587 edits, 32 files, 28 videos) | 37 of 3,747 (28 files, 28 videos; 437 of the 587 edits in kept copies) | 4,576 / 3,747 (the list pass's owner set, not the 557 core) | a run; copies.json does not cover this population, so copies.py was run unchanged over the 4,576 scenes (3,747 distinct, 829 copies dropped); the 7 dropped are all base-file copies of a repair/; matches the ledger's "37 if each repair/ copy is counted once"; videos stay 28 |

## Phase 1 spec figures (added 2026-12-14)

Script: distinct_phase1.py, in `~/.local/share/palladion-c3/v10/census-reads/`, outside the repository. `copies.json` covers only the 557 core scenes, so for each figure copies.py ran unchanged over that figure's own population, through a stand-in record of the population's scenes; the outputs were written to scratch and then deleted.

- Over V5's scan universe of 5,130 scenes, copies.py finds 4,208 distinct (922 copies dropped).
- Over the list pass's 4,983 scenes, it finds 4,074 distinct (909 dropped).

In every row below, the kept copy carries the property whenever any copy in its group does.

| # | figure as cited | source script and line | files form (reproduced?) | distinct form | population (files / distinct) | note |
|---|---|---|---|---|---|---|
| 35 | Phase 1 spec L178: "those of 1,346 of the owner's 5,130 scenes, in 218 of 333 videos" (updaters head 1 cannot trace) | V5's `v5/arrays/untraceable.py` → `untraceable.json` (local, V5's); totals in `docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/untraceable-totals.txt` L2 (identical to the local totals file) | 1,346 scenes, 438 files, 218 videos (yes: recounted from the record, not by rerunning the scan) | 1,075 scenes, 378 files, 218 videos | 5,130 / 4,208 scenes; 333 videos | a shape count (a static scan). The universe was rebuilt with untraceable.py's own enumeration: 1,021 units, 5,130 scenes, 333 videos, equal to the record's universe, and all 1,346 records fall in it. The video count is unchanged |
| 36 | Phase 1 spec L359: "V5's cut of `Transform` … at most 1,178 scenes more by the same count" | `suspension/classcut-steps.out` L11 (no script beside it; recomputed with classcut.py's test over lists.jsonl and model-table-98b361fce.json, all 10 cumulative rows reproduced exactly) | adds 1,178 (yes): 3,526 → 4,704 scenes; the added set is 440 files, 253 videos | adds 955: 2,895 → 3,850 distinct scenes; 378 files, 253 videos | 4,983 / 4,074 (the list pass, the 407 play-count scenes included, as classcut.py counts them) | a run (the list pass under the release's skipping play; an upper bound by leaf classes). The earlier steps, distinct: today's table 147 → 120; adding Write and Create, 1,241 → 990; ShowPassingFlash 698 → 601; GrowArrow 647 → 520; GrowFromCenter 450 → 376; GrowFromEdge 182 → 152; MoveAlongPath 59 → 50; Rotate 60 → 49; GrowFromPoint 42 → 37 |
| 37 | Phase 1 spec L359: "16 plays in 4 of the owner's scenes have the shape" | `suspension/remover_split.py` over succx.jsonl, playcount-diff.json → `remover-split.out` L2–4 (rerun identical: 17 plays in 5 scenes; 14 not last, in 2 scenes; 3 as an early-ending last member). The 16 in 4 is V1's selection from that list (`v1/hide/pr-notes.md`): S07_StableName 10, S34_GiltCrisis 4, S08_LenzDirection 1, S07_Inventory 1 | 16 plays, 4 scenes (yes, from the record's plays) | 16 plays, 4 scenes | 5,130 / 4,208 (and in the list pass) | a run (the succx pass) read as a shape match. All 5 scenes of the split are kept copies with no copy carrying the shape, so nothing changes |
| 38 | Phase 1 spec L359: "14 of them, in 2 scenes, draw wrong" | the scene set: remover-split.out L3; the verdict: V1's `docs/doperpowers/ledgers/2026-12-12-p1-c3-v1-remover-runs/removers_owner14.out` (each play rebuilt by hand) | 14 plays, 2 scenes (yes) | 14 plays, 2 scenes | 5,130 / 4,208 | a run (V1's rebuilt plays, against the release). S07_StableName (scratch-kube23-assembled) and S34_GiltCrisis (c2-2-proof-fin-rates-b…) are both the kept copies of their groups, and no other copy is in the record, so the figure is unchanged |
