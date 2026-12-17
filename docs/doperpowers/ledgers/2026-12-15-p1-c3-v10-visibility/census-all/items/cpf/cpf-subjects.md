# Subjects of the plays over a carrier and of the author stops, at own fps (copies facts recorder, CE-side; no SDK head)

Source: cpf.jsonl, the copies recorder rerun at each scene's own fps over the 793 (subject and target trees, members carrying updaters marked `*`, each carrier's index path). Plays over a carrier: 5 at own fps, 5 at 30 fps (cp.jsonl); found only at own fps: 0; only at 30 fps: 0. Columns: inside the 589 | in the 605 and outside the 589 | the rest of the 793, distinct scenes [files] each.

Each play leaf over a carrier:

- `ap1-u2c05-friction-springs|patch/2026-11-03-t195/scenes.py|S13_TwoKindsOfForce` (589, 15 fps) patch/2026-11-03-t195/scenes.py:2835: FadeIn of `"Dot*"`, target `"Mobject"`; carriers: Dot at [] in the mobject (stepped, live, writes translation)
- `ap1-u2c05-friction-springs|patch/2026-11-03-t195/scenes.py|S13_TwoKindsOfForce` (589, 15 fps) patch/2026-11-03-t195/scenes.py:2835: FadeIn of `"Dot*"`, target `"Mobject"`; carriers: Dot at [] in the mobject (stepped, live, writes translation)
- `linalg-u3c01-orthogonality|scenes.py|S05_RankOneExample` (589, 60 fps) style.py:66: FadeOut of `"ValueTracker*"`, target `"Mobject"`; carriers: ValueTracker at [] in the mobject (stepped, live, writes nothing)
- `linalg-u3c01-orthogonality|scenes.py|S11_Example3D` (589, 60 fps) style.py:66: FadeOut of `"ValueTracker*"`, target `"Mobject"`; carriers: ValueTracker at [] in the mobject (stepped, live, writes nothing)
- `pilot-spec2-fable-u2c01-systems-cm-fbds|scenes.py|S03_TwoParticleCM` (589, 60 fps) scenes.py:232: FadeIn of `["Text*", ["VMobjectFromSVGPath", "VMobjectFromSVGPath", "VMobjectFromSVGPath"]]`, target `"Mobject"`; carriers: Text at [] in the mobject (stepped, live, writes translation)
- `pilot-spec2-fable-u2c01-systems-cm-fbds|scenes.py|S03_TwoParticleCM` (589, 60 fps) scenes.py:234: FadeIn of `["Text*", ["VMobjectFromSVGPath", "VMobjectFromSVGPath", "VMobjectFromSVGPath"]]`, target `"Mobject"`; carriers: Text at [] in the mobject (stepped, live, writes translation)

Each author stop (the stopped object's tree):

- `apchem-u4c05-redox-half-reactions|repair/scenes.py|S10_YourTurn` (589) clear_updaters at repair/scenes.py:1117: `["VGroup*", ["Circle", "Circle", "Circle", "Circle", "Circle", "Circle", "Circle"]]`, drawn True, moved False, follows ['points']
- `calcab-u6c04-evaluating-integrals|scenes.py|S07_SineArch` (rest) clear_updaters at scenes.py:861: `"Dot*"`, drawn True, moved False, follows ['points']

| subject class | 589 | 605 less the 589 | rest of the 793 |
|---|---|---|---|
| ValueTracker | 2 [2] | 0 [0] | 0 [0] |
| Dot | 1 [3] | 0 [0] | 0 [0] |
| Text | 1 [1] | 0 [0] | 0 [0] |

| stopped object class | 589 | 605 less the 589 | rest of the 793 |
|---|---|---|---|
| VGroup | 1 [2] | 0 [0] | 0 [0] |
| Dot | 0 [0] | 0 [0] | 1 [1] |
