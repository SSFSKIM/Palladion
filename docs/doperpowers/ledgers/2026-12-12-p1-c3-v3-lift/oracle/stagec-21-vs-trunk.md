# Stage C (3bbc16e96) against trunk (f6c5ee23c), each against the release, frame by frame

Every count is from a run on palladion-cpu, 2026-12-14: release f21.rel.json 03:12:50Z, head f21.3bbc16e96.json 03:12:09Z, trunk f21.trunk.json 03:13:09Z, hand cases s15q.* 03:15:07Z. Frames on the release's 30 fps grid, aligned per play; a frame the SDK's play lacks counts as wrong. (a) wrong at the head, right at trunk; (b) right at the head, wrong at trunk; (c) wrong at both. Only (a) blocks.

| row | release frames | wrong at head | wrong at trunk | (a) introduced | (b) fixed | (c) both | (a) spans |
|---|---|---|---|---|---|---|---|
| gen0124 solved | 180 | 59 | 119 | 0 | 60 | 59 | none |
| gen0124 windows | 180 | 59 | 119 | 0 | 60 | 59 | none |
| gen0159 solved | 120 | 88 | 120 | 0 | 32 | 88 | none |
| gen0159 windows | 120 | 88 | 120 | 0 | 32 | 88 | none |
| gen0273 solved | 92 | 2 | 32 | 0 | 30 | 2 | none |
| gen0273 windows | 92 | 2 | 32 | 0 | 30 | 2 | none |
| gen0296 solved | 90 | 29 | 0 | 29 | 0 | 0 | 61-89 |
| gen0296 windows | 90 | 29 | 0 | 29 | 0 | 0 | 61-89 |
| gen0309 solved | 90 | 90 | 90 | 0 | 0 | 90 | none |
| gen0309 windows | 90 | 90 | 90 | 0 | 0 | 90 | none |
| gen0332 solved | 150 | 30 | 90 | 0 | 60 | 30 | none |
| gen0332 windows | 150 | 30 | 90 | 0 | 60 | 30 | none |
| gen0365 solved | 90 | 0 | 90 | 0 | 90 | 0 | none |
| gen0365 windows | 90 | 0 | 90 | 0 | 90 | 0 | none |
| gen0568 solved | 90 | 60 | 60 | 0 | 0 | 60 | none |
| gen0568 windows | 90 | 60 | 60 | 0 | 0 | 60 | none |
| own0005 solved | 150 | 90 | 90 | 0 | 0 | 90 | none |
| own0005 windows | 150 | 90 | 90 | 0 | 0 | 90 | none |
| own0021 solved | 120 | 0 | 120 | 0 | 120 | 0 | none |
| own0021 windows | 120 | 0 | 120 | 0 | 120 | 0 | none |
| own0134 solved | 150 | 89 | 120 | 0 | 31 | 89 | none |
| own0134 windows | 150 | 89 | 120 | 0 | 31 | 89 | none |
| own0155 solved | 60 | 59 | 60 | 0 | 1 | 59 | none |
| own0155 windows | 60 | 59 | 60 | 0 | 1 | 59 | none |
| own0168 solved | 60 | 0 | 0 | 0 | 0 | 0 | none |
| own0168 windows | 60 | 0 | 0 | 0 | 0 | 0 | none |
| own0220 solved | 120 | 60 | 120 | 0 | 60 | 60 | none |
| own0220 windows | 120 | 60 | 120 | 0 | 60 | 60 | none |
| own0343 solved | 60 | 0 | 60 | 0 | 60 | 0 | none |
| own0343 windows | 60 | 0 | 60 | 0 | 60 | 0 | none |
| own0357 solved | 150 | 0 | trunk refused | - | - | - |
| own0357 windows | 150 | 0 | trunk refused | - | - | - |
| own0416 solved | 120 | 30 | 60 | 0 | 30 | 30 | none |
| own0416 windows | 120 | 30 | 60 | 0 | 30 | 30 | none |
| own0635 solved | 180 | 0 | 90 | 0 | 90 | 0 | none |
| own0635 windows | 180 | 0 | 90 | 0 | 90 | 0 | none |
| own0668 solved | 150 | 0 | 90 | 0 | 90 | 0 | none |
| own0668 windows | 150 | 0 | 90 | 0 | 90 | 0 | none |
| own0736 solved | 150 | 29 | 90 | 0 | 61 | 29 | none |
| own0736 windows | 150 | 29 | 90 | 0 | 61 | 29 | none |
| own0794 solved | 120 | 0 | 90 | 0 | 90 | 0 | none |
| own0794 windows | 120 | 0 | 90 | 0 | 90 | 0 | none |
| s15q-seq-in-parallel | 40 | 30 | 0 | 30 | 0 | 0 | 10-39 |
| s15q-seq-in-parallel-later | 40 | 20 | 0 | 20 | 0 | 0 | 20-39 |
