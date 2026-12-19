# The 30 fps caveat, sized statically (a static exposure; census.jsonl's 30 fps admit lines)

Scenes: the 793 [1,032] exact-pass scenes, 793 [1,032] with an admit line (missing: 0). Own fps (fps793.jsonl, the kept file's last full-render manim call in render_commands.txt; fps-map.json covers none of them): 10: 4, 15: 298, 30: 349, 60: 142. Split columns: inside the 589 | inside the 605, outside the 589 | the rest of the 793.

Own fps not 30: 342 [464] | 14 [16] | 88 [118].

**Own fps not 30 and the 30 fps record carries an event in a frame-moving class: 8 [12] | 0 [0] | 0 [0].**

| class | 589 | 605 less the 589 | rest of the 793 |
|---|---|---|---|
| admission:clause-5 (reads_own_write / together_stateful) | 5 [7] | 0 [0] | 0 [0] |
| BAKE_ANIMATED_READ | 2 [4] | 0 [0] | 0 [0] |
| bake:live-copy | 2 [4] | 0 [0] | 0 [0] |
| admission:clause-1 (writes) | 2 [3] | 0 [0] | 0 [0] |
| admission:clause-4 (read_written_outside_family) | 1 [2] | 0 [0] | 0 [0] |
| bake:two-writers | 1 [1] | 0 [0] | 0 [0] |

Thin evidence (own fps not 30), counted apart: 2 [4] | 0 [0] | 0 [0].

| sign | 589 | 605 less the 589 | rest of the 793 |
|---|---|---|---|
| a write seen on 2 calls or fewer | 2 [4] | 0 [0] | 0 [0] |

A 30 fps record cannot show a class that would fire only at 15 or 60 (its sampled leaf writes and near-misses are not stored): every scene of own fps not 30 is exposed to that, 342 [464] | 14 [16] | 88 [118].

Each scene of own fps not 30 with a frame-moving class or a thin sign (its own fps; the classes and signs):

- `ap1-u2c05-friction-springs|patch/2026-11-03-t195/scenes.py|S13_TwoKindsOfForce` (589, 15 fps, 3 files): BAKE_ANIMATED_READ: animated_read ([C]/[S]) (updater 0); bake:live-copy: copy_first ([C]/[S]) (updater 0); a write seen on 2 calls or fewer: updater 0
- `apchem-u3c05-separations-solubility|repair/scenes.py|S11_Payoff` (589, 15 fps, 2 files): admission:clause-5 (reads_own_write / together_stateful): ([C]) (updater 0)
- `apchem-u4c05-redox-half-reactions|repair/scenes.py|S10_YourTurn` (589, 15 fps, 2 files): admission:clause-1 (writes): a write routed outside argument, family ([C]) (updater 0); admission:clause-4 (read_written_outside_family): ([C]) (updater 0); admission:clause-5 (reads_own_write / together_stateful): ([C]) (updater 0)
- `apchem-u6c03-enthalpy-of-reaction-bond-enthalpies|scenes.py|S03_HowMuchHeat` (589, 15 fps, 1 file): admission:clause-5 (reads_own_write / together_stateful): ([C]) (updater 0)
- `apchem-u6c03-enthalpy-of-reaction-bond-enthalpies|scenes.py|S07_CountTheBonds` (589, 15 fps, 1 file): admission:clause-5 (reads_own_write / together_stateful): ([C]) (updater 0)
- `apchem-u6c03-enthalpy-of-reaction-bond-enthalpies|scenes.py|S09_WhyAverages` (589, 15 fps, 1 file): admission:clause-5 (reads_own_write / together_stateful): ([C]) (updater 0)
- `pilot-spec2-fable-u2c01-systems-cm-fbds|scenes.py|S03_TwoParticleCM` (589, 60 fps, 1 file): BAKE_ANIMATED_READ: animated_read ([C]/[S]) (updater 0); bake:two-writers: two_writers_bake ([C]/[S]) (updater 0); bake:live-copy: copy_first ([C]/[S]) (updater 0)
- `regress-g2-w8-eval936-2lb9z8|forks/work/S06_CyclesOfRU/exp/capt.py|G` (589, 60 fps, 1 file): admission:clause-1 (writes): a write routed outside argument, family ([C]) (updater 0); a write seen on 2 calls or fewer: updater 0
