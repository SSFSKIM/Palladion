# PROPERTY_CONFLICT and id() reuse (read from census.jsonl, the census mirror)

Scenes where PROPERTY_CONFLICT fires: 55 [74]; pairs recorded (20 a scene at most): 141: either side a rebuilding class 0, either side a class that rebuilds only if the author's function does 0, neither 141.
Scenes refused only by it (P1's outcome on the default clock builds with it switched off): 5 [8]; of those refused on exact in the settled verdicts: 5 [8].

What the record does not keep: the conflicting member's id, and so whether it is a submobject made during the play; the play's line where the play holds no suspender (P1's `plays` keeps only those).

## The scenes it alone refuses

- `amc10-u1c02-make-it-smaller|scenes.py|S04_NoDependence` (1 files; exact refused):
  - play 13 frame 584 line not kept: _MethodAnimation and Indicate on fill, points, stroke, width (neither)
  - play 13 frame 584 line not kept: _MethodAnimation and Indicate on fill, points, stroke, width (neither)
- `amc10-u2c09-which-idea-algebra|scenes.py|S17_P5Solve` (1 files; exact refused):
  - play 1 frame 9 line not kept: FadeIn and _MethodAnimation on points (neither)
- `amc10-u5c06-integer-equations|repair/scenes.py|S20_FactorialFinish` (2 files; exact refused):
  - play 16 frame 586 line not kept: Write and _MethodAnimation on fill, points, stroke, width (neither)
- `apchem-u2c03-lewis-resonance-formal-charge|repair/scenes.py|S06_ResonanceHybrid` (2 files; exact refused):
  - play 23 frame 578 line not kept: _MethodAnimation and _MethodAnimation on fill, points, stroke (neither)
  - play 23 frame 578 line not kept: _MethodAnimation and _MethodAnimation on fill, points, stroke (neither)
- `apchem-u8c02-weak-acid-base-equilibria|repair/scenes.py|S02_ProtonTransfer` (2 files; exact refused):
  - play 10 frame 387 line not kept: FadeIn and _MethodAnimation on points (neither)

## Every pair, by classes (pairs)

- _MethodAnimation and _MethodAnimation (neither): 34
- FadeIn and _MethodAnimation (neither): 24
- _MethodAnimation and FadeIn (neither): 22
- FadeOut and FadeOut (neither): 21
- FadeOut and _MethodAnimation (neither): 11
- _MethodAnimation and Indicate (neither): 9
- FadeIn and Indicate (neither): 6
- Rotate and _MethodAnimation (neither): 6
- Write and _MethodAnimation (neither): 4
- _MethodAnimation and FadeOut (neither): 1
- FadeIn and Rotate (neither): 1
- ApplyFunction and _MethodAnimation (neither): 1
- Create and Indicate (neither): 1
